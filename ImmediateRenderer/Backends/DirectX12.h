#pragma once

#include <cstdint>
#include <memory>
#include <span>

#ifdef IMMEDIATE_DX12

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include "../Renderer.h"

namespace Immediate::DirectX12
{
    // Direct3D 12 backend. Renders straight into the flip-model swap chain at
    // 1x (the sample-count request is advisory and not honoured here). A single
    // direct command queue records one command list per frame; the GPU is
    // brought idle before each present so the persistently mapped vertex /
    // index / staging buffers can be rewritten safely.
    class Renderer final : public Immediate::Renderer
    {
    public:
        // nullptr on failure
        static std::unique_ptr<Renderer> Create(const RendererDescription& Description);

        ~Renderer() override;
        Renderer(const Renderer&) = delete;
        Renderer& operator=(const Renderer&) = delete;

        ID3D12Device* GetDevice() const noexcept;
        ID3D12CommandQueue* GetCommandQueue() const noexcept;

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

        // Blocks until the command queue has completed everything submitted so
        // far. Used before re-recording and before presenting.
        void WaitForGpu();

        // Creates a persistently mapped upload-heap buffer of the given size.
        static bool CreateUploadBuffer(Microsoft::WRL::ComPtr<ID3D12Device> Device, std::size_t Size,
                                       Microsoft::WRL::ComPtr<ID3D12Resource>& OutBuffer, void*& OutMapped);

        // Copies CPU pixels into the destination texture through a staging
        // buffer and a throwaway upload command list, then waits for the copy.
        // InOutState is transitioned to a pixel-shader-resource state.
        bool UploadTextureRegion(Microsoft::WRL::ComPtr<ID3D12Resource>& Resource, D3D12_RESOURCE_STATES& InOutState,
                                 std::uint32_t DestinationX, std::uint32_t DestinationY, std::uint32_t Width,
                                 std::uint32_t Height, const void* Pixels);

        bool CreatePipelineStates();

        struct Implementation;
        std::unique_ptr<Implementation> State;
    };
} // namespace Immediate::DirectX12

#endif // IMMEDIATE_DX12