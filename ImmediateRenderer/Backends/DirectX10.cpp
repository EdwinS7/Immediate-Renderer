#include "DirectX10.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>

#include <dxgi.h>
#include <d3dcompiler.h>

#pragma comment(lib, "d3d10.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")

namespace Immediate::DirectX10
{
    namespace
    {
        // D3D10 vertex input has no UNORM16 format, but the 16-byte GpuVertex
        // can still be read verbatim with overlapping elements: POSITION as
        // R32G32B32A32_FLOAT (uses .xy), TEXCOORD0 as R16G16B16A16_UNORM at
        // byte 8 (uses .xy) and COLOR0 as R8G8B8A8_UNORM at byte 12. All
        // three formats are core D3D10 buffer formats; no CPU conversion.
        constexpr std::string_view VertexShaderSource = R"(
            cbuffer Projection : register(b0) {
                float2 Scale;
                float2 Translate;
            };

            struct VertexInput {
                float4 Position : POSITION;
                float4 TexCoord : TEXCOORD0;
                float4 Color    : COLOR0;
            };

            struct PixelInput {
                float4 Position : SV_POSITION;
                float4 Color    : COLOR0;
                float2 TexCoord : TEXCOORD0;
            };

            PixelInput VertexMain(VertexInput Input) {
                PixelInput Output;
                Output.Position = float4(Input.Position.xy * Scale + Translate, 0.0f, 1.0f);
                Output.Color = Input.Color;
                Output.TexCoord = Input.TexCoord.xy;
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
            Microsoft::WRL::ComPtr<ID3D10Texture2D> Texture;
            Microsoft::WRL::ComPtr<ID3D10ShaderResourceView> View;
        };
    } // namespace

    struct Renderer::Implementation
    {
        Microsoft::WRL::ComPtr<ID3D10Device> Device;
        Microsoft::WRL::ComPtr<IDXGISwapChain> SwapChain;
        Microsoft::WRL::ComPtr<ID3D10RenderTargetView> RenderTargetView;
        Microsoft::WRL::ComPtr<ID3D10VertexShader> VertexShader;
        Microsoft::WRL::ComPtr<ID3D10PixelShader> PixelShader;
        Microsoft::WRL::ComPtr<ID3D10BlendState> BlendState;
        Microsoft::WRL::ComPtr<ID3D10SamplerState> LinearSampler;
        Microsoft::WRL::ComPtr<ID3D10Buffer> ProjectionBuffer;
        Microsoft::WRL::ComPtr<ID3D10RasterizerState> RasterizerState;
        Microsoft::WRL::ComPtr<ID3D10Buffer> VertexBuffer;
        Microsoft::WRL::ComPtr<ID3D10Buffer> IndexBuffer;
        std::size_t VertexCapacity = 0; // bytes
        std::size_t IndexCapacity = 0;

        // Optional MSAA, resolved into the back buffer before present.
        bool UseMsaa = false;
        std::uint32_t MsaaSampleCount = 1;
        Microsoft::WRL::ComPtr<ID3D10Texture2D> MsaaTexture;
        Microsoft::WRL::ComPtr<ID3D10RenderTargetView> MsaaRenderTargetView;
        Microsoft::WRL::ComPtr<ID3D10Texture2D> BackBufferTexture;

        // Shared staging texture for texture uploads.
        Microsoft::WRL::ComPtr<ID3D10Texture2D> StagingTexture;
        std::uint32_t StagingWidth = 0;
        std::uint32_t StagingHeight = 0;

        std::unordered_map<std::uint32_t, TextureEntry> Textures;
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

    Renderer::~Renderer() = default;

    bool Renderer::CreateDevice(const RendererDescription& Description)
    {
        HWND Window = reinterpret_cast<HWND>(Description.Window);

        UINT CreationFlags = 0;
#if defined(_DEBUG)
        CreationFlags |= D3D10_CREATE_DEVICE_DEBUG;
#endif

        if (FAILED(D3D10CreateDevice(nullptr, D3D10_DRIVER_TYPE_HARDWARE, nullptr, CreationFlags, D3D10_SDK_VERSION,
                                     State->Device.GetAddressOf())))
        {
            if (FAILED(D3D10CreateDevice(nullptr, D3D10_DRIVER_TYPE_HARDWARE, nullptr, 0, D3D10_SDK_VERSION,
                                         State->Device.GetAddressOf())))
                return false;
        }

        Microsoft::WRL::ComPtr<IDXGIDevice> DxgiDevice;
        if (FAILED(State->Device->QueryInterface(IID_PPV_ARGS(&DxgiDevice))))
            return false;

        Microsoft::WRL::ComPtr<IDXGIAdapter> Adapter;
        if (FAILED(DxgiDevice->GetAdapter(Adapter.GetAddressOf())))
            return false;

        Microsoft::WRL::ComPtr<IDXGIFactory> Factory;
        if (FAILED(Adapter->GetParent(IID_PPV_ARGS(&Factory))))
            return false;

        RECT Client = {0, 0, 1, 1};
        GetClientRect(Window, &Client);
        UINT Width = static_cast<UINT>(Client.right - Client.left);
        UINT Height = static_cast<UINT>(Client.bottom - Client.top);
        if (Width == 0 || Height == 0)
            return false;

        DXGI_SWAP_CHAIN_DESC Settings{};
        Settings.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        Settings.BufferDesc.Width = Width;
        Settings.BufferDesc.Height = Height;
        Settings.BufferDesc.RefreshRate.Numerator = 0;
        Settings.BufferDesc.RefreshRate.Denominator = 1;
        Settings.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        Settings.OutputWindow = Window;
        Settings.SampleDesc.Count = 1;
        Settings.SampleDesc.Quality = 0;
        Settings.BufferCount = 1; // DISCARD ignores the count
        Settings.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        Settings.Windowed = TRUE;

        if (FAILED(Factory->CreateSwapChain(State->Device.Get(), &Settings, State->SwapChain.GetAddressOf())))
            return false;

        Factory->MakeWindowAssociation(Window, DXGI_MWA_NO_ALT_ENTER);

        Microsoft::WRL::ComPtr<ID3D10Texture2D> BackBuffer;
        if (FAILED(State->SwapChain->GetBuffer(0, IID_PPV_ARGS(BackBuffer.GetAddressOf()))))
            return false;
        State->BackBufferTexture = BackBuffer;

        if (FAILED(State->Device->CreateRenderTargetView(BackBuffer.Get(), nullptr,
                                                         State->RenderTargetView.GetAddressOf())))
            return false;

        auto VertexCode = CompileShader(VertexShaderSource.data(), "VertexMain", "vs_4_0");
        if (!VertexCode)
            return false;
        if (FAILED(State->Device->CreateVertexShader(VertexCode->GetBufferPointer(), VertexCode->GetBufferSize(),
                                                     State->VertexShader.GetAddressOf())))
            return false;

        auto PixelCode = CompileShader(PixelShaderSource.data(), "PixelMain", "ps_4_0");
        if (!PixelCode)
            return false;
        if (FAILED(State->Device->CreatePixelShader(PixelCode->GetBufferPointer(), PixelCode->GetBufferSize(),
                                                    State->PixelShader.GetAddressOf())))
            return false;

        // Overlapping input elements over the 16-byte GpuVertex (see above).
        D3D10_INPUT_ELEMENT_DESC InputElements[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D10_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R16G16B16A16_UNORM, 0, 8, D3D10_INPUT_PER_VERTEX_DATA, 0},
            {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12, D3D10_INPUT_PER_VERTEX_DATA, 0}};

        Microsoft::WRL::ComPtr<ID3D10InputLayout> InputLayout;
        if (FAILED(State->Device->CreateInputLayout(InputElements, 3, VertexCode->GetBufferPointer(),
                                                    VertexCode->GetBufferSize(), InputLayout.GetAddressOf())))
            return false;
        State->Device->IASetInputLayout(InputLayout.Get());

        // Straight-alpha blending.
        D3D10_BLEND_DESC Blend{};
        Blend.AlphaToCoverageEnable = FALSE;
        Blend.BlendEnable[0] = TRUE;
        Blend.SrcBlend = D3D10_BLEND_SRC_ALPHA;
        Blend.DestBlend = D3D10_BLEND_INV_SRC_ALPHA;
        Blend.BlendOp = D3D10_BLEND_OP_ADD;
        Blend.SrcBlendAlpha = D3D10_BLEND_ONE;
        Blend.DestBlendAlpha = D3D10_BLEND_INV_SRC_ALPHA;
        Blend.BlendOpAlpha = D3D10_BLEND_OP_ADD;
        Blend.RenderTargetWriteMask[0] = D3D10_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(State->Device->CreateBlendState(&Blend, State->BlendState.GetAddressOf())))
            return false;

        // Linear sampler for the atlas.
        D3D10_SAMPLER_DESC Sampler{};
        Sampler.Filter = D3D10_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        Sampler.AddressU = D3D10_TEXTURE_ADDRESS_CLAMP;
        Sampler.AddressV = D3D10_TEXTURE_ADDRESS_CLAMP;
        Sampler.AddressW = D3D10_TEXTURE_ADDRESS_CLAMP;
        Sampler.MaxAnisotropy = 1;
        Sampler.ComparisonFunc = D3D10_COMPARISON_NEVER;
        if (FAILED(State->Device->CreateSamplerState(&Sampler, State->LinearSampler.GetAddressOf())))
            return false;

        // Projection constant buffer (multiple of 16 bytes).
        D3D10_BUFFER_DESC BufferDesc{};
        BufferDesc.ByteWidth = 16;
        BufferDesc.Usage = D3D10_USAGE_DYNAMIC;
        BufferDesc.BindFlags = D3D10_BIND_CONSTANT_BUFFER;
        BufferDesc.CPUAccessFlags = D3D10_CPU_ACCESS_WRITE;
        if (FAILED(State->Device->CreateBuffer(&BufferDesc, nullptr, State->ProjectionBuffer.GetAddressOf())))
            return false;

        // Scissor enabled, no culling.
        D3D10_RASTERIZER_DESC Rasterizer{};
        Rasterizer.FillMode = D3D10_FILL_SOLID;
        Rasterizer.CullMode = D3D10_CULL_NONE;
        Rasterizer.ScissorEnable = TRUE;
        Rasterizer.DepthClipEnable = TRUE;
        if (FAILED(State->Device->CreateRasterizerState(&Rasterizer, State->RasterizerState.GetAddressOf())))
            return false;

        SetSurfaceSize(Width, Height);

        if (Description.SampleCount > 1)
            State->UseMsaa = CreateMsaaTarget(Width, Height, Description.SampleCount);

        return true;
    }

    bool Renderer::CreateMsaaTarget(std::uint32_t Width, std::uint32_t Height, std::uint32_t SampleCount)
    {
        State->MsaaRenderTargetView.Reset();
        State->MsaaTexture.Reset();

        SampleCount = (std::min)(SampleCount, 8u);

        D3D10_TEXTURE2D_DESC Desc{};
        Desc.Width = Width;
        Desc.Height = Height;
        Desc.MipLevels = 1;
        Desc.ArraySize = 1;
        Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        Desc.SampleDesc.Count = SampleCount;
        Desc.SampleDesc.Quality = 0;
        Desc.Usage = D3D10_USAGE_DEFAULT;
        Desc.BindFlags = D3D10_BIND_RENDER_TARGET;

        Microsoft::WRL::ComPtr<ID3D10Texture2D> Texture;
        if (FAILED(State->Device->CreateTexture2D(&Desc, nullptr, Texture.GetAddressOf())))
            return false;

        if (FAILED(State->Device->CreateRenderTargetView(Texture.Get(), nullptr,
                                                         State->MsaaRenderTargetView.GetAddressOf())))
            return false;

        State->MsaaTexture = Texture;
        State->MsaaSampleCount = SampleCount;
        return true;
    }

    bool Renderer::ResizeSurface(std::uint32_t Width, std::uint32_t Height)
    {
        if (Width == 0 || Height == 0)
            return false;

        State->RenderTargetView.Reset();

        if (FAILED(State->SwapChain->ResizeBuffers(0, Width, Height, DXGI_FORMAT_UNKNOWN, 0)))
            return false;

        Microsoft::WRL::ComPtr<ID3D10Texture2D> BackBuffer;
        if (FAILED(State->SwapChain->GetBuffer(0, IID_PPV_ARGS(BackBuffer.GetAddressOf()))))
            return false;
        State->BackBufferTexture = BackBuffer;

        if (FAILED(State->Device->CreateRenderTargetView(BackBuffer.Get(), nullptr,
                                                         State->RenderTargetView.GetAddressOf())))
            return false;

        SetSurfaceSize(Width, Height);

        if (State->UseMsaa && !CreateMsaaTarget(Width, Height, State->MsaaSampleCount))
            State->UseMsaa = false;

        return true;
    }

    void Renderer::StartFrame()
    {
        ID3D10Device* Device = State->Device.Get();
        const float Width = static_cast<float>(GetWidth() > 0 ? GetWidth() : 1);
        const float Height = static_cast<float>(GetHeight() > 0 ? GetHeight() : 1);

        ID3D10RenderTargetView* Targets[1]{State->RenderTargetView.Get()};
        if (State->UseMsaa && State->MsaaRenderTargetView)
        {
            D3D10_TEXTURE2D_DESC MsaaDesc{};
            State->MsaaTexture->GetDesc(&MsaaDesc);
            const std::uint32_t MsaaWidth = static_cast<std::uint32_t>(Width);
            const std::uint32_t MsaaHeight = static_cast<std::uint32_t>(Height);
            if (MsaaDesc.Width != MsaaWidth || MsaaDesc.Height != MsaaHeight)
            {
                if (!CreateMsaaTarget(MsaaWidth, MsaaHeight, State->MsaaSampleCount))
                    State->UseMsaa = false;
            }
            if (State->UseMsaa)
                Targets[0] = State->MsaaRenderTargetView.Get();
        }

        Device->OMSetRenderTargets(1, Targets, nullptr);

        D3D10_VIEWPORT Viewport{};
        Viewport.Width = static_cast<UINT>(Width);
        Viewport.Height = static_cast<UINT>(Height);
        Viewport.MinDepth = 0.f;
        Viewport.MaxDepth = 1.f;
        Device->RSSetViewports(1, &Viewport);

        // Pixels -> clip space, +Y down in pixels maps to +Y up in NDC.
        struct Projection
        {
            float Scale[2];
            float Translate[2];
        };
        const Projection ProjectionData{{2.f / Width, -2.f / Height}, {-1.f, 1.f}};

        void* Mapped = nullptr;
        if (SUCCEEDED(State->ProjectionBuffer->Map(D3D10_MAP_WRITE_DISCARD, 0, &Mapped)))
        {
            std::memcpy(Mapped, &ProjectionData, sizeof(ProjectionData));
            State->ProjectionBuffer->Unmap();
        }

        ID3D10Buffer* ProjectionBuffer = State->ProjectionBuffer.Get();
        Device->VSSetConstantBuffers(0, 1, &ProjectionBuffer);
        Device->VSSetShader(State->VertexShader.Get());
        Device->PSSetShader(State->PixelShader.Get());
        Device->PSSetSamplers(0, 1, State->LinearSampler.GetAddressOf());
        Device->OMSetBlendState(State->BlendState.Get(), nullptr, 0xFFFFFFFF);
        Device->OMSetDepthStencilState(nullptr, 0);
        Device->RSSetState(State->RasterizerState.Get());
    }

    void Renderer::ClearSurface(Color ClearColor)
    {
        const float Clear[4]{static_cast<float>(ClearColor.R) / 255.f, static_cast<float>(ClearColor.G) / 255.f,
                             static_cast<float>(ClearColor.B) / 255.f, static_cast<float>(ClearColor.A) / 255.f};
        ID3D10RenderTargetView* Target = State->RenderTargetView.Get();
        if (State->UseMsaa && State->MsaaRenderTargetView)
            Target = State->MsaaRenderTargetView.Get();
        if (Target)
            State->Device->ClearRenderTargetView(Target, Clear);
    }

    bool Renderer::EnsureStagingTexture(std::uint32_t Width, std::uint32_t Height)
    {
        // Exact size only: LoadTexture copies the whole staging subresource with
        // CopyResource, which fails silently when the sizes differ.
        if (State->StagingTexture && State->StagingWidth == Width && State->StagingHeight == Height)
            return true;

        D3D10_TEXTURE2D_DESC Desc{};
        Desc.Width = Width;
        Desc.Height = Height;
        Desc.MipLevels = 1;
        Desc.ArraySize = 1;
        Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        Desc.SampleDesc.Count = 1;
        Desc.Usage = D3D10_USAGE_STAGING;
        Desc.CPUAccessFlags = D3D10_CPU_ACCESS_WRITE;

        Microsoft::WRL::ComPtr<ID3D10Texture2D> Staging;
        if (FAILED(State->Device->CreateTexture2D(&Desc, nullptr, Staging.GetAddressOf())))
            return false;

        State->StagingTexture = Staging;
        State->StagingWidth = Width;
        State->StagingHeight = Height;
        return true;
    }

    bool Renderer::LoadTexture(std::uint32_t Slot, std::uint32_t Width, std::uint32_t Height, const void* Pixels)
    {
        State->Textures.erase(Slot);

        D3D10_TEXTURE2D_DESC Desc{};
        Desc.Width = Width;
        Desc.Height = Height;
        Desc.MipLevels = 1;
        Desc.ArraySize = 1;
        Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        Desc.SampleDesc.Count = 1;
        Desc.Usage = D3D10_USAGE_DEFAULT;
        Desc.BindFlags = D3D10_BIND_SHADER_RESOURCE;

        Microsoft::WRL::ComPtr<ID3D10Texture2D> Texture;
        if (FAILED(State->Device->CreateTexture2D(&Desc, nullptr, Texture.GetAddressOf())))
            return false;

        if (Pixels && Width > 0 && Height > 0)
        {
            if (!EnsureStagingTexture(Width, Height))
                return false;

            D3D10_MAPPED_TEXTURE2D Mapped{};
            if (SUCCEEDED(State->StagingTexture->Map(0, D3D10_MAP_WRITE, 0, &Mapped)))
            {
                const std::size_t SourceRow = static_cast<std::size_t>(Width) * 4;
                for (std::uint32_t Row = 0; Row < Height; ++Row)
                {
                    std::memcpy(static_cast<std::uint8_t*>(Mapped.pData) + Row * Mapped.RowPitch,
                                static_cast<const std::uint8_t*>(Pixels) + Row * SourceRow, SourceRow);
                }
                State->StagingTexture->Unmap(0);
            }

            State->Device->CopyResource(Texture.Get(), State->StagingTexture.Get());
        }

        Microsoft::WRL::ComPtr<ID3D10ShaderResourceView> View;
        if (FAILED(State->Device->CreateShaderResourceView(Texture.Get(), nullptr, View.GetAddressOf())))
            return false;

        TextureEntry Entry{Texture, View};
        State->Textures.emplace(Slot, Entry);
        return true;
    }

    void Renderer::WriteTexture(std::uint32_t Slot, std::uint32_t X, std::uint32_t Y, std::uint32_t Width,
                                std::uint32_t Height, const void* Pixels)
    {
        auto Iter = State->Textures.find(Slot);
        if (Iter == State->Textures.end() || !Iter->second.Texture || !Pixels || Width == 0 || Height == 0)
            return;

        D3D10_TEXTURE2D_DESC TextureDesc{};
        Iter->second.Texture->GetDesc(&TextureDesc);
        if (X + Width > TextureDesc.Width || Y + Height > TextureDesc.Height)
            return;

        if (!EnsureStagingTexture(Width, Height))
            return;

        D3D10_MAPPED_TEXTURE2D Mapped{};
        if (SUCCEEDED(State->StagingTexture->Map(0, D3D10_MAP_WRITE, 0, &Mapped)))
        {
            const std::size_t SourceRow = static_cast<std::size_t>(Width) * 4;
            for (std::uint32_t Row = 0; Row < Height; ++Row)
            {
                std::memcpy(static_cast<std::uint8_t*>(Mapped.pData) + Row * Mapped.RowPitch,
                            static_cast<const std::uint8_t*>(Pixels) + Row * SourceRow, SourceRow);
            }
            State->StagingTexture->Unmap(0);
        }

        D3D10_BOX Box{};
        Box.left = 0;
        Box.top = 0;
        Box.front = 0;
        Box.right = Width;
        Box.bottom = Height;
        Box.back = 1;

        State->Device->CopySubresourceRegion(Iter->second.Texture.Get(), 0, X, Y, 0, State->StagingTexture.Get(), 0,
                                             &Box);
    }

    void Renderer::UnloadTexture(std::uint32_t Slot)
    {
        State->Textures.erase(Slot);
    }

    bool Renderer::ReserveGeometry(std::size_t VertexBytes, std::size_t IndexBytes)
    {
        if (VertexBytes > State->VertexCapacity)
        {
            const std::size_t NewCapacity = (std::max)(VertexBytes * 2, std::size_t(256 * 1024));

            D3D10_BUFFER_DESC Desc{};
            Desc.ByteWidth = static_cast<UINT>(NewCapacity);
            Desc.Usage = D3D10_USAGE_DYNAMIC;
            Desc.BindFlags = D3D10_BIND_VERTEX_BUFFER;
            Desc.CPUAccessFlags = D3D10_CPU_ACCESS_WRITE;

            Microsoft::WRL::ComPtr<ID3D10Buffer> Buffer;
            if (FAILED(State->Device->CreateBuffer(&Desc, nullptr, Buffer.GetAddressOf())))
                return false;
            State->VertexBuffer = Buffer;
            State->VertexCapacity = NewCapacity;
        }

        if (IndexBytes > State->IndexCapacity)
        {
            const std::size_t NewCapacity = (std::max)(IndexBytes * 2, std::size_t(256 * 1024));

            D3D10_BUFFER_DESC Desc{};
            Desc.ByteWidth = static_cast<UINT>(NewCapacity);
            Desc.Usage = D3D10_USAGE_DYNAMIC;
            Desc.BindFlags = D3D10_BIND_INDEX_BUFFER;
            Desc.CPUAccessFlags = D3D10_CPU_ACCESS_WRITE;

            Microsoft::WRL::ComPtr<ID3D10Buffer> Buffer;
            if (FAILED(State->Device->CreateBuffer(&Desc, nullptr, Buffer.GetAddressOf())))
                return false;
            State->IndexBuffer = Buffer;
            State->IndexCapacity = NewCapacity;
        }

        return State->VertexBuffer && State->IndexBuffer;
    }

    void Renderer::WriteVertexData(const void* Data, std::size_t Offset, std::size_t Bytes)
    {
        if (!State->VertexBuffer || !Data || Bytes == 0)
            return;

        void* Mapped = nullptr;
        if (FAILED(State->VertexBuffer->Map(D3D10_MAP_WRITE_DISCARD, 0, &Mapped)))
            return;

        const std::size_t CopyBytes = (std::min)(Bytes, State->VertexCapacity - Offset);
        if (CopyBytes > 0)
            std::memcpy(static_cast<std::uint8_t*>(Mapped) + Offset, static_cast<const std::uint8_t*>(Data),
                        CopyBytes);

        State->VertexBuffer->Unmap();
    }

    void Renderer::WriteIndexData(const void* Data, std::size_t Offset, std::size_t Bytes)
    {
        if (!State->IndexBuffer || !Data || Bytes == 0)
            return;

        void* Mapped = nullptr;
        if (FAILED(State->IndexBuffer->Map(D3D10_MAP_WRITE_DISCARD, 0, &Mapped)))
            return;

        const std::size_t CopyBytes = (std::min)(Bytes, State->IndexCapacity - Offset);
        if (CopyBytes > 0)
            std::memcpy(static_cast<std::uint8_t*>(Mapped) + Offset, static_cast<const std::uint8_t*>(Data),
                        CopyBytes);

        State->IndexBuffer->Unmap();
    }

    void Renderer::SubmitBatches(std::span<const DrawBatch> Batches)
    {
        ID3D10Device* Device = State->Device.Get();

        const UINT VertexStride = sizeof(GpuVertex);
        const UINT VertexOffset = 0;
        ID3D10Buffer* VertexBuffer = State->VertexBuffer.Get();
        Device->IASetVertexBuffers(0, 1, &VertexBuffer, &VertexStride, &VertexOffset);
        Device->IASetIndexBuffer(State->IndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);

        for (const DrawBatch& Batch : Batches)
        {
            auto It = State->Textures.find(Batch.Texture);
            if (It == State->Textures.end() || !It->second.View)
                continue;

            ID3D10ShaderResourceView* View = It->second.View.Get();
            Device->PSSetShaderResources(0, 1, &View);

            if (Batch.HasScissor)
            {
                D3D10_RECT Scissor{Batch.Scissor.Left, Batch.Scissor.Top, Batch.Scissor.Right, Batch.Scissor.Bottom};
                Device->RSSetScissorRects(1, &Scissor);
            }
            else
            {
                D3D10_RECT Full{0, 0, static_cast<LONG>(GetWidth()), static_cast<LONG>(GetHeight())};
                Device->RSSetScissorRects(1, &Full);
            }

            Device->DrawIndexed(Batch.IndexCount, Batch.StartIndex, 0);
        }
    }

    bool Renderer::PresentSurface(bool VSync)
    {
        if (State->UseMsaa && State->MsaaTexture && State->BackBufferTexture)
        {
            State->Device->OMSetRenderTargets(0, nullptr, nullptr);
            State->Device->ResolveSubresource(State->BackBufferTexture.Get(), 0, State->MsaaTexture.Get(), 0,
                                              DXGI_FORMAT_R8G8B8A8_UNORM);
        }
        return SUCCEEDED(State->SwapChain->Present(VSync ? 1 : 0, 0));
    }
} // namespace Immediate::DirectX10