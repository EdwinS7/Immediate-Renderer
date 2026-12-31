#include "Metal.h"

#ifdef IMMEDIATE_METAL

#include <cstdio>
#include <memory>

#include "../Renderer.h"

// ---------------------------------------------------------------------------
// Metal backend — placeholder.
//
// A complete Metal implementation must be developed and verified on macOS:
//   * the CAMetalLayer / nextDrawable present flow,
//   * Metal Shading Language compilation,
//   * the clip-space Y orientation (Metal framebuffers are top-left origin),
//   * Metal's scissor semantics for the DrawList clip rects,
//   * Objective-C object lifetimes across the split StartFrame / ClearSurface /
//     SubmitBatches / PresentSurface calls (the per-frame command buffer and
//     render encoder must stay alive between those calls).
//
// None of that can be compiled or tested on the Windows development host, so
// rather than ship unverified GPU code this backend reports that it is not
// implemented. The interface in Metal.h is kept as the intended shape.
// ---------------------------------------------------------------------------

namespace Immediate::Metal
{
    struct Renderer::Implementation
    {
    };

    Renderer::Renderer() : State(std::make_unique<Implementation>()) {}

    Renderer::~Renderer() = default;

    std::unique_ptr<Renderer> Renderer::Create(const RendererDescription& Description)
    {
        (void)Description;
        fprintf(stderr, "[metal] Metal backend is a placeholder; it must be implemented and verified on macOS.\n");
        return nullptr;
    }

    bool Renderer::CreateDevice(const RendererDescription&) { return false; }
    bool Renderer::ResizeSurface(std::uint32_t, std::uint32_t) { return false; }
    void Renderer::StartFrame() {}
    void Renderer::ClearSurface(Color) {}
    bool Renderer::LoadTexture(std::uint32_t, std::uint32_t, std::uint32_t, const void*) { return false; }
    void Renderer::WriteTexture(std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t,
                                const void*) {}
    void Renderer::UnloadTexture(std::uint32_t) {}
    bool Renderer::ReserveGeometry(std::size_t, std::size_t) { return false; }
    void Renderer::WriteVertexData(const void*, std::size_t, std::size_t) {}
    void Renderer::WriteIndexData(const void*, std::size_t, std::size_t) {}
    void Renderer::SubmitBatches(std::span<const DrawBatch>) {}
    bool Renderer::PresentSurface(bool) { return false; }
    bool Renderer::CreatePipeline() { return false; }
    bool Renderer::UploadTexture(std::uint32_t, std::uint32_t, std::uint32_t, const void*, std::uint32_t,
                                 std::uint32_t) { return false; }
} // namespace Immediate::Metal

#endif // IMMEDIATE_METAL