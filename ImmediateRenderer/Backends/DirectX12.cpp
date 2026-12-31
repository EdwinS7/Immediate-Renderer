#include "DirectX12.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>
#include <vector>

#include <dxgi1_4.h>
#include <d3dcompiler.h>

namespace Immediate::DirectX12
{
    namespace
    {
        constexpr std::string_view VertexShaderSource = R"(
            cbuffer Projection : register(b0) {
                float4 Transform; // xy = scale, zw = translate
            };

            struct VertexInput {
                float2 Position : POSITION;
                float2 TexCoord : TEXCOORD0;
                float4 Color    : COLOR0;
            };

            struct PixelInput {
                float4 Position : SV_POSITION;
                float4 Color    : COLOR0;
                float2 TexCoord : TEXCOORD0;
            };

            PixelInput VertexMain(VertexInput Input) {
                PixelInput Output;
                Output.Position = float4(Input.Position * Transform.xy + Transform.zw, 0.0f, 1.0f);
                Output.Color = Input.Color;
                Output.TexCoord = Input.TexCoord;
                return Output;
            }
        )";

        constexpr std::string_view PixelShaderSource = R"(
            Texture2D Atlas : register(t0);
            SamplerState LinearSampler : register(s0);

            struct PixelInput {
                float4 Position : SV_POSITION;
                float4 Color    : COLOR0;
                float2 TexCoord : TEXCOORD0;
            };

            float4 PixelMain(PixelInput Input) : SV_Target {
                return Input.Color * Atlas.Sample(LinearSampler, Input.TexCoord);
            }
        )";

        // Number of SRV descriptors reserved in the shader-visible heap. Texture
        // slots are recycled through a free list, so this bounds the number of
        // simultaneously live textures rather than the slot index space.
        constexpr std::uint32_t SrvDescriptorCount = 1024;

        Microsoft::WRL::ComPtr<ID3DBlob> CompileShader(const char* Source, const char* EntryPoint,
                                                      const char* Target)
        {
#if defined(_DEBUG)
            constexpr UINT Flags = D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
            constexpr UINT Flags = D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif
            Microsoft::WRL::ComPtr<ID3DBlob> Code;
            Microsoft::WRL::ComPtr<ID3DBlob> Errors;
            if (FAILED(D3DCompile(Source, strlen(Source), "ImmediateRenderer", nullptr, nullptr, EntryPoint, Target,
                                  Flags, 0, &Code, &Errors)))
            {
                return nullptr;
            }
            return Code;
        }

        struct TextureEntry
        {
            Microsoft::WRL::ComPtr<ID3D12Resource> Resource;
            D3D12_CPU_DESCRIPTOR_HANDLE SrvCpu{};
            D3D12_GPU_DESCRIPTOR_HANDLE SrvGpu{};
            std::uint32_t SrvOffset = 0;
            std::uint32_t Width = 0;
            std::uint32_t Height = 0;
            D3D12_RESOURCE_STATES State = D3D12_RESOURCE_STATE_COMMON;
        };

        constexpr std::uint64_t AlignTo(std::uint64_t Value, std::uint64_t Alignment)
        {
            return (Value + Alignment - 1) & ~(Alignment - 1);
        }
    } // namespace

    struct Renderer::Implementation
    {
        Microsoft::WRL::ComPtr<ID3D12Device> Device;
        Microsoft::WRL::ComPtr<ID3D12CommandQueue> CommandQueue;

        // Per-frame recording.
        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> CommandAllocator;
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> CommandList;

        // Frame fence: signalled after each present's execute; the GPU is
        // brought idle before the next record / before presenting.
        Microsoft::WRL::ComPtr<ID3D12Fence> Fence;
        std::uint64_t FenceValue = 0;
        HANDLE FenceEvent = nullptr;

        // Throwaway queue work used for texture uploads.
        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> UploadAllocator;
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> UploadCommandList;
        Microsoft::WRL::ComPtr<ID3D12Fence> UploadFence;
        std::uint64_t UploadFenceValue = 0;
        HANDLE UploadFenceEvent = nullptr;

        Microsoft::WRL::ComPtr<IDXGISwapChain3> SwapChain;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> RtHeap;
        std::uint32_t RtDescriptorSize = 0;
        D3D12_CPU_DESCRIPTOR_HANDLE RtCpuHandles[2]{};

        Microsoft::WRL::ComPtr<ID3D12RootSignature> RootSignature;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> PsTriangle;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> PsLine;

        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> SrvHeap;
        std::uint32_t SrvDescriptorSize = 0;
        D3D12_CPU_DESCRIPTOR_HANDLE SrvHeapCpuStart{};
        D3D12_GPU_DESCRIPTOR_HANDLE SrvHeapGpuStart{};
        std::uint32_t NextSrvOffset = 0;
        std::vector<std::uint32_t> FreeSrvOffsets;

        // Persistently mapped upload-heap geometry buffers, rewritten while the
        // GPU is idle and read directly by the command list.
        Microsoft::WRL::ComPtr<ID3D12Resource> VertexBuffer;
        void* VertexMapped = nullptr;
        std::size_t VertexCapacity = 0;
        Microsoft::WRL::ComPtr<ID3D12Resource> IndexBuffer;
        void* IndexMapped = nullptr;
        std::size_t IndexCapacity = 0;
        std::size_t CurrentVertexBytes = 0;
        std::size_t CurrentIndexBytes = 0;

        // Staging buffer for texture uploads.
        Microsoft::WRL::ComPtr<ID3D12Resource> StagingBuffer;
        void* StagingMapped = nullptr;
        std::size_t StagingCapacity = 0;

        std::unordered_map<std::uint32_t, TextureEntry> Textures;

        // Current frame target.
        Microsoft::WRL::ComPtr<ID3D12Resource> CurrentBackBuffer;
        D3D12_CPU_DESCRIPTOR_HANDLE CurrentRtHandle{};
        std::uint32_t BackBufferIndex = 0;
    };

    Renderer::Renderer()
    {
        State = std::make_unique<Implementation>();
    }

    std::unique_ptr<Renderer> Renderer::Create(const RendererDescription& Description)
    {
        if (!Description.Window)
            return nullptr;

        auto Instance = std::unique_ptr<Renderer>(new Renderer());
        if (!Instance->Initialize(Description))
            return nullptr;
        return Instance;
    }

    Renderer::~Renderer()
    {
        Implementation& S = *State;
        if (S.VertexBuffer && S.VertexMapped)
            S.VertexBuffer->Unmap(0, nullptr);
        if (S.IndexBuffer && S.IndexMapped)
            S.IndexBuffer->Unmap(0, nullptr);
        if (S.StagingBuffer && S.StagingMapped)
            S.StagingBuffer->Unmap(0, nullptr);
        if (S.FenceEvent)
            CloseHandle(S.FenceEvent);
        if (S.UploadFenceEvent)
            CloseHandle(S.UploadFenceEvent);
    }

    bool Renderer::CreateUploadBuffer(Microsoft::WRL::ComPtr<ID3D12Device> Device, std::size_t Size,
                                      Microsoft::WRL::ComPtr<ID3D12Resource>& OutBuffer, void*& OutMapped)
    {
        D3D12_HEAP_PROPERTIES HeapProps = {};
        HeapProps.Type = D3D12_HEAP_TYPE_UPLOAD;
        HeapProps.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        HeapProps.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
        HeapProps.CreationNodeMask = 1;
        HeapProps.VisibleNodeMask = 1;

        D3D12_RESOURCE_DESC ResDesc = {};
        ResDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        ResDesc.Width = static_cast<UINT64>(Size);
        ResDesc.Height = 1;
        ResDesc.DepthOrArraySize = 1;
        // Buffers still require MipLevels=1 and SampleDesc.Count=1; a
        // zero-initialized desc trips E_INVALIDARG in the runtime.
        ResDesc.MipLevels = 1;
        ResDesc.SampleDesc.Count = 1;
        ResDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        if (FAILED(Device->CreateCommittedResource(&HeapProps, D3D12_HEAP_FLAG_NONE, &ResDesc,
                                                   D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&OutBuffer))))
        {
            OutBuffer.Reset();
            return false;
        }

        if (FAILED(OutBuffer->Map(0, nullptr, &OutMapped)))
        {
            OutBuffer.Reset();
            OutMapped = nullptr;
            return false;
        }
        return true;
    }

    bool Renderer::CreateDevice(const RendererDescription& Description)
    {
        Implementation& S = *State;
        HWND Window = reinterpret_cast<HWND>(Description.Window);

        // The device->IDXGIDevice QI is not exposed by every driver stack, so
        // instead enumerate adapters, create the device on one, and take the
        // swap-chain factory from that adapter's parent. This avoids the device
        // QI entirely.
        Microsoft::WRL::ComPtr<IDXGIFactory1> AdapterEnumFactory;
        Microsoft::WRL::ComPtr<IDXGIFactory2> Factory;
        bool DeviceFound = false;
        if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&AdapterEnumFactory))))
        {
            for (UINT AdapterIndex = 0; !DeviceFound; ++AdapterIndex)
            {
                Microsoft::WRL::ComPtr<IDXGIAdapter1> CandidateAdapter;
                if (FAILED(AdapterEnumFactory->EnumAdapters1(AdapterIndex, &CandidateAdapter)))
                    break;
                Microsoft::WRL::ComPtr<ID3D12Device> CandidateDevice;
                if (FAILED(D3D12CreateDevice(CandidateAdapter.Get(), D3D_FEATURE_LEVEL_11_0,
                                             IID_PPV_ARGS(&CandidateDevice))))
                    continue;
                Microsoft::WRL::ComPtr<IDXGIFactory2> CandidateFactory;
                if (FAILED(CandidateAdapter->GetParent(IID_PPV_ARGS(&CandidateFactory))))
                    continue;
                S.Device = CandidateDevice;
                Factory = CandidateFactory;
                DeviceFound = true;
            }
        }
        if (!DeviceFound)
            return false;

        D3D12_COMMAND_QUEUE_DESC QueueDesc = {};
        QueueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        QueueDesc.Priority = 0;
        if (FAILED(S.Device->CreateCommandQueue(&QueueDesc, IID_PPV_ARGS(&S.CommandQueue))))
            return false;

        if (FAILED(S.Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&S.Fence))))
            return false;
        S.FenceEvent = CreateEvent(nullptr, TRUE, FALSE, nullptr);
        if (!S.FenceEvent)
            return false;

        if (FAILED(S.Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&S.UploadFence))))
            return false;
        S.UploadFenceEvent = CreateEvent(nullptr, TRUE, FALSE, nullptr);
        if (!S.UploadFenceEvent)
            return false;

        if (FAILED(S.Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&S.CommandAllocator))))
            return false;
        if (FAILED(S.Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, S.CommandAllocator.Get(), nullptr,
                                               IID_PPV_ARGS(&S.CommandList))))
            return false;
        // CreateCommandList returns the list in the open state; close it so
        // the allocator is free and can be Reset before the first record.
        if (FAILED(S.CommandList->Close()))
            return false;

        if (FAILED(S.Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&S.UploadAllocator))))
            return false;
        if (FAILED(S.Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, S.UploadAllocator.Get(), nullptr,
                                               IID_PPV_ARGS(&S.UploadCommandList))))
            return false;
        if (FAILED(S.UploadCommandList->Close()))
            return false;

        RECT Client = {0, 0, 1, 1};
        GetClientRect(Window, &Client);
        const std::uint32_t Width = static_cast<std::uint32_t>(Client.right - Client.left);
        const std::uint32_t Height = static_cast<std::uint32_t>(Client.bottom - Client.top);
        if (Width == 0 || Height == 0)
            return false;

        // The swap-chain factory was captured from the chosen adapter's parent
        // during device creation above. The device->IDXGIDevice QI is
        // intentionally not used because some driver stacks do not expose it.

        DXGI_SWAP_CHAIN_DESC1 SwapDesc = {};
        SwapDesc.Width = Width;
        SwapDesc.Height = Height;
        SwapDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        SwapDesc.SampleDesc.Count = 1;
        SwapDesc.SampleDesc.Quality = 0;
        SwapDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        SwapDesc.BufferCount = 2;
        SwapDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        SwapDesc.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;
        SwapDesc.Flags = 0;

        Microsoft::WRL::ComPtr<IDXGISwapChain1> RawSwapChain;
        if (FAILED(Factory->CreateSwapChainForHwnd(S.CommandQueue.Get(), Window, &SwapDesc, nullptr, nullptr,
                                                   &RawSwapChain)))
            return false;
        if (FAILED(RawSwapChain.As(&S.SwapChain)))
            return false;
        if (FAILED(Factory->MakeWindowAssociation(Window, DXGI_MWA_NO_ALT_ENTER)))
        {
        }

        // Render-target descriptor heap (one RTV per back buffer).
        D3D12_DESCRIPTOR_HEAP_DESC RtHeapDesc = {};
        RtHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        RtHeapDesc.NumDescriptors = 2;
        if (FAILED(S.Device->CreateDescriptorHeap(&RtHeapDesc, IID_PPV_ARGS(&S.RtHeap))))
            return false;
        S.RtDescriptorSize = S.Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        S.RtCpuHandles[0] = S.RtHeap->GetCPUDescriptorHandleForHeapStart();
        S.RtCpuHandles[1].ptr = S.RtCpuHandles[0].ptr + S.RtDescriptorSize;

        for (std::uint32_t Index = 0; Index < 2; ++Index)
        {
            Microsoft::WRL::ComPtr<ID3D12Resource> BackBuffer;
            if (FAILED(S.SwapChain->GetBuffer(Index, IID_PPV_ARGS(&BackBuffer))))
                return false;
            S.Device->CreateRenderTargetView(BackBuffer.Get(), nullptr, S.RtCpuHandles[Index]);
        }

        // Shader-visible SRV heap.
        D3D12_DESCRIPTOR_HEAP_DESC SrvHeapDesc = {};
        SrvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        SrvHeapDesc.NumDescriptors = SrvDescriptorCount;
        SrvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(S.Device->CreateDescriptorHeap(&SrvHeapDesc, IID_PPV_ARGS(&S.SrvHeap))))
            return false;
        S.SrvDescriptorSize = S.Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        S.SrvHeapCpuStart = S.SrvHeap->GetCPUDescriptorHandleForHeapStart();
        S.SrvHeapGpuStart = S.SrvHeap->GetGPUDescriptorHandleForHeapStart();

        // Root signature: root constants (projection) + one SRV descriptor
        // table + a static linear/clamp sampler.
        D3D12_DESCRIPTOR_RANGE SrvRange = {};
        SrvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        SrvRange.NumDescriptors = 1;
        SrvRange.BaseShaderRegister = 0;
        SrvRange.RegisterSpace = 0;
        SrvRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

        D3D12_ROOT_DESCRIPTOR_TABLE SrvTable = {};
        SrvTable.NumDescriptorRanges = 1;
        SrvTable.pDescriptorRanges = &SrvRange;

        D3D12_ROOT_PARAMETER RootParams[2] = {};
        RootParams[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        RootParams[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        RootParams[0].Constants.ShaderRegister = 0;
        RootParams[0].Constants.RegisterSpace = 0;
        RootParams[0].Constants.Num32BitValues = 4;
        RootParams[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        RootParams[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        RootParams[1].DescriptorTable = SrvTable;

        D3D12_STATIC_SAMPLER_DESC Sampler = {};
        Sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        Sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        Sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        Sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        Sampler.MipLODBias = 0.f;
        Sampler.MaxAnisotropy = 1;
        Sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        Sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
        Sampler.MinLOD = 0.f;
        Sampler.MaxLOD = 0.f;
        Sampler.ShaderRegister = 0;
        Sampler.RegisterSpace = 0;
        Sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_ROOT_SIGNATURE_DESC RsDesc = {};
        RsDesc.NumParameters = 2;
        RsDesc.pParameters = RootParams;
        RsDesc.NumStaticSamplers = 1;
        RsDesc.pStaticSamplers = &Sampler;
        RsDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

        Microsoft::WRL::ComPtr<ID3DBlob> RsBlob;
        Microsoft::WRL::ComPtr<ID3DBlob> RsErrors;
        if (FAILED(D3D12SerializeRootSignature(&RsDesc, D3D_ROOT_SIGNATURE_VERSION_1, &RsBlob, &RsErrors)))
            return false;
        if (FAILED(S.Device->CreateRootSignature(0, RsBlob->GetBufferPointer(), RsBlob->GetBufferSize(),
                                                 IID_PPV_ARGS(&S.RootSignature))))
            return false;

        if (!CreatePipelineStates())
            return false;

        SetSurfaceSize(Width, Height);
        return true;
    }

    bool Renderer::CreatePipelineStates()
    {
        Implementation& S = *State;

        auto VertexCode = CompileShader(VertexShaderSource.data(), "VertexMain", "vs_5_1");
        if (!VertexCode)
            return false;
        auto PixelCode = CompileShader(PixelShaderSource.data(), "PixelMain", "ps_5_1");
        if (!PixelCode)
            return false;

        D3D12_INPUT_ELEMENT_DESC InputElements[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R16G16_UNORM, 0, 8, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};

        auto BuildPso = [&](D3D12_PRIMITIVE_TOPOLOGY_TYPE TopologyType, Microsoft::WRL::ComPtr<ID3D12PipelineState>& Out) {
            D3D12_GRAPHICS_PIPELINE_STATE_DESC PsoDesc = {};
            PsoDesc.pRootSignature = S.RootSignature.Get();
            PsoDesc.VS = {VertexCode->GetBufferPointer(), VertexCode->GetBufferSize()};
            PsoDesc.PS = {PixelCode->GetBufferPointer(), PixelCode->GetBufferSize()};
            PsoDesc.InputLayout.pInputElementDescs = InputElements;
            PsoDesc.InputLayout.NumElements = 3;
            PsoDesc.PrimitiveTopologyType = TopologyType;
            PsoDesc.NumRenderTargets = 1;
            PsoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
            PsoDesc.SampleDesc.Count = 1;
            PsoDesc.SampleDesc.Quality = 0;
            // A zero-initialized desc leaves SampleMask=0, which masks out every
            // sample and silently kills all rasterization. Enable all samples.
            PsoDesc.SampleMask = UINT_MAX;

            D3D12_BLEND_DESC& Blend = PsoDesc.BlendState;
            Blend.RenderTarget[0].BlendEnable = TRUE;
            Blend.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
            Blend.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
            Blend.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
            Blend.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
            Blend.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
            Blend.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
            Blend.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

            PsoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
            PsoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
            PsoDesc.RasterizerState.DepthClipEnable = TRUE;

            PsoDesc.DepthStencilState.DepthEnable = FALSE;
            PsoDesc.DepthStencilState.StencilEnable = FALSE;

            if (FAILED(S.Device->CreateGraphicsPipelineState(&PsoDesc, IID_PPV_ARGS(&Out))))
                return false;
            return true;
        };

        if (!BuildPso(D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, S.PsTriangle))
            return false;
        if (!BuildPso(D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE, S.PsLine))
            return false;
        return true;
    }

    void Renderer::WaitForGpu()
    {
        Implementation& S = *State;
        const std::uint64_t Target = S.FenceValue;
        if (S.Fence && S.Fence->GetCompletedValue() < Target)
        {
            ResetEvent(S.FenceEvent);
            if (SUCCEEDED(S.Fence->SetEventOnCompletion(Target, S.FenceEvent)))
                WaitForSingleObject(S.FenceEvent, INFINITE);
        }
    }

    bool Renderer::ResizeSurface(std::uint32_t Width, std::uint32_t Height)
    {
        Implementation& S = *State;
        if (Width == 0 || Height == 0)
            return false;

        // The back buffers must not be in flight while they are resized.
        WaitForGpu();

        if (FAILED(S.SwapChain->ResizeBuffers(0, Width, Height, DXGI_FORMAT_UNKNOWN, 0)))
            return false;

        for (std::uint32_t Index = 0; Index < 2; ++Index)
        {
            Microsoft::WRL::ComPtr<ID3D12Resource> BackBuffer;
            if (FAILED(S.SwapChain->GetBuffer(Index, IID_PPV_ARGS(&BackBuffer))))
                return false;
            S.Device->CreateRenderTargetView(BackBuffer.Get(), nullptr, S.RtCpuHandles[Index]);
        }

        SetSurfaceSize(Width, Height);
        return true;
    }

    void Renderer::StartFrame()
    {
        Implementation& S = *State;
        if (!S.SwapChain)
            return;

        // The previous present waited for the GPU, so the allocator and the
        // mapped geometry buffers are safe to reuse here.
        if (FAILED(S.CommandAllocator->Reset()))
            return;
        if (FAILED(S.CommandList->Reset(S.CommandAllocator.Get(), nullptr)))
            return;

        S.BackBufferIndex = S.SwapChain->GetCurrentBackBufferIndex();
        if (FAILED(S.SwapChain->GetBuffer(S.BackBufferIndex, IID_PPV_ARGS(&S.CurrentBackBuffer))))
            return;
        S.CurrentRtHandle = S.RtCpuHandles[S.BackBufferIndex];

        // PRESENT -> RENDER_TARGET so the back buffer can be drawn into.
        D3D12_RESOURCE_BARRIER Barrier = {};
        Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        Barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
        Barrier.Transition.pResource = S.CurrentBackBuffer.Get();
        Barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        Barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
        Barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        S.CommandList->ResourceBarrier(1, &Barrier);

        S.CommandList->OMSetRenderTargets(1, &S.CurrentRtHandle, FALSE, nullptr);

        const float Width = static_cast<float>(GetWidth() > 0 ? GetWidth() : 1);
        const float Height = static_cast<float>(GetHeight() > 0 ? GetHeight() : 1);

        D3D12_VIEWPORT Viewport{0.f, 0.f, Width, Height, 0.f, 1.f};
        S.CommandList->RSSetViewports(1, &Viewport);

        D3D12_RECT FullScissor{0, 0, static_cast<LONG>(Width), static_cast<LONG>(Height)};
        S.CommandList->RSSetScissorRects(1, &FullScissor);

        S.CommandList->SetGraphicsRootSignature(S.RootSignature.Get());
        ID3D12DescriptorHeap* Heaps[] = {S.SrvHeap.Get()};
        S.CommandList->SetDescriptorHeaps(1, Heaps);

        // Direct3D clip space has +Y up and the viewport flips Y, so the pixel
        // Y scale is negative (pixel row 0 maps to NDC +1).
        const float Transform[4] = {2.f / Width, -2.f / Height, -1.f, 1.f};
        S.CommandList->SetGraphicsRoot32BitConstants(0, 4, Transform, 0);
    }

    void Renderer::ClearSurface(Color ClearColor)
    {
        Implementation& S = *State;
        if (!S.CommandList)
            return;
        const float Clear[4] = {ClearColor.R / 255.f, ClearColor.G / 255.f, ClearColor.B / 255.f,
                                ClearColor.A / 255.f};
        S.CommandList->ClearRenderTargetView(S.CurrentRtHandle, Clear, 0, nullptr);
    }

    bool Renderer::UploadTextureRegion(Microsoft::WRL::ComPtr<ID3D12Resource>& Resource,
                                      D3D12_RESOURCE_STATES& InOutState, std::uint32_t DestinationX,
                                      std::uint32_t DestinationY, std::uint32_t Width, std::uint32_t Height,
                                      const void* Pixels)
    {
        Implementation& S = *State;
        if (!Resource || !Pixels || Width == 0 || Height == 0)
            return false;

        const std::uint32_t SourceRowBytes = Width * 4u;
        const std::uint32_t RowPitch = static_cast<std::uint32_t>(AlignTo(SourceRowBytes, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT));
        const std::uint64_t BufferSize = static_cast<std::uint64_t>(RowPitch) * Height;

        if (!S.StagingBuffer || S.StagingCapacity < BufferSize)
        {
            if (S.StagingBuffer)
            {
                if (S.StagingMapped)
                    S.StagingBuffer->Unmap(0, nullptr);
                S.StagingBuffer.Reset();
                S.StagingMapped = nullptr;
            }
            if (!CreateUploadBuffer(S.Device, static_cast<std::size_t>(BufferSize), S.StagingBuffer, S.StagingMapped))
                return false;
            S.StagingCapacity = static_cast<std::size_t>(BufferSize);
        }

        const std::uint8_t* Source = static_cast<const std::uint8_t*>(Pixels);
        std::uint8_t* Destination = static_cast<std::uint8_t*>(S.StagingMapped);
        for (std::uint32_t Row = 0; Row < Height; ++Row)
        {
            std::memcpy(Destination + static_cast<std::uint64_t>(Row) * RowPitch,
                        Source + static_cast<std::uint64_t>(Row) * SourceRowBytes, SourceRowBytes);
        }

        if (FAILED(S.UploadAllocator->Reset()))
            return false;
        if (FAILED(S.UploadCommandList->Reset(S.UploadAllocator.Get(), nullptr)))
            return false;

        D3D12_RESOURCE_BARRIER Barrier = {};
        Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        Barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
        Barrier.Transition.pResource = Resource.Get();
        Barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        Barrier.Transition.StateBefore = InOutState;
        Barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
        S.UploadCommandList->ResourceBarrier(1, &Barrier);

        D3D12_PLACED_SUBRESOURCE_FOOTPRINT Footprint = {};
        Footprint.Offset = 0;
        Footprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        Footprint.Footprint.Width = Width;
        Footprint.Footprint.Height = Height;
        Footprint.Footprint.Depth = 1;
        Footprint.Footprint.RowPitch = RowPitch;

        D3D12_TEXTURE_COPY_LOCATION DestinationLocation = {};
        DestinationLocation.pResource = Resource.Get();
        DestinationLocation.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        DestinationLocation.SubresourceIndex = 0;

        D3D12_TEXTURE_COPY_LOCATION SourceLocation = {};
        SourceLocation.pResource = S.StagingBuffer.Get();
        SourceLocation.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        SourceLocation.PlacedFootprint = Footprint;

        D3D12_BOX SourceBox = {};
        SourceBox.left = 0;
        SourceBox.top = 0;
        SourceBox.front = 0;
        SourceBox.right = Width;
        SourceBox.bottom = Height;
        SourceBox.back = 1;

        S.UploadCommandList->CopyTextureRegion(&DestinationLocation, DestinationX, DestinationY, 0, &SourceLocation,
                                               &SourceBox);

        Barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        Barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        S.UploadCommandList->ResourceBarrier(1, &Barrier);

        S.UploadCommandList->Close();

        ID3D12CommandList* Lists[] = {S.UploadCommandList.Get()};
        S.CommandQueue->ExecuteCommandLists(1, Lists);

        ++S.UploadFenceValue;
        if (FAILED(S.CommandQueue->Signal(S.UploadFence.Get(), S.UploadFenceValue)))
            return false;
        if (S.UploadFence->GetCompletedValue() < S.UploadFenceValue)
        {
            ResetEvent(S.UploadFenceEvent);
            if (SUCCEEDED(S.UploadFence->SetEventOnCompletion(S.UploadFenceValue, S.UploadFenceEvent)))
                WaitForSingleObject(S.UploadFenceEvent, INFINITE);
        }

        InOutState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        return true;
    }

    bool Renderer::LoadTexture(std::uint32_t Slot, std::uint32_t Width, std::uint32_t Height, const void* Pixels)
    {
        Implementation& S = *State;
        if (Width == 0 || Height == 0)
            return false;

        S.Textures.erase(Slot);

        std::uint32_t SrvOffset;
        if (!S.FreeSrvOffsets.empty())
        {
            SrvOffset = S.FreeSrvOffsets.back();
            S.FreeSrvOffsets.pop_back();
        }
        else
        {
            SrvOffset = S.NextSrvOffset++;
        }
        if (SrvOffset >= SrvDescriptorCount)
            return false;

        D3D12_HEAP_PROPERTIES HeapProps = {};
        HeapProps.Type = D3D12_HEAP_TYPE_DEFAULT;
        HeapProps.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        HeapProps.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
        HeapProps.CreationNodeMask = 1;
        HeapProps.VisibleNodeMask = 1;

        D3D12_RESOURCE_DESC ResDesc = {};
        ResDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        ResDesc.Width = Width;
        ResDesc.Height = Height;
        ResDesc.MipLevels = 1;
        ResDesc.DepthOrArraySize = 1;
        ResDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        ResDesc.SampleDesc.Count = 1;
        ResDesc.SampleDesc.Quality = 0;
        ResDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

        Microsoft::WRL::ComPtr<ID3D12Resource> Resource;
        if (FAILED(S.Device->CreateCommittedResource(&HeapProps, D3D12_HEAP_FLAG_NONE, &ResDesc,
                                                     D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&Resource))))
            return false;

        D3D12_CPU_DESCRIPTOR_HANDLE SrvCpu = S.SrvHeapCpuStart;
        SrvCpu.ptr += static_cast<SIZE_T>(SrvOffset) * S.SrvDescriptorSize;

        D3D12_SHADER_RESOURCE_VIEW_DESC SrvDesc = {};
        SrvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        SrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        SrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        SrvDesc.Texture2D.MostDetailedMip = 0;
        SrvDesc.Texture2D.MipLevels = 1;
        SrvDesc.Texture2D.ResourceMinLODClamp = 0.f;
        S.Device->CreateShaderResourceView(Resource.Get(), &SrvDesc, SrvCpu);

        D3D12_GPU_DESCRIPTOR_HANDLE SrvGpu = S.SrvHeapGpuStart;
        SrvGpu.ptr += static_cast<SIZE_T>(SrvOffset) * S.SrvDescriptorSize;

        TextureEntry Entry;
        Entry.Resource = Resource;
        Entry.SrvCpu = SrvCpu;
        Entry.SrvGpu = SrvGpu;
        Entry.SrvOffset = SrvOffset;
        Entry.Width = Width;
        Entry.Height = Height;
        Entry.State = D3D12_RESOURCE_STATE_COMMON;

        if (Pixels && !UploadTextureRegion(Entry.Resource, Entry.State, 0, 0, Width, Height, Pixels))
            return false;

        S.Textures.emplace(Slot, Entry);
        return true;
    }

    void Renderer::WriteTexture(std::uint32_t Slot, std::uint32_t X, std::uint32_t Y, std::uint32_t Width,
                                std::uint32_t Height, const void* Pixels)
    {
        Implementation& S = *State;
        auto Iter = S.Textures.find(Slot);
        if (Iter == S.Textures.end() || !Iter->second.Resource || !Pixels || Width == 0 || Height == 0)
            return;
        if (X + Width > Iter->second.Width || Y + Height > Iter->second.Height)
            return;

        UploadTextureRegion(Iter->second.Resource, Iter->second.State, X, Y, Width, Height, Pixels);
    }

    void Renderer::UnloadTexture(std::uint32_t Slot)
    {
        Implementation& S = *State;
        auto Iter = S.Textures.find(Slot);
        if (Iter == S.Textures.end())
            return;

        if (Iter->second.SrvOffset < SrvDescriptorCount)
            S.FreeSrvOffsets.push_back(Iter->second.SrvOffset);
        S.Textures.erase(Iter);
    }

    bool Renderer::ReserveGeometry(std::size_t VertexBytes, std::size_t IndexBytes)
    {
        Implementation& S = *State;
        S.CurrentVertexBytes = VertexBytes;
        S.CurrentIndexBytes = IndexBytes;

        if (VertexBytes > S.VertexCapacity)
        {
            const std::size_t NewCapacity = (std::max)(VertexBytes * 2, std::size_t(256 * 1024));
            if (S.VertexBuffer)
            {
                if (S.VertexMapped)
                    S.VertexBuffer->Unmap(0, nullptr);
                S.VertexBuffer.Reset();
                S.VertexMapped = nullptr;
            }
            if (!CreateUploadBuffer(S.Device, NewCapacity, S.VertexBuffer, S.VertexMapped))
                return false;
            S.VertexCapacity = NewCapacity;
        }

        if (IndexBytes > S.IndexCapacity)
        {
            const std::size_t NewCapacity = (std::max)(IndexBytes * 2, std::size_t(256 * 1024));
            if (S.IndexBuffer)
            {
                if (S.IndexMapped)
                    S.IndexBuffer->Unmap(0, nullptr);
                S.IndexBuffer.Reset();
                S.IndexMapped = nullptr;
            }
            if (!CreateUploadBuffer(S.Device, NewCapacity, S.IndexBuffer, S.IndexMapped))
                return false;
            S.IndexCapacity = NewCapacity;
        }

        return S.VertexBuffer && S.IndexBuffer;
    }

    void Renderer::WriteVertexData(const void* Data, std::size_t Offset, std::size_t Bytes)
    {
        Implementation& S = *State;
        if (!S.VertexMapped || !Data || Bytes == 0)
            return;
        const std::size_t CopyBytes = (std::min)(Bytes, S.VertexCapacity - Offset);
        if (CopyBytes > 0)
            std::memcpy(static_cast<std::uint8_t*>(S.VertexMapped) + Offset, static_cast<const std::uint8_t*>(Data),
                        CopyBytes);
    }

    void Renderer::WriteIndexData(const void* Data, std::size_t Offset, std::size_t Bytes)
    {
        Implementation& S = *State;
        if (!S.IndexMapped || !Data || Bytes == 0)
            return;
        const std::size_t CopyBytes = (std::min)(Bytes, S.IndexCapacity - Offset);
        if (CopyBytes > 0)
            std::memcpy(static_cast<std::uint8_t*>(S.IndexMapped) + Offset, static_cast<const std::uint8_t*>(Data),
                        CopyBytes);
    }

    void Renderer::SubmitBatches(std::span<const DrawBatch> Batches)
    {
        Implementation& S = *State;
        if (!S.CommandList || !S.VertexBuffer || !S.IndexBuffer)
            return;

        D3D12_VERTEX_BUFFER_VIEW VertexView = {};
        VertexView.BufferLocation = S.VertexBuffer->GetGPUVirtualAddress();
        VertexView.SizeInBytes = static_cast<UINT>((std::min)(S.CurrentVertexBytes, S.VertexCapacity));
        VertexView.StrideInBytes = sizeof(GpuVertex);
        S.CommandList->IASetVertexBuffers(0, 1, &VertexView);

        D3D12_INDEX_BUFFER_VIEW IndexView = {};
        IndexView.BufferLocation = S.IndexBuffer->GetGPUVirtualAddress();
        IndexView.SizeInBytes = static_cast<UINT>((std::min)(S.CurrentIndexBytes, S.IndexCapacity));
        IndexView.Format = DXGI_FORMAT_R32_UINT;
        S.CommandList->IASetIndexBuffer(&IndexView);

        const std::uint32_t FullRight = GetWidth();
        const std::uint32_t FullBottom = GetHeight();

        Microsoft::WRL::ComPtr<ID3D12PipelineState> CurrentPipeline;
        bool CurrentIsLine = false;

        for (const DrawBatch& Batch : Batches)
        {
            auto Iter = S.Textures.find(Batch.Texture);
            if (Iter == S.Textures.end() || !Iter->second.Resource)
                continue;

            const bool IsLine = Batch.Topology == PrimitiveTopology::LineList;
            Microsoft::WRL::ComPtr<ID3D12PipelineState>& Pipeline = IsLine ? S.PsLine : S.PsTriangle;
            if (Pipeline != CurrentPipeline || IsLine != CurrentIsLine)
            {
                S.CommandList->SetPipelineState(Pipeline.Get());
                S.CommandList->IASetPrimitiveTopology(IsLine ? D3D10_PRIMITIVE_TOPOLOGY_LINELIST
                                                             : D3D10_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                CurrentPipeline = Pipeline;
                CurrentIsLine = IsLine;
            }

            D3D12_RECT Scissor;
            if (Batch.HasScissor && !Batch.Scissor.IsEmpty())
            {
                Scissor.left = Batch.Scissor.Left;
                Scissor.top = Batch.Scissor.Top;
                Scissor.right = Batch.Scissor.Right;
                Scissor.bottom = Batch.Scissor.Bottom;
            }
            else
            {
                Scissor.left = 0;
                Scissor.top = 0;
                Scissor.right = static_cast<LONG>(FullRight);
                Scissor.bottom = static_cast<LONG>(FullBottom);
            }
            S.CommandList->RSSetScissorRects(1, &Scissor);

            S.CommandList->SetGraphicsRootDescriptorTable(1, Iter->second.SrvGpu);

            S.CommandList->DrawIndexedInstanced(Batch.IndexCount, 1, Batch.StartIndex, 0, 0);
        }
    }

    bool Renderer::PresentSurface(bool VSync)
    {
        Implementation& S = *State;
        if (!S.CommandList || !S.CurrentBackBuffer)
            return false;

        // RENDER_TARGET -> PRESENT so the swap chain can scan the back buffer.
        D3D12_RESOURCE_BARRIER Barrier = {};
        Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        Barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
        Barrier.Transition.pResource = S.CurrentBackBuffer.Get();
        Barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        Barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        Barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
        S.CommandList->ResourceBarrier(1, &Barrier);

        S.CommandList->Close();

        ID3D12CommandList* Lists[] = {S.CommandList.Get()};
        S.CommandQueue->ExecuteCommandLists(1, Lists);

        ++S.FenceValue;
        if (FAILED(S.CommandQueue->Signal(S.Fence.Get(), S.FenceValue)))
            return false;

        // Bring the GPU idle before presenting (and before the next frame
        // rewrites the mapped geometry buffers).
        WaitForGpu();

        return SUCCEEDED(S.SwapChain->Present(VSync ? 1 : 0, 0));
    }

    ID3D12Device* Renderer::GetDevice() const noexcept { return State->Device.Get(); }
    ID3D12CommandQueue* Renderer::GetCommandQueue() const noexcept { return State->CommandQueue.Get(); }
} // namespace Immediate::DirectX12