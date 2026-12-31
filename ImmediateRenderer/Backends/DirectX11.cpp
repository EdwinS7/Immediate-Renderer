#include "DirectX11.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include <dxgi1_2.h>
#include <d3dcompiler.h>

namespace Immediate::DirectX11
{
    namespace
    {
        constexpr std::string_view VertexShaderSource = R"(
            cbuffer Projection : register(b0) {
                float2 Scale;
                float2 Translate;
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
                Output.Position = float4(Input.Position * Scale + Translate, 0.0f, 1.0f);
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
            Microsoft::WRL::ComPtr<ID3D11Texture2D> Texture;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> View;
        };

        void UploadSubresource(ID3D11DeviceContext* Context, ID3D11Texture2D* Staging,
                               const std::uint8_t* Data, std::uint32_t Width, std::uint32_t Height)
        {
            D3D11_MAPPED_SUBRESOURCE Mapped{};
            if (SUCCEEDED(Context->Map(Staging, 0, D3D11_MAP_WRITE, 0, &Mapped)))
            {
                const std::size_t SourceRow = static_cast<std::size_t>(Width) * 4;
                for (std::uint32_t Row = 0; Row < Height; ++Row)
                {
                    std::memcpy(static_cast<std::uint8_t*>(Mapped.pData) + Row * Mapped.RowPitch,
                                Data + Row * SourceRow, SourceRow);
                }
                Context->Unmap(Staging, 0);
            }
        }
    } // namespace

    struct Renderer::Implementation
    {
        Microsoft::WRL::ComPtr<ID3D11Device> Device;
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> Context;
        Microsoft::WRL::ComPtr<IDXGISwapChain> SwapChain;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> RenderTargetView;
        Microsoft::WRL::ComPtr<ID3D11VertexShader> VertexShader;
        Microsoft::WRL::ComPtr<ID3D11PixelShader> PixelShader;
        Microsoft::WRL::ComPtr<ID3D11BlendState> BlendState;
        Microsoft::WRL::ComPtr<ID3D11SamplerState> LinearSampler;
        Microsoft::WRL::ComPtr<ID3D11Buffer> ProjectionBuffer;
        Microsoft::WRL::ComPtr<ID3D11RasterizerState> RasterizerState;
        Microsoft::WRL::ComPtr<ID3D11Buffer> VertexBuffer;
        Microsoft::WRL::ComPtr<ID3D11Buffer> IndexBuffer;
        std::size_t VertexCapacity = 0; // bytes
        std::size_t IndexCapacity = 0;

        // Optional MSAA: render into a multisampled target and resolve into
        // the back buffer before present. Falls back to 1x when unavailable.
        bool UseMsaa = false;
        std::uint32_t MsaaSampleCount = 1;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> MsaaTexture;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> MsaaRenderTargetView;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> ActiveRenderTargetView;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> BackBufferTexture;

        // Shared staging texture for texture uploads (one per backend).
        Microsoft::WRL::ComPtr<ID3D11Texture2D> StagingTexture;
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

        D3D_FEATURE_LEVEL FeatureLevels[] = {D3D_FEATURE_LEVEL_11_0};
        UINT CreationFlags = 0;
#if defined(_DEBUG)
        CreationFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, CreationFlags, FeatureLevels, 1,
                                     D3D11_SDK_VERSION, &State->Device, nullptr, &State->Context)))
        {
            if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, FeatureLevels, 1,
                                         D3D11_SDK_VERSION, &State->Device, nullptr, &State->Context)))
            {
                return false;
            }
        }

        Microsoft::WRL::ComPtr<IDXGIDevice> DxgiDevice;
        if (FAILED(State->Device.As(&DxgiDevice)))
            return false;

        Microsoft::WRL::ComPtr<IDXGIAdapter> Adapter;
        if (FAILED(DxgiDevice->GetAdapter(&Adapter)))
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
        Settings.BufferCount = 2;
        Settings.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        Settings.BufferDesc.Width = Width;
        Settings.BufferDesc.Height = Height;
        Settings.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        Settings.OutputWindow = Window;
        Settings.SampleDesc.Count = 1;
        Settings.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        Settings.Windowed = TRUE;

        HRESULT Result = Factory->CreateSwapChain(State->Device.Get(), &Settings, &State->SwapChain);
        if (FAILED(Result))
        {
            Settings.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
            Result = Factory->CreateSwapChain(State->Device.Get(), &Settings, &State->SwapChain);
        }
        if (FAILED(Result))
            return false;

        // alt+enter would fight the present mode
        Factory->MakeWindowAssociation(Window, DXGI_MWA_NO_ALT_ENTER);

        Microsoft::WRL::ComPtr<ID3D11Texture2D> BackBuffer;
        if (FAILED(State->SwapChain->GetBuffer(0, IID_PPV_ARGS(&BackBuffer))))
            return false;

        if (FAILED(State->Device->CreateRenderTargetView(BackBuffer.Get(), nullptr, &State->RenderTargetView)))
            return false;

        auto VertexCode = CompileShader(VertexShaderSource.data(), "VertexMain", "vs_5_0");
        if (!VertexCode)
            return false;
        if (FAILED(State->Device->CreateVertexShader(VertexCode->GetBufferPointer(), VertexCode->GetBufferSize(),
                                                     nullptr, &State->VertexShader)))
            return false;

        auto PixelCode = CompileShader(PixelShaderSource.data(), "PixelMain", "ps_5_0");
        if (!PixelCode)
            return false;
        if (FAILED(State->Device->CreatePixelShader(PixelCode->GetBufferPointer(), PixelCode->GetBufferSize(),
                                                    nullptr, &State->PixelShader)))
            return false;

        // Vertex input layout: 16-byte GpuVertex.
        D3D11_INPUT_ELEMENT_DESC InputElements[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R16G16_UNORM, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 }
        };

        Microsoft::WRL::ComPtr<ID3D11InputLayout> InputLayout;
        if (FAILED(State->Device->CreateInputLayout(InputElements, 3, VertexCode->GetBufferPointer(),
                                                    VertexCode->GetBufferSize(), &InputLayout)))
            return false;
        State->Context->IASetInputLayout(InputLayout.Get());

        // Straight-alpha blending.
        D3D11_BLEND_DESC Blend{};
        Blend.AlphaToCoverageEnable = FALSE;
        Blend.IndependentBlendEnable = FALSE;
        Blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        Blend.RenderTarget[0].BlendEnable = TRUE;
        Blend.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        Blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        Blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        Blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        Blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        Blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        if (FAILED(State->Device->CreateBlendState(&Blend, &State->BlendState)))
            return false;

        // Linear sampler for the atlas.
        D3D11_SAMPLER_DESC Sampler{};
        Sampler.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        Sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        Sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        Sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        Sampler.MipLODBias = 0.f;
        Sampler.MaxAnisotropy = 1;
        Sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
        Sampler.BorderColor[0] = 0.f;
        Sampler.BorderColor[1] = 0.f;
        Sampler.BorderColor[2] = 0.f;
        Sampler.BorderColor[3] = 0.f;
        Sampler.MinLOD = 0.f;
        Sampler.MaxLOD = 0.f;
        if (FAILED(State->Device->CreateSamplerState(&Sampler, &State->LinearSampler)))
            return false;

        // Projection constant buffer.
        // D3D11 requires CPU-writable buffers to be at least 512 bytes.
        // Projection constant buffer. D3D11 constant buffers only need to be
        // a multiple of 16 bytes.
        constexpr UINT ProjectionByteWidth = 16;
        D3D11_BUFFER_DESC BufferDesc{};
        BufferDesc.ByteWidth = ProjectionByteWidth;
        BufferDesc.Usage = D3D11_USAGE_DYNAMIC;
        BufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        BufferDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(State->Device->CreateBuffer(&BufferDesc, nullptr, &State->ProjectionBuffer)))
            return false;

        // Rasterizer with scissor enabled, no culling.
        D3D11_RASTERIZER_DESC Rasterizer{};
        Rasterizer.FillMode = D3D11_FILL_SOLID;
        Rasterizer.CullMode = D3D11_CULL_NONE;
        Rasterizer.ScissorEnable = TRUE;
        Rasterizer.DepthClipEnable = TRUE;
        if (FAILED(State->Device->CreateRasterizerState(&Rasterizer, &State->RasterizerState)))
            return false;

        SetSurfaceSize(Width, Height);

        // Multisampling: best effort; any failure falls back to 1x.
        if (Description.SampleCount > 1)
            State->UseMsaa = CreateMsaaTarget(Width, Height, Description.SampleCount);

        return true;
    }

    bool Renderer::CreateMsaaTarget(std::uint32_t Width, std::uint32_t Height, std::uint32_t SampleCount)
    {
        State->MsaaRenderTargetView.Reset();
        State->MsaaTexture.Reset();

        SampleCount = (std::min)(SampleCount, 8u);

        D3D11_TEXTURE2D_DESC Desc{};
        Desc.Width = Width;
        Desc.Height = Height;
        Desc.MipLevels = 1;
        Desc.ArraySize = 1;
        Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        Desc.SampleDesc.Count = SampleCount;
        Desc.SampleDesc.Quality = 0;
        Desc.Usage = D3D11_USAGE_DEFAULT;
        Desc.BindFlags = D3D11_BIND_RENDER_TARGET;

        Microsoft::WRL::ComPtr<ID3D11Texture2D> Texture;
        if (FAILED(State->Device->CreateTexture2D(&Desc, nullptr, &Texture)))
            return false;

        if (FAILED(State->Device->CreateRenderTargetView(Texture.Get(), nullptr, &State->MsaaRenderTargetView)))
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

        if (FAILED(State->SwapChain->ResizeBuffers(0, Width, Height, DXGI_FORMAT_UNKNOWN,
                                                   DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH)))
        {
            return false;
        }

        Microsoft::WRL::ComPtr<ID3D11Texture2D> BackBuffer;
        if (FAILED(State->SwapChain->GetBuffer(0, IID_PPV_ARGS(&BackBuffer))))
            return false;

        if (FAILED(State->Device->CreateRenderTargetView(BackBuffer.Get(), nullptr, &State->RenderTargetView)))
            return false;

        SetSurfaceSize(Width, Height);

        // Keep the multisampled target at the new size.
        if (State->UseMsaa && !CreateMsaaTarget(Width, Height, State->MsaaSampleCount))
            State->UseMsaa = false;

        return true;
    }

    void Renderer::StartFrame()
    {
        ID3D11DeviceContext* Context = State->Context.Get();
        const float Width = static_cast<float>(GetWidth() > 0 ? GetWidth() : 1);
        const float Height = static_cast<float>(GetHeight() > 0 ? GetHeight() : 1);

        // The back buffer is re-acquired every frame: after a Present it is a
        // new resource (both flip and discard models).
        State->RenderTargetView.Reset();
        Microsoft::WRL::ComPtr<ID3D11Texture2D> BackBuffer;
        if (FAILED(State->SwapChain->GetBuffer(0, IID_PPV_ARGS(&BackBuffer))))
            return;
        if (FAILED(State->Device->CreateRenderTargetView(BackBuffer.Get(), nullptr, &State->RenderTargetView)))
            return;
        State->BackBufferTexture = BackBuffer;

        ID3D11RenderTargetView* Targets[1]{State->RenderTargetView.Get()};
        if (State->UseMsaa && State->MsaaRenderTargetView)
        {
            // Keep the multisampled target in sync with the back buffer.
            D3D11_TEXTURE2D_DESC MsaaDesc{};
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
        State->ActiveRenderTargetView = Targets[0];

        Context->OMSetRenderTargets(1, Targets, nullptr);

        D3D11_VIEWPORT Viewport{};
        Viewport.TopLeftX = 0.f;
        Viewport.TopLeftY = 0.f;
        Viewport.Width = Width;
        Viewport.Height = Height;
        Viewport.MinDepth = 0.f;
        Viewport.MaxDepth = 1.f;
        Context->RSSetViewports(1, &Viewport);

        // Projection: pixels -> clip space. Direct3D clip space has +Y pointing up and
        // the viewport flips Y (y_window = (1 - y_ndc) * H / 2), so the pixel-space
        // Y scale is negative: pixel row 0 (top) maps to NDC +1.
        struct Projection
        {
            float Scale[2];
            float Translate[2];
        };
        Projection ProjectionData{{2.f / Width, -2.f / Height}, {-1.f, 1.f}};

        D3D11_MAPPED_SUBRESOURCE Mapped{};
        if (SUCCEEDED(Context->Map(State->ProjectionBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &Mapped)))
        {
            std::memcpy(Mapped.pData, &ProjectionData, sizeof(ProjectionData));
            Context->Unmap(State->ProjectionBuffer.Get(), 0);
        }

        Context->VSSetConstantBuffers(0, 1, State->ProjectionBuffer.GetAddressOf());
        Context->VSSetShader(State->VertexShader.Get(), nullptr, 0);
        Context->PSSetShader(State->PixelShader.Get(), nullptr, 0);
        Context->PSSetSamplers(0, 1, State->LinearSampler.GetAddressOf());
        Context->OMSetBlendState(State->BlendState.Get(), nullptr, 0xFFFFFFFF);
        Context->OMSetDepthStencilState(nullptr, 0);
        Context->RSSetState(State->RasterizerState.Get());
    }

    void Renderer::ClearSurface(Color ClearColor)
    {
        const float Clear[4]{static_cast<float>(ClearColor.R) / 255.f, static_cast<float>(ClearColor.G) / 255.f,
                             static_cast<float>(ClearColor.B) / 255.f, static_cast<float>(ClearColor.A) / 255.f};
        if (State->ActiveRenderTargetView)
            State->Context->ClearRenderTargetView(State->ActiveRenderTargetView.Get(), Clear);
    }

    bool Renderer::EnsureStagingTexture(std::uint32_t Width, std::uint32_t Height)
    {
        // Exact size only: LoadTexture copies the whole staging subresource with
        // CopyResource, which fails silently when the sizes differ.
        if (State->StagingTexture && State->StagingWidth == Width && State->StagingHeight == Height)
            return true;

        D3D11_TEXTURE2D_DESC Desc{};
        Desc.Width = Width;
        Desc.Height = Height;
        Desc.MipLevels = 1;
        Desc.ArraySize = 1;
        Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        Desc.SampleDesc.Count = 1;
        Desc.SampleDesc.Quality = 0;
        Desc.Usage = D3D11_USAGE_STAGING;
        Desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

        Microsoft::WRL::ComPtr<ID3D11Texture2D> Staging;
        if (FAILED(State->Device->CreateTexture2D(&Desc, nullptr, &Staging)))
            return false;

        State->StagingTexture = Staging;
        State->StagingWidth = Width;
        State->StagingHeight = Height;
        return true;
    }

    bool Renderer::LoadTexture(std::uint32_t Slot, std::uint32_t Width, std::uint32_t Height,
                               const void* Pixels)
    {
        State->Textures.erase(Slot);

        D3D11_TEXTURE2D_DESC Desc{};
        Desc.Width = Width;
        Desc.Height = Height;
        Desc.MipLevels = 1;
        Desc.ArraySize = 1;
        Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        Desc.SampleDesc.Count = 1;
        Desc.SampleDesc.Quality = 0;
        Desc.Usage = D3D11_USAGE_DEFAULT;
        Desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        Desc.CPUAccessFlags = 0;

        Microsoft::WRL::ComPtr<ID3D11Texture2D> Texture;
        if (FAILED(State->Device->CreateTexture2D(&Desc, nullptr, &Texture)))
            return false;

        if (Pixels && Width > 0 && Height > 0)
        {
            if (!EnsureStagingTexture(Width, Height))
                return false;

            UploadSubresource(State->Context.Get(), State->StagingTexture.Get(), static_cast<const std::uint8_t*>(Pixels), Width, Height);
            State->Context->CopyResource(Texture.Get(), State->StagingTexture.Get());
        }

        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> View;
        if (FAILED(State->Device->CreateShaderResourceView(Texture.Get(), nullptr, &View)))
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

        D3D11_TEXTURE2D_DESC TextureDesc{};
        Iter->second.Texture->GetDesc(&TextureDesc);
        if (X + Width > TextureDesc.Width || Y + Height > TextureDesc.Height)
            return;

        if (!EnsureStagingTexture(Width, Height))
            return;

        UploadSubresource(State->Context.Get(), State->StagingTexture.Get(), static_cast<const std::uint8_t*>(Pixels), Width, Height);

        D3D11_BOX Box{};
        Box.left = 0;
        Box.top = 0;
        Box.front = 0;
        Box.right = Width;
        Box.bottom = Height;
        Box.back = 1;

        State->Context->CopySubresourceRegion(Iter->second.Texture.Get(), 0, X, Y, 0, State->StagingTexture.Get(), 0, &Box);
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

            D3D11_BUFFER_DESC Desc{};
            Desc.ByteWidth = static_cast<UINT>(NewCapacity);
            Desc.Usage = D3D11_USAGE_DYNAMIC;
            Desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            Desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

            Microsoft::WRL::ComPtr<ID3D11Buffer> Buffer;
            if (FAILED(State->Device->CreateBuffer(&Desc, nullptr, &Buffer)))
                return false;
            State->VertexBuffer = Buffer;
            State->VertexCapacity = NewCapacity;
        }

        if (IndexBytes > State->IndexCapacity)
        {
            const std::size_t NewCapacity = (std::max)(IndexBytes * 2, std::size_t(256 * 1024));

            D3D11_BUFFER_DESC Desc{};
            Desc.ByteWidth = static_cast<UINT>(NewCapacity);
            Desc.Usage = D3D11_USAGE_DYNAMIC;
            Desc.BindFlags = D3D11_BIND_INDEX_BUFFER;
            Desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

            Microsoft::WRL::ComPtr<ID3D11Buffer> Buffer;
            if (FAILED(State->Device->CreateBuffer(&Desc, nullptr, &Buffer)))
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

        D3D11_MAPPED_SUBRESOURCE Mapped{};
        if (FAILED(State->Context->Map(State->VertexBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &Mapped)))
            return;

        const std::size_t CopyBytes = (std::min)(Bytes, State->VertexCapacity - Offset);
        if (CopyBytes > 0)
            std::memcpy(static_cast<std::uint8_t*>(Mapped.pData) + Offset, static_cast<const std::uint8_t*>(Data), CopyBytes);

        State->Context->Unmap(State->VertexBuffer.Get(), 0);
    }

    void Renderer::WriteIndexData(const void* Data, std::size_t Offset, std::size_t Bytes)
    {
        if (!State->IndexBuffer || !Data || Bytes == 0)
            return;

        D3D11_MAPPED_SUBRESOURCE Mapped{};
        if (FAILED(State->Context->Map(State->IndexBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &Mapped)))
            return;

        const std::size_t CopyBytes = (std::min)(Bytes, State->IndexCapacity - Offset);
        if (CopyBytes > 0)
            std::memcpy(static_cast<std::uint8_t*>(Mapped.pData) + Offset, static_cast<const std::uint8_t*>(Data), CopyBytes);

        State->Context->Unmap(State->IndexBuffer.Get(), 0);
    }

    void Renderer::SubmitBatches(std::span<const DrawBatch> Batches)
    {
        UINT VertexStride = sizeof(GpuVertex);
        UINT VertexOffset = 0;
        State->Context->IASetVertexBuffers(0, 1, State->VertexBuffer.GetAddressOf(), &VertexStride, &VertexOffset);
        State->Context->IASetIndexBuffer(State->IndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);

        for (const DrawBatch& Batch : Batches)
        {
            auto It = State->Textures.find(Batch.Texture);
            if (It == State->Textures.end() || !It->second.View)
                continue;

            State->Context->PSSetShaderResources(0, 1, It->second.View.GetAddressOf());

            if (Batch.HasScissor)
            {
                D3D11_RECT Scissor{Batch.Scissor.Left, Batch.Scissor.Top, Batch.Scissor.Right, Batch.Scissor.Bottom};
                State->Context->RSSetScissorRects(1, &Scissor);
            }
            else
            {
                D3D11_RECT Full{0, 0, static_cast<LONG>(GetWidth()), static_cast<LONG>(GetHeight())};
                State->Context->RSSetScissorRects(1, &Full);
            }

            State->Context->DrawIndexed(Batch.IndexCount, Batch.StartIndex, 0);
        }
    }

    bool Renderer::PresentSurface(bool VSync)
    {
        if (State->UseMsaa && State->MsaaTexture && State->BackBufferTexture)
        {
            // Unbind first so the resolve can transition the destination.
            State->Context->OMSetRenderTargets(0, nullptr, nullptr);
            State->Context->ResolveSubresource(State->BackBufferTexture.Get(), 0, State->MsaaTexture.Get(), 0,
                                               DXGI_FORMAT_R8G8B8A8_UNORM);
        }
        return SUCCEEDED(State->SwapChain->Present(VSync ? 1 : 0, 0));
    }

    ID3D11Device* Renderer::GetDevice() const noexcept { return State->Device.Get(); }
    ID3D11DeviceContext* Renderer::GetDeviceContext() const noexcept { return State->Context.Get(); }
} // namespace Immediate::DirectX11
