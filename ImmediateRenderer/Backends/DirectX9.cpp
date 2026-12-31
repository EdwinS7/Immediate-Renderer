#include "DirectX9.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>

#include <d3d9.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "d3dcompiler.lib")

namespace Immediate::DirectX9
{
    namespace
    {
        // DX9 has no UNORM16 vertex type (and drivers inconsistently support
        // the normalized USHORT2N variant), so TEXCOORD0 is a raw signed
        // short, folded back to unsigned in the vertex shader. COLOR0 is
        // UBYTE4N (hardware-normalized). The 16-byte GpuVertex layout is
        // reused verbatim (stride 16).
        constexpr std::string_view VertexShaderSource = R"(
            cbuffer Projection : register(b0) {
                // A single float4 occupies exactly one constant register, so
                // the layout is immune to HLSL cbuffer packing rules (which
                // may otherwise split float2 members across c0 and c1).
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
                // TEXCOORD0 is a raw signed short: unsigned 16-bit values
                // above 32767 arrive negative. Fold them back, then
                // normalize. COLOR0 is UBYTE4N (hardware-normalized).
                float U = Input.TexCoord.x < 0.0 ? Input.TexCoord.x + 65536.0 : Input.TexCoord.x;
                float V = Input.TexCoord.y < 0.0 ? Input.TexCoord.y + 65536.0 : Input.TexCoord.y;
                Output.TexCoord = float2(U, V) / 65535.0;
                return Output;
            }
        )";

        constexpr std::string_view PixelShaderSource = R"(
            // D3D9 uses a unified texture/sampler register space (sN), so the
            // texture must be declared at register(s0) to match SetTexture(0,..).
            // (register(t0) is a DX10+ convention and maps to the wrong slot here.)
            Texture2D Atlas : register(s0);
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
            Microsoft::WRL::ComPtr<IDirect3DTexture9> Texture;
        };

        // The public texture API supplies canonical RGBA8 pixels, but
        // D3DFMT_A8R8G8B8 stores them in memory as B, G, R, A. Swap R and B
        // while copying each row so colors are not mirrored between R and B.
        // (On little-endian, reading the source RGBA bytes as a u32 yields
        // Pixel = A<<24 | B<<16 | G<<8 | R, hence the shifts below.)
        void CopyRgbaRowToBgra(std::uint8_t* Destination, const std::uint8_t* Source, std::size_t PixelCount)
        {
            for (std::size_t Index = 0; Index < PixelCount; ++Index)
            {
                std::uint32_t Pixel = 0;
                std::memcpy(&Pixel, Source + Index * 4, sizeof(Pixel));
                Destination[Index * 4 + 0] = static_cast<std::uint8_t>(Pixel >> 16); // B
                Destination[Index * 4 + 1] = static_cast<std::uint8_t>(Pixel >> 8);  // G
                Destination[Index * 4 + 2] = static_cast<std::uint8_t>(Pixel);       // R
                Destination[Index * 4 + 3] = static_cast<std::uint8_t>(Pixel >> 24); // A
            }
        }
    } // namespace

    struct Renderer::Implementation
    {
        Microsoft::WRL::ComPtr<IDirect3D9> Direct3D;
        Microsoft::WRL::ComPtr<IDirect3DDevice9> Device;
        Microsoft::WRL::ComPtr<IDirect3DSwapChain9> SwapChain;
        Microsoft::WRL::ComPtr<IDirect3DSurface9> RenderTarget;
        Microsoft::WRL::ComPtr<IDirect3DVertexShader9> VertexShader;
        Microsoft::WRL::ComPtr<IDirect3DPixelShader9> PixelShader;
        Microsoft::WRL::ComPtr<IDirect3DVertexDeclaration9> VertexDeclaration;
        Microsoft::WRL::ComPtr<IDirect3DVertexBuffer9> VertexBuffer;
        Microsoft::WRL::ComPtr<IDirect3DIndexBuffer9> IndexBuffer;
        D3DPRESENT_PARAMETERS PresentParameters{};
        std::size_t VertexCapacity = 0; // bytes
        std::size_t IndexCapacity = 0;
        std::uint32_t SampleCount = 1;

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

        IDirect3D9* RawDirect3D = Direct3DCreate9(D3D_SDK_VERSION);
        if (!RawDirect3D)
            return false;
        State->Direct3D = RawDirect3D;
        IDirect3D9* Direct3D = RawDirect3D;

        D3DPRESENT_PARAMETERS Present{};
        Present.Windowed = TRUE;
        Present.SwapEffect = D3DSWAPEFFECT_DISCARD;
        Present.hDeviceWindow = Window;
        Present.BackBufferFormat = D3DFMT_A8R8G8B8;
        Present.EnableAutoDepthStencil = FALSE;
        // DX9 has no per-present VSync control; the interval is fixed at
        // device creation from the description.
        Present.PresentationInterval = Description.VSync ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;

        RECT Client = {0, 0, 1, 1};
        GetClientRect(Window, &Client);
        UINT Width = static_cast<UINT>(Client.right - Client.left);
        UINT Height = static_cast<UINT>(Client.bottom - Client.top);
        if (Width == 0 || Height == 0)
            return false;
        Present.BackBufferWidth = Width;
        Present.BackBufferHeight = Height;

        // Multisampling is best effort; fall back to 1x.
        D3DMULTISAMPLE_TYPE MultiSample = D3DMULTISAMPLE_NONE;
        if (Description.SampleCount >= 4)
            MultiSample = D3DMULTISAMPLE_4_SAMPLES;
        else if (Description.SampleCount >= 2)
            MultiSample = D3DMULTISAMPLE_2_SAMPLES;
        Present.MultiSampleType = MultiSample;

        Microsoft::WRL::ComPtr<IDirect3DDevice9> Device;
        HRESULT Result = Direct3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, Window,
                                                D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED,
                                                &Present, Device.GetAddressOf());
        State->PresentParameters = Present;
        if (FAILED(Result))
        {
            // Retry without multisampling and in software as a last resort.
            Present.MultiSampleType = D3DMULTISAMPLE_NONE;
            Result = Direct3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, Window,
                                            D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &Present,
                                            Device.GetAddressOf());
            if (FAILED(Result))
            {
                Result = Direct3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_REF, Window,
                                                D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED,
                                                &Present, Device.GetAddressOf());
                if (FAILED(Result))
                    return false;
            }
        }
        State->Device = Device;

        // Track whether multisampling is actually in use.
        State->SampleCount = Present.MultiSampleType != D3DMULTISAMPLE_NONE ? Description.SampleCount : 1;

        // Vertex declaration matching the 16-byte GpuVertex.
        // DX9 has no UNORM16 vertex type, but USHORT2N normalizes the 16-bit
        // UVs to [0,1] in hardware and UBYTE4N normalizes the packed color.
        // The 16-byte GpuVertex layout is reused verbatim (stride 16).
        const D3DVERTEXELEMENT9 Elements[] = {
            {0, 0, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
            {0, 8, D3DDECLTYPE_SHORT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
            {0, 12, D3DDECLTYPE_UBYTE4N, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0},
            D3DDECL_END()};
        if (FAILED(Device->CreateVertexDeclaration(Elements, State->VertexDeclaration.GetAddressOf())))
            return false;

        auto VertexCode = CompileShader(VertexShaderSource.data(), "VertexMain", "vs_3_0");
        if (!VertexCode)
            return false;
        // D3D9 shader creation takes the self-terminating instruction stream;
        // the D3DCompile blob is exactly that for vs_3_0/ps_3_0.
        if (FAILED(Device->CreateVertexShader(reinterpret_cast<const DWORD*>(VertexCode->GetBufferPointer()),
                                              State->VertexShader.GetAddressOf())))
            return false;

        auto PixelCode = CompileShader(PixelShaderSource.data(), "PixelMain", "ps_3_0");
        if (!PixelCode)
            return false;
        if (FAILED(Device->CreatePixelShader(reinterpret_cast<const DWORD*>(PixelCode->GetBufferPointer()),
                                             State->PixelShader.GetAddressOf())))
            return false;

        // Fixed render state: alpha blending, no culling, scissor enabled.
        Device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        Device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        Device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        Device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
        Device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        Device->SetRenderState(D3DRS_ZENABLE, FALSE);
        Device->SetRenderState(D3DRS_LIGHTING, FALSE);
        Device->SetRenderState(D3DRS_SCISSORTESTENABLE, TRUE);
        Device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);

        SetSurfaceSize(Width, Height);
        return true;
    }

    bool Renderer::ResizeSurface(std::uint32_t Width, std::uint32_t Height)
    {
        if (Width == 0 || Height == 0)
            return false;

        D3DPRESENT_PARAMETERS Present = State->PresentParameters;
        Present.BackBufferWidth = Width;
        Present.BackBufferHeight = Height;

        State->RenderTarget.Reset();
        State->SwapChain.Reset();
        if (FAILED(State->Device->Reset(&Present)))
            return false;

        State->PresentParameters = Present;
        SetSurfaceSize(Width, Height);
        return true;
    }

    void Renderer::StartFrame()
    {
        // Acquire the back buffer as a render target each frame.
        State->RenderTarget.Reset();
        if (FAILED(State->Device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, State->RenderTarget.GetAddressOf())))
            return;

        if (FAILED(State->Device->SetRenderTarget(0, State->RenderTarget.Get())))
            return;

        const float Width = static_cast<float>(GetWidth() > 0 ? GetWidth() : 1);
        const float Height = static_cast<float>(GetHeight() > 0 ? GetHeight() : 1);

        State->Device->SetVertexShader(State->VertexShader.Get());
        State->Device->SetPixelShader(State->PixelShader.Get());

        // Pixel space -> clip space, +Y down in pixels maps to +Y up in NDC,
        // so the Y scale is negative (same convention as the DX11 backend).
        // NOTE: constants apply to the currently bound shader, so the vertex
        // shader must be bound first.
        const float ProjectionData[4]{2.f / Width, -2.f / Height, -1.f, 1.f};
        State->Device->SetVertexShaderConstantF(0, ProjectionData, 1);
        State->Device->SetTexture(0, nullptr);

        D3DVIEWPORT9 Viewport{};
        Viewport.X = 0;
        Viewport.Y = 0;
        Viewport.Width = static_cast<UINT>(Width);
        Viewport.Height = static_cast<UINT>(Height);
        Viewport.MinZ = 0.f;
        Viewport.MaxZ = 1.f;
        State->Device->SetViewport(&Viewport);

        State->Device->BeginScene();
    }

    void Renderer::ClearSurface(Color ClearColor)
    {
        const D3DCOLOR Clear = ClearColor.ToPacked();
        State->Device->Clear(0, nullptr, D3DCLEAR_TARGET, Clear, 0.f, 0);
    }

    bool Renderer::LoadTexture(std::uint32_t Slot, std::uint32_t Width, std::uint32_t Height, const void* Pixels)
    {
        State->Textures.erase(Slot);
        if (Width == 0 || Height == 0)
            return false;

        Microsoft::WRL::ComPtr<IDirect3DTexture9> Texture;
        // Dynamic so the texture can be CPU-uploaded via LockRect (a non-dynamic
        // D3DPOOL_DEFAULT texture cannot be locked for writing).
        if (FAILED(State->Device->CreateTexture(Width, Height, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8,
                                                D3DPOOL_DEFAULT, Texture.GetAddressOf(), nullptr)))
            return false;

        if (Pixels)
        {
            D3DLOCKED_RECT Locked{};
            if (SUCCEEDED(Texture->LockRect(0, &Locked, nullptr, 0)))
            {
                for (std::uint32_t Row = 0; Row < Height; ++Row)
                {
                    CopyRgbaRowToBgra(static_cast<std::uint8_t*>(Locked.pBits) + Row * Locked.Pitch,
                                      static_cast<const std::uint8_t*>(Pixels) + static_cast<std::size_t>(Row) * Width * 4,
                                      Width);
                }
                Texture->UnlockRect(0);
            }
        }

        State->Textures.emplace(Slot, TextureEntry{Texture});
        return true;
    }

    void Renderer::WriteTexture(std::uint32_t Slot, std::uint32_t X, std::uint32_t Y, std::uint32_t Width,
                                std::uint32_t Height, const void* Pixels)
    {
        auto Iter = State->Textures.find(Slot);
        if (Iter == State->Textures.end() || !Iter->second.Texture || !Pixels || Width == 0 || Height == 0)
            return;

        D3DSURFACE_DESC Desc{};
        Iter->second.Texture->GetLevelDesc(0, &Desc);
        if (X + Width > Desc.Width || Y + Height > Desc.Height)
            return;

        D3DLOCKED_RECT Locked{};
        RECT Region{static_cast<LONG>(X), static_cast<LONG>(Y), static_cast<LONG>(X + Width),
                    static_cast<LONG>(Y + Height)};
        if (SUCCEEDED(Iter->second.Texture->LockRect(0, &Locked, &Region, 0)))
        {
            for (std::uint32_t Row = 0; Row < Height; ++Row)
            {
                CopyRgbaRowToBgra(static_cast<std::uint8_t*>(Locked.pBits) + Row * Locked.Pitch,
                                  static_cast<const std::uint8_t*>(Pixels) + static_cast<std::size_t>(Row) * Width * 4,
                                  Width);
            }
            Iter->second.Texture->UnlockRect(0);
        }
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
            Microsoft::WRL::ComPtr<IDirect3DVertexBuffer9> Buffer;
            if (FAILED(State->Device->CreateVertexBuffer(static_cast<UINT>(NewCapacity), D3DUSAGE_DYNAMIC, 0,
                                                         D3DPOOL_DEFAULT, Buffer.GetAddressOf(), nullptr)))
                return false;
            State->VertexBuffer = Buffer;
            State->VertexCapacity = NewCapacity;
        }

        if (IndexBytes > State->IndexCapacity)
        {
            const std::size_t NewCapacity = (std::max)(IndexBytes * 2, std::size_t(256 * 1024));
            Microsoft::WRL::ComPtr<IDirect3DIndexBuffer9> Buffer;
            if (FAILED(State->Device->CreateIndexBuffer(static_cast<UINT>(NewCapacity), D3DUSAGE_DYNAMIC,
                                                        D3DFMT_INDEX32, D3DPOOL_DEFAULT, Buffer.GetAddressOf(),
                                                        nullptr)))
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

        void* Destination = nullptr;
        if (FAILED(State->VertexBuffer->Lock(0, 0, &Destination, D3DLOCK_DISCARD)))
            return;

        const std::size_t CopyBytes = (std::min)(Bytes, State->VertexCapacity - Offset);
        if (CopyBytes > 0)
            std::memcpy(static_cast<std::uint8_t*>(Destination) + Offset, static_cast<const std::uint8_t*>(Data),
                        CopyBytes);

        State->VertexBuffer->Unlock();
    }

    void Renderer::WriteIndexData(const void* Data, std::size_t Offset, std::size_t Bytes)
    {
        if (!State->IndexBuffer || !Data || Bytes == 0)
            return;

        void* Destination = nullptr;
        if (FAILED(State->IndexBuffer->Lock(0, 0, &Destination, D3DLOCK_DISCARD)))
            return;

        const std::size_t CopyBytes = (std::min)(Bytes, State->IndexCapacity - Offset);
        if (CopyBytes > 0)
            std::memcpy(static_cast<std::uint8_t*>(Destination) + Offset, static_cast<const std::uint8_t*>(Data),
                        CopyBytes);

        State->IndexBuffer->Unlock();
    }

    void Renderer::SubmitBatches(std::span<const DrawBatch> Batches)
    {
        State->Device->SetStreamSource(0, State->VertexBuffer.Get(), 0, static_cast<UINT>(sizeof(GpuVertex)));
        State->Device->SetIndices(State->IndexBuffer.Get());
        State->Device->SetVertexDeclaration(State->VertexDeclaration.Get());
        const UINT FullWidth = static_cast<UINT>(GetWidth());
        const UINT FullHeight = static_cast<UINT>(GetHeight());

        for (const DrawBatch& Batch : Batches)
        {
            auto It = State->Textures.find(Batch.Texture);
            if (It == State->Textures.end() || !It->second.Texture)
                continue;

            State->Device->SetTexture(0, It->second.Texture.Get());

            if (Batch.HasScissor)
            {
                RECT Scissor{static_cast<LONG>(Batch.Scissor.Left), static_cast<LONG>(Batch.Scissor.Top),
                             static_cast<LONG>(Batch.Scissor.Right), static_cast<LONG>(Batch.Scissor.Bottom)};
                State->Device->SetScissorRect(&Scissor);
            }
            else
            {
                RECT Full{0, 0, static_cast<LONG>(FullWidth), static_cast<LONG>(FullHeight)};
                State->Device->SetScissorRect(&Full);
            }

            const D3DPRIMITIVETYPE Topology =
                Batch.Topology == PrimitiveTopology::LineList ? D3DPT_LINELIST : D3DPT_TRIANGLELIST;
            // DrawIndexedPrimitive(Type, BaseVertexIndex, MinVertexIndex, NumVertices, StartIndex, PrimCount):
            // the last argument is a PRIMITIVE count, not an index count.
            const UINT IndicesPerPrimitive = Topology == D3DPT_LINELIST ? 2u : 3u;
            const UINT PrimitiveCount = Batch.IndexCount / IndicesPerPrimitive;
            // NumVertices is only a bounds hint; the buffer is at capacity.
            const UINT VertexCount = static_cast<UINT>(State->VertexCapacity / sizeof(GpuVertex));
            State->Device->DrawIndexedPrimitive(Topology, 0, 0, VertexCount, Batch.StartIndex, PrimitiveCount);
        }
    }

    bool Renderer::PresentSurface(bool VSync)
    {
        State->Device->EndScene();
        // VSync is a device-creation present parameter in D3D9 (see
        // CreateDevice), so there is nothing per-present to toggle here.
        (void)VSync;
        return SUCCEEDED(State->Device->Present(nullptr, nullptr, nullptr, nullptr));
    }
} // namespace Immediate::DirectX9