#include "Renderer.h"

#include <algorithm>
#include <vector>

namespace Immediate
{
    namespace
    {
        // Slot index: 16 bits. Generation: 16 bits.
        constexpr std::uint32_t SlotBits = 16;
        constexpr std::uint32_t GenerationBits = 16;
        constexpr std::uint32_t SlotMask = (1u << SlotBits) - 1u;

        constexpr std::uint8_t WhitePixel[4]{255, 255, 255, 255};
    } // namespace

    struct Renderer::TextureSlot
    {
        std::uint32_t Width = 0;
        std::uint32_t Height = 0;
        std::uint32_t Generation = 0;
        bool Used = false;
    };

    class Renderer::TextureRegistry
    {
    public:
        std::vector<TextureSlot> Slots;
        std::vector<std::uint32_t> FreeSlots;
    };

    Renderer::Renderer()
    {
        Content = std::make_unique<TextureRegistry>();
    }

    Renderer::~Renderer() = default;

    bool Renderer::Initialize(const RendererDescription& Description)
    {
        if (!CreateDevice(Description))
            return false;

        WhiteTexture = AllocateSlot(1, 1);
        if (WhiteTexture == NoSlot)
            return false;
        if (!LoadTexture(WhiteTexture, 1, 1, WhitePixel))
        {
            FreeSlot(WhiteTexture);
            WhiteTexture = NoSlot;
            return false;
        }
        return true;
    }

    void Renderer::QueueResize(std::uint32_t Width, std::uint32_t Height) noexcept
    {
        PendingWidth = Width;
        PendingHeight = Height;
        ResizePending = true;
    }

    TextureHandle Renderer::CreateTexture(std::uint32_t Width, std::uint32_t Height, const void* Pixels)
    {
        if (Width == 0 || Height == 0)
            return {};

        const std::uint32_t Slot = AllocateSlot(Width, Height);
        if (Slot == NoSlot)
            return {};
        if (!LoadTexture(Slot, Width, Height, Pixels))
        {
            FreeSlot(Slot);
            return {};
        }
        return GetHandle(Slot);
    }

    void Renderer::UpdateTexture(TextureHandle Texture, std::uint32_t X, std::uint32_t Y, std::uint32_t Width,
                                 std::uint32_t Height, const void* Pixels)
    {
        const std::uint32_t Slot = FindSlot(Texture);
        if (Slot == NoSlot)
            return;

        WriteTexture(Slot, X, Y, Width, Height, Pixels);
    }

    void Renderer::DestroyTexture(TextureHandle Texture)
    {
        const std::uint32_t Slot = FindSlot(Texture);
        if (Slot == NoSlot)
            return;

        UnloadTexture(Slot);
        FreeSlot(Slot);
    }

    std::uint32_t Renderer::AllocateSlot(std::uint32_t Width, std::uint32_t Height) noexcept
    {
        if (Content->FreeSlots.empty())
        {
            if (Content->Slots.size() >= (SlotMask + 1u))
                return NoSlot;
            Content->Slots.emplace_back();
        }
        else
        {
            const std::uint32_t Slot = Content->FreeSlots.back();
            Content->FreeSlots.pop_back();
            auto& SlotState = Content->Slots[Slot];
            SlotState.Used = true;
            SlotState.Width = Width;
            SlotState.Height = Height;
            return Slot;
        }

        auto& SlotState = Content->Slots[Content->Slots.size() - 1];
        SlotState.Used = true;
        SlotState.Width = Width;
        SlotState.Height = Height;
        return static_cast<std::uint32_t>(Content->Slots.size() - 1);
    }

    std::uint32_t Renderer::FindSlot(TextureHandle Texture) const noexcept
    {
        if (!Texture.IsValid())
            return NoSlot;

        const std::uint32_t Slot = (Texture.Value & SlotMask) - 1u;
        const std::uint32_t Generation = Texture.Value >> SlotBits;
        if (Slot >= Content->Slots.size())
            return NoSlot;

        const auto& SlotState = Content->Slots[Slot];
        if (!SlotState.Used || SlotState.Generation != Generation)
            return NoSlot;
        return Slot;
    }

    TextureHandle Renderer::GetHandle(std::uint32_t Slot) const noexcept
    {
        if (Slot >= Content->Slots.size() || !Content->Slots[Slot].Used)
            return {};

        return {(Slot + 1u) | (Content->Slots[Slot].Generation << SlotBits)};
    }

    void Renderer::FreeSlot(std::uint32_t Slot)
    {
        if (Slot >= Content->Slots.size())
            return;

        auto& SlotState = Content->Slots[Slot];
        SlotState.Used = false;
        SlotState.Width = 0;
        SlotState.Height = 0;
        SlotState.Generation = (SlotState.Generation + 1u) & ((1u << GenerationBits) - 1u);
        Content->FreeSlots.push_back(Slot);
    }

    void Renderer::SetSurfaceSize(std::uint32_t Width, std::uint32_t Height) noexcept
    {
        SurfaceWidth = Width;
        SurfaceHeight = Height;
    }

    void Renderer::PrepareDrawList(DrawList& List) const noexcept
    {
        List.SetWhiteTexture(WhiteTexture);
        List.SetWhiteTexCoord({0.5f, 0.5f});
    }

    bool Renderer::DrawFrame(DrawList& List, Color ClearColor, bool VSync)
    {
        if (ResizePending)
        {
            if (PendingWidth == SurfaceWidth && PendingHeight == SurfaceHeight)
            {
                // Nothing to do, but stop re-checking every frame.
                ResizePending = false;
            }
            else if (ResizeSurface(PendingWidth, PendingHeight))
            {
                SetSurfaceSize(PendingWidth, PendingHeight);
                ResizePending = false;
            }
            else
            {
                return false; // keep the request pending; retried next frame
            }
        }

        List.Finalize();

        const auto& Vertices = List.GetVertices();
        const auto& Indices = List.GetIndices();
        const auto& Batches = List.GetBatches();

        const std::size_t VertexBytes = Vertices.size() * sizeof(GpuVertex);
        const std::size_t IndexBytes = Indices.size() * sizeof(std::uint32_t);

        StartFrame();

        if (!Batches.empty())
        {
            if (!ReserveGeometry(VertexBytes, IndexBytes))
            {
                List.Clear();
                return false;
            }
            WriteVertexData(Vertices.data(), 0, VertexBytes);
            WriteIndexData(Indices.data(), 0, IndexBytes);
        }

        ClearSurface(ClearColor);

        if (!Batches.empty())
            SubmitBatches(Batches);

        const bool Presented = PresentSurface(VSync);
        RenderedFrames++;
        List.Clear();
        return Presented;
    }
} // namespace Immediate
