#pragma once

// The OpenGL backend: WGL on Windows. Supports OpenGL 1.1 fixed function up
// to 4.x core/compatibility. The context is created with the driver's default
// profile; GLSL 120 is used when available (OpenGL 2.x through 4.x
// compatibility), falling back to GLSL 330 core. All post-1.1 entry points
// are loaded at runtime with wglGetProcAddress, so no GL loader library is
// needed.

#include <cstdint>
#include <memory>
#include <span>

#ifdef IMMEDIATE_OPENGL

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "../Renderer.h"

namespace Immediate::OpenGL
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

        struct Implementation;
        std::unique_ptr<Implementation> State;
    };
} // namespace Immediate::OpenGL

#endif // IMMEDIATE_OPENGL