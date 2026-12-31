#pragma once

#include <cstdint>
#include <memory>
#include <span>

#ifdef IMMEDIATE_METAL

#include "../Renderer.h"

// Metal backend (macOS only). Renders into a CAMetalLayer-backed window using
// an MTLRenderCommandEncoder per frame.
//
// NOTE: this backend only builds on macOS and could not be compiled or run on
// the Windows development host. In particular the clip-space Y orientation and
// the CAMetalLayer/nextDrawable present flow must be verified on a Mac.
namespace Immediate::Metal
{
    class Renderer final : public Immediate::Renderer
    {
    public:
        // nullptr on failure
        static std::unique_ptr<Renderer> Create(const RendererDescription& Description);

        ~Renderer() override;
        Renderer(const Renderer&) = delete;
        Renderer& operator=(const Renderer&) = delete;

    private:
        Renderer();

        bool CreateDevice(const RendererDescription& Description) override;
        bool ResizeSurface(std::uint32_t Width, std::uint32_t Height) override;
        void StartFrame() override;
        void ClearSurface(Color ClearColor) override;
        bool LoadTexture(std::uint32_t Slot, std::uint32_t Width, std::uint32_t Height,
                         const void* Pixels) override;
        void WriteTexture(std::uint32_t Slot, std::uint32_t X, std::uint32_t Y, std::uint32_t Width,
                          std::uint32_t Height, const void* Pixels) override;
        void UnloadTexture(std::uint32_t Slot) override;
        bool ReserveGeometry(std::size_t VertexBytes, std::size_t IndexBytes) override;
        void WriteVertexData(const void* Data, std::size_t Offset, std::size_t Bytes) override;
        void WriteIndexData(const void* Data, std::size_t Offset, std::size_t Bytes) override;
        void SubmitBatches(std::span<const DrawBatch> Batches) override;
        bool PresentSurface(bool VSync) override;

        bool CreatePipeline();
        bool UploadTexture(std::uint32_t Slot, std::uint32_t Width, std::uint32_t Height, const void* Pixels,
                           std::uint32_t X, std::uint32_t Y);

        struct Implementation;
        std::unique_ptr<Implementation> State;
    };
} // namespace Immediate::Metal

#endif // IMMEDIATE_METAL