#pragma once

// The renderer's device-independent structs, the DrawList built fresh every
// frame and the shared Renderer base. The GUI builds a DrawList on each frame;
// the renderer turns it into batches and draws them. No retained state, no
// caching: every frame starts from an empty list.
//
// Backends: Direct3D 9/10/11/12, OpenGL (1.1 fixed function up to 4.x core),
// Vulkan and Metal (macOS only). GLFW is an optional platform window layer,
// not a graphics backend; see Backends/GLFW.h.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "Math.h"

namespace Immediate
{
    // One 16-byte vertex, the input format of every backend's shader.
    struct GpuVertex
    {
        float X;
        float Y;
        std::uint16_t U; // UNORM
        std::uint16_t V; // UNORM
        std::uint32_t PackedColor;
    };
    static_assert(sizeof(GpuVertex) == 16);

    enum class PrimitiveTopology : std::uint8_t
    {
        TriangleList,
        LineList
    };

    // Pixel-space rectangle from the top left. An empty rect means "no scissor".
    struct ScissorRect
    {
        std::int32_t Left = 0;
        std::int32_t Top = 0;
        std::int32_t Right = 0;
        std::int32_t Bottom = 0;

        constexpr bool IsEmpty() const noexcept { return Right - Left <= 0 || Bottom - Top <= 0; }

        constexpr bool operator==(const ScissorRect&) const noexcept = default;
        constexpr bool operator!=(const ScissorRect& Other) const noexcept { return !(*this == Other); }
    };

    // One draw call: a run of indices from one texture, in one scissor rect.
    struct DrawBatch
    {
        std::uint32_t Texture = 0; // slot; the renderer's fallback white is slot 0
        PrimitiveTopology Topology = PrimitiveTopology::TriangleList;
        std::uint32_t StartIndex = 0;
        std::uint32_t IndexCount = 0;
        bool HasScissor = false;
        ScissorRect Scissor;
    };

    // Glyphs referenced by DrawList::AddText come from a Font.
    class Font;

    class DrawList
    {
    public:
        struct Chunk
        {
            std::uint32_t Texture = 0;
            PrimitiveTopology Topology = PrimitiveTopology::TriangleList;
            std::uint32_t StartIndex = 0;
            std::uint32_t IndexCount = 0;
            bool HasScissor = false;
            ScissorRect Scissor;
        };

        DrawList() = default;
        DrawList(const DrawList&) = delete;
        DrawList& operator=(const DrawList&) = delete;

        void Clear() noexcept;

        // Clipping. PushClip intersects with the current clip; PopClip restores.
        void PushClip(const Rect& ClipRect) noexcept;
        void PopClip() noexcept;
        bool IsClipped() const noexcept { return !ClipStack.empty(); }

        // Solid fill, through the white texture.
        void AddSolidQuad(const Rect& Rect, Color Color) noexcept;
        // Textured fill: the rect samples [Min, Max] of the texture, tinted.
        void AddTexturedQuad(const Rect& Rect, std::uint32_t Texture, Vector2 Min, Vector2 Max,
                             Color Tint) noexcept;
        // Approximated rounded rectangle (fan from center).
        void AddRoundedRect(const Rect& Rect, float Radius, Color Color) noexcept;
        // A line of round caps, drawn as a thin quad.
        void AddLine(Vector2 A, Vector2 B, float Thickness, Color Color) noexcept;
        // Prebuilt geometry: screen-space positions, per-vertex packed colors and
        // indices into the appended span. White texcoords. Used by the GUI layer
        // for gradients, glows, strokes, polygons and paths.
        void AddGeometry(std::span<const Vector2> Positions, std::span<const std::uint32_t> Colors,
                         std::span<const std::uint32_t> Indices, std::uint32_t Texture,
                         PrimitiveTopology Topology = PrimitiveTopology::TriangleList) noexcept;
        // Text, emitted through the glyphs' atlas.
        void AddText(Font& Font, Vector2 Position, std::string_view Text, Color Color) noexcept;

        // Merge adjacent chunks of the same texture into batches. Called by DrawFrame.
        void Finalize();

        const std::vector<GpuVertex>& GetVertices() const noexcept { return Vertices; }
        const std::vector<std::uint32_t>& GetIndices() const noexcept { return Indices; }
        const std::vector<DrawBatch>& GetBatches() const noexcept { return Batches; }
        std::vector<DrawBatch>& GetBatches() noexcept { return Batches; }

        // The slot used for solid quads. Set by the renderer.
        void SetWhiteTexture(std::uint32_t Slot) noexcept { WhiteTexture = Slot; }
        std::uint32_t GetWhiteTexture() const noexcept { return WhiteTexture; }
        // White texcoord for the fallback texture (0.5, 0.5 for 1x1).
        void SetWhiteTexCoord(Vector2 Coord) noexcept { WhiteTexCoord = Coord; }
        Vector2 GetWhiteTexCoord() const noexcept { return WhiteTexCoord; }

    private:
        void AddQuad(Vector2 A, Vector2 B, Vector2 C, Vector2 D, Vector2 TexA, Vector2 TexB, Vector2 TexC,
                     Vector2 TexD, std::uint32_t PackedColor) noexcept;

        std::vector<GpuVertex> Vertices;
        std::vector<std::uint32_t> Indices;
        std::vector<Chunk> Chunks;
        std::vector<Rect> ClipStack;
        Rect Clip; // current clip; empty (0,0,0,0) means "unset"
        std::uint32_t WhiteTexture = 1;
        Vector2 WhiteTexCoord{0.5f, 0.5f};
        std::vector<DrawBatch> Batches;
    };

    // A texture created from an RGBA8 CPU image. Handles are safe to use after
    // the slot is reused (generation mismatch -> treated as white).
    struct TextureHandle
    {
        std::uint32_t Value = 0;

        constexpr bool IsValid() const noexcept { return Value != 0; }
        constexpr bool operator==(const TextureHandle&) const noexcept = default;
    };

    class TextureDevice
    {
    public:
        // Returned by GetTextureSlot when the handle is invalid or stale.
        static constexpr std::uint32_t NoTextureSlot = ~0u;

        virtual ~TextureDevice() = default;
        virtual TextureHandle CreateTexture(std::uint32_t Width, std::uint32_t Height, const void* Pixels) = 0;
        virtual void UpdateTexture(TextureHandle Texture, std::uint32_t X, std::uint32_t Y, std::uint32_t Width,
                                   std::uint32_t Height, const void* Pixels) = 0;
        virtual void DestroyTexture(TextureHandle Texture) = 0;
        // Slot index a backend uses for a live handle (NoSlot-equivalent on miss).
        virtual std::uint32_t GetTextureSlot(TextureHandle Texture) const = 0;
    };

    // What every backend needs to start drawing into its window.
    struct RendererDescription
    {
        // Platform window handle as an opaque void* (HWND on Windows,
        // NSWindow* on macOS). With the GLFW window layer, pass the native
        // handle from glfwGetWin32Window()/glfwGetCocoaWindow(), not the
        // GLFWwindow* wrapper. The backends interpret it.
        void* Window = nullptr;
        // MSAA request. Advisory: backends that do not support multisampling
        // (or cannot with their swap chain) render at 1x instead.
        std::uint32_t SampleCount = 4;
        bool VSync = false;
    };

    // The shared renderer. Backends derive themselves from it: the base holds
    // the texture registry and the frame lifecycle; the backend holds the
    // device, the window, the swap chain and the GPU buffers.
    class Renderer : public TextureDevice
    {
    public:
        virtual ~Renderer();

        // Builds the device, the swap chain and the fallback white texture.
        // Returns false on failure.
        bool Initialize(const RendererDescription& Description);

        void QueueResize(std::uint32_t Width, std::uint32_t Height) noexcept;

        // One full frame: finalize the list, upload the geometry, clear, draw
        // the batches and present. The list is cleared before returning and
        // may be reused immediately.
        bool DrawFrame(DrawList& List, Color ClearColor, bool VSync);

        // TextureDevice overrides
        TextureHandle CreateTexture(std::uint32_t Width, std::uint32_t Height, const void* Pixels) override;
        void UpdateTexture(TextureHandle Texture, std::uint32_t X, std::uint32_t Y, std::uint32_t Width,
                           std::uint32_t Height, const void* Pixels) override;
        void DestroyTexture(TextureHandle Texture) override;

        // Sets the white texture slot and texcoord the GUI needs before building.
        void PrepareDrawList(DrawList& List) const noexcept;

        // Slot index of a live texture handle (NoSlot if invalid or stale).
        // The GUI passes slots to DrawList::AddTexturedQuad, the same way the
        // Font exposes its atlas pages.
        std::uint32_t GetTextureSlot(TextureHandle Texture) const noexcept override { return FindSlot(Texture); }

        std::uint32_t GetWidth() const noexcept { return SurfaceWidth; }
        std::uint32_t GetHeight() const noexcept { return SurfaceHeight; }
        std::uint64_t GetRenderedFrameCount() const noexcept { return RenderedFrames; }

    protected:
        static constexpr std::uint32_t NoSlot = ~0u;

        explicit Renderer();

        // Called once the device is ready, after the swap chain exists.
        // Backends set the win32/macos window here.
        virtual bool CreateDevice(const RendererDescription& Description) = 0;

        virtual bool ResizeSurface(std::uint32_t Width, std::uint32_t Height) = 0;
        virtual void StartFrame() = 0;
        virtual void ClearSurface(Color ClearColor) = 0;

        virtual bool LoadTexture(std::uint32_t Slot, std::uint32_t Width, std::uint32_t Height,
                                 const void* Pixels) = 0;
        virtual void WriteTexture(std::uint32_t Slot, std::uint32_t X, std::uint32_t Y, std::uint32_t Width,
                                  std::uint32_t Height, const void* Pixels) = 0;
        virtual void UnloadTexture(std::uint32_t Slot) = 0;

        virtual bool ReserveGeometry(std::size_t VertexBytes, std::size_t IndexBytes) = 0;
        virtual void WriteVertexData(const void* Data, std::size_t Offset, std::size_t Bytes) = 0;
        virtual void WriteIndexData(const void* Data, std::size_t Offset, std::size_t Bytes) = 0;

        virtual void SubmitBatches(std::span<const DrawBatch> Batches) = 0;
        virtual bool PresentSurface(bool VSync) = 0;

        // Texture slot registry shared by the backends.
        std::uint32_t AllocateSlot(std::uint32_t Width, std::uint32_t Height) noexcept;
        std::uint32_t FindSlot(TextureHandle Texture) const noexcept; // NoSlot if stale
        TextureHandle GetHandle(std::uint32_t Slot) const noexcept;
        void FreeSlot(std::uint32_t Slot);

        void SetSurfaceSize(std::uint32_t Width, std::uint32_t Height) noexcept;
        std::uint32_t GetWhiteTextureSlot() const noexcept { return WhiteTexture; }

    private:
        struct TextureSlot;
        class TextureRegistry;

        std::unique_ptr<TextureRegistry> Content;
        std::uint32_t SurfaceWidth = 0;
        std::uint32_t SurfaceHeight = 0;
        std::uint32_t PendingWidth = 0;
        std::uint32_t PendingHeight = 0;
        bool ResizePending = false;
        std::uint32_t WhiteTexture = NoSlot;
        std::uint64_t RenderedFrames = 0;
    };
} // namespace Immediate
