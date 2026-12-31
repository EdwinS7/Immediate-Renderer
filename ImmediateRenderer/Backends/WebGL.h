#pragma once

#include <cstdint>
#include <memory>
#include <span>

#ifdef IMMEDIATE_WEBGL

#include "../Renderer.h"

// WebGL 2 backend for Emscripten. Renders into the default canvas using
// OpenGL ES 3.0. The vertex layout, clip-space transform, scissor Y flip and
// blend state mirror the OpenGL (WGL) backend exactly, because WebGL and
// OpenGL ES share the same coordinate conventions.
//
// NOTE: this backend only builds under Emscripten and could not be compiled
// or run on the Windows development host; verify it with an Emscripten toolchain.
namespace Immediate::WebGL
{
    // When true, the drawing buffer is preserved after present so it can be read
    // back (glReadPixels) or captured at any time. Set before Create; defaults
    // to false (the faster, clearing behaviour).
    extern bool PreserveDrawingBuffer;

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

        bool CreateProgram();
        bool UploadTexture(std::uint32_t Slot, std::uint32_t Width, std::uint32_t Height, const void* Pixels,
                           std::uint32_t X, std::uint32_t Y);

        struct Implementation;
        std::unique_ptr<Implementation> State;
    };
} // namespace Immediate::WebGL

#endif // IMMEDIATE_WEBGL