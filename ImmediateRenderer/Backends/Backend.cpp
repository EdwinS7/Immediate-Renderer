#include "Backend.h"

#include "../Renderer.h"

#if defined(IMMEDIATE_DX11)
#include "DirectX11.h"
#endif
#if defined(IMMEDIATE_DX9)
#include "DirectX9.h"
#endif
#if defined(IMMEDIATE_DX10)
#include "DirectX10.h"
#endif
#if defined(IMMEDIATE_DX12)
#include "DirectX12.h"
#endif
#if defined(IMMEDIATE_OPENGL)
#include "OpenGL.h"
#endif
#if defined(IMMEDIATE_VULKAN)
#include "Vulkan.h"
#endif
#if defined(IMMEDIATE_METAL) && defined(__APPLE__)
#include "Metal.h"
#endif
#if defined(IMMEDIATE_WEBGL)
#include "WebGL.h"
#endif

namespace Immediate
{
    std::unique_ptr<Renderer> CreateRenderer(GraphicsApi Api, const RendererDescription& Description)
    {
        switch (Api)
        {
        case GraphicsApi::DirectX9:
#if defined(IMMEDIATE_DX9)
            return DirectX9::Renderer::Create(Description);
#else
            return nullptr;
#endif
        case GraphicsApi::DirectX10:
#if defined(IMMEDIATE_DX10)
            return DirectX10::Renderer::Create(Description);
#else
            return nullptr;
#endif
        case GraphicsApi::DirectX11:
#if defined(IMMEDIATE_DX11)
            return DirectX11::Renderer::Create(Description);
#else
            return nullptr;
#endif
        case GraphicsApi::DirectX12:
#if defined(IMMEDIATE_DX12)
            return DirectX12::Renderer::Create(Description);
#else
            return nullptr;
#endif
        case GraphicsApi::OpenGL:
#if defined(IMMEDIATE_OPENGL)
            return OpenGL::Renderer::Create(Description);
#else
            return nullptr;
#endif
        case GraphicsApi::Vulkan:
#if defined(IMMEDIATE_VULKAN)
            return Vulkan::Renderer::Create(Description);
#else
            return nullptr;
#endif
        case GraphicsApi::Metal:
#if defined(IMMEDIATE_METAL) && defined(__APPLE__)
            return Metal::Renderer::Create(Description);
#else
            return nullptr;
#endif
        case GraphicsApi::WebGL:
#if defined(IMMEDIATE_WEBGL)
            return WebGL::Renderer::Create(Description);
#else
            return nullptr;
#endif
        }
        return nullptr;
    }
} // namespace Immediate
