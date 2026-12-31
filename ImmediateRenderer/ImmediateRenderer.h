#pragma once

// Immediate-mode 2D renderer. The GUI builds a fresh DrawList every frame;
// the renderer uploads it and draws it. Backends: Direct3D 9/10/11/12,
// OpenGL (1.1 fixed function through 4.x core), Vulkan and Metal (macOS only).
// WebGL runs under Emscripten. GLFW is an optional platform window layer.

#include "Config.h"
#include "Math.h"
#include "Renderer.h"
#include "Font.h"
#include "Backends/Backend.h"
#if defined(_WIN32)
#include "Backends/Win32.h"
#endif
#if defined(IMMEDIATE_GLFW_WINDOW)
#include "Backends/GLFW.h"
#endif

namespace Immediate
{
    inline constexpr const char* Version = "1.00.0";
}
