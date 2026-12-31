#pragma once

// Choose what is built in by defining a backend here, or in your project's
// preprocessor definitions. Backend defines map to the GraphicsApi enum.
// With none, Direct3D 11 is built in.

// DX9     - Direct3D 9, shader model 3
// DX10    - Direct3D 10, shader model 4
// DX11    - Direct3D 11 (default)
// DX12    - Direct3D 12
// OPENGL  - OpenGL; runs on 1.1+ fixed function and 3.2+/4.x core (queried at runtime)
// VULKAN  - Vulkan (needs the Vulkan SDK: add $(VULKAN_SDK)\Include)
// METAL   - Apple Metal (macOS only; needs the Metal SDK)
// WEBGL   - WebGL 1/2 via Emscripten (only builds under Emscripten)

// The GLFW window layer (Backends/GLFW.h) is platform windowing, not a
// graphics backend; enable it with the BACKEND_GLFW CMake option.

// IMMEDIATE_GUI builds the immediate-mode GUI layer (GUI/): windows, tabs,
// panels and widgets that emit DrawList commands each frame. It is off by
// default; the CMake option IMMEDIATE_GUI=ON turns it on for all targets.

// #define IMMEDIATE_DX9
// #define IMMEDIATE_DX10
// #define IMMEDIATE_DX11
// #define IMMEDIATE_DX12
// #define IMMEDIATE_OPENGL
// #define IMMEDIATE_VULKAN
// #define IMMEDIATE_METAL
// #define IMMEDIATE_WEBGL

#ifndef IMMEDIATE_VSYNC
#define IMMEDIATE_VSYNC 0
#endif

#if !defined(IMMEDIATE_DX9) && !defined(IMMEDIATE_DX11) && !defined(IMMEDIATE_DX12) && \
    !defined(IMMEDIATE_OPENGL) && !defined(IMMEDIATE_VULKAN) && !defined(IMMEDIATE_METAL)
#define IMMEDIATE_DX11
#endif