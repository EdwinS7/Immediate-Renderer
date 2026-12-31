#pragma once

#include <memory>

#include "../Renderer.h"

namespace Immediate
{
    enum class GraphicsApi
    {
        DirectX9,
        DirectX10,
        DirectX11,
        DirectX12,
        OpenGL,
        Vulkan,
        Metal,
        WebGL
    };

#if defined(IMMEDIATE_DX11)
    inline constexpr GraphicsApi DefaultApi = GraphicsApi::DirectX11;
#elif defined(IMMEDIATE_DX12)
    inline constexpr GraphicsApi DefaultApi = GraphicsApi::DirectX12;
#elif defined(IMMEDIATE_DX10)
    inline constexpr GraphicsApi DefaultApi = GraphicsApi::DirectX10;
#elif defined(IMMEDIATE_VULKAN)
    inline constexpr GraphicsApi DefaultApi = GraphicsApi::Vulkan;
#elif defined(IMMEDIATE_OPENGL)
    inline constexpr GraphicsApi DefaultApi = GraphicsApi::OpenGL;
#elif defined(IMMEDIATE_DX9)
    inline constexpr GraphicsApi DefaultApi = GraphicsApi::DirectX9;
#elif defined(IMMEDIATE_METAL)
    inline constexpr GraphicsApi DefaultApi = GraphicsApi::Metal;
#elif defined(IMMEDIATE_WEBGL)
    inline constexpr GraphicsApi DefaultApi = GraphicsApi::WebGL;
#else
    inline constexpr GraphicsApi DefaultApi = GraphicsApi::DirectX11;
#endif

    // A renderer drawing into your window. nullptr on failure or if the backend
    // was not built in.
    std::unique_ptr<Renderer> CreateRenderer(GraphicsApi Api, const RendererDescription& Description);
} // namespace Immediate

namespace Immediate::DirectX11
{
    class Renderer;
}
namespace Immediate::DirectX10
{
    class Renderer;
}
namespace Immediate::DirectX12
{
    class Renderer;
}
namespace Immediate::DirectX9
{
    class Renderer;
}
namespace Immediate::OpenGL
{
    class Renderer;
}
namespace Immediate::Vulkan
{
    class Renderer;
}
namespace Immediate::Metal
{
    class Renderer;
}
namespace Immediate::WebGL
{
    class Renderer;
}
