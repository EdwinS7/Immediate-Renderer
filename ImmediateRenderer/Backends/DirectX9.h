#pragma once

#include <cstdint>
#include <memory>

#ifdef IMMEDIATE_DX9

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "../Renderer.h"

namespace Immediate::DirectX9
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
} // namespace Immediate::DirectX9

#endif // IMMEDIATE_DX9