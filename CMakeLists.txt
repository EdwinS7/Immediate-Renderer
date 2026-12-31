cmake_minimum_required(VERSION 3.25)

project(ImmediateRenderer VERSION 1.00.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/utf-8 /W4 /permissive- /EHsc)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Backend selection — turn on as many as you want, at least one graphics
# backend. BACKEND_GLFW is an optional platform window layer (no graphics API).
set(BACKEND_DX9 OFF CACHE BOOL "Build the Direct3D 9 backend")
set(BACKEND_DX10 OFF CACHE BOOL "Build the Direct3D 10 backend")
set(BACKEND_DX11 ON CACHE BOOL "Build the Direct3D 11 backend")
set(BACKEND_DX12 OFF CACHE BOOL "Build the Direct3D 12 backend")
set(BACKEND_OPENGL OFF CACHE BOOL "Build the OpenGL backend (1.1 fixed function through 4.x core)")
set(BACKEND_VULKAN OFF CACHE BOOL "Build the Vulkan backend (needs the Vulkan SDK)")
set(BACKEND_METAL OFF CACHE BOOL "Build the Metal backend (macOS only)")
set(BACKEND_WEBGL OFF CACHE BOOL "Build the WebGL backend (Emscripten only)")
set(BACKEND_GLFW OFF CACHE BOOL "Build the GLFW window layer (platform windowing, any backend)")

# The immediate-mode GUI layer (ImmediateRenderer/GUI). Off by default; turn
# it on here or define IMMEDIATE_GUI yourself. Mirrors the retained renderer's
# IMPULSE_GUI switch.
set(IMMEDIATE_GUI OFF CACHE BOOL "Build the immediate-mode GUI layer (windows, tabs, widgets)")

# FreeType text atlas: only linked where a prebuilt FreeType lib exists
# (Windows). Under Emscripten a stub Font is compiled instead, so text drawing
# is a no-op there but the renderer still links.
if(EMSCRIPTEN)
    set(FONT_SOURCE ImmediateRenderer/FontStub.cpp)
else()
    set(FONT_SOURCE ImmediateRenderer/Font.cpp)
endif()

set(BACKEND_SOURCES "")
set(BACKEND_LIBS "")

# Platform window layer. Win32 is always built on Windows; GLFW is optional.
set(PLATFORM_SOURCES "")
set(GUI_SOURCES "")
if(IMMEDIATE_GUI)
    add_compile_definitions(IMMEDIATE_GUI)
    list(APPEND GUI_SOURCES ImmediateRenderer/GUI/Input.cpp)
    list(APPEND GUI_SOURCES ImmediateRenderer/GUI/Shapes.cpp)
    list(APPEND GUI_SOURCES ImmediateRenderer/GUI/Text.cpp)
    list(APPEND GUI_SOURCES ImmediateRenderer/GUI/Accessories.cpp)
    list(APPEND GUI_SOURCES ImmediateRenderer/GUI/Widgets.cpp)
    list(APPEND GUI_SOURCES ImmediateRenderer/GUI/Popups.cpp)
    list(APPEND GUI_SOURCES ImmediateRenderer/GUI/Panels.cpp)
    list(APPEND GUI_SOURCES ImmediateRenderer/GUI/Gui.cpp)
endif()
if(WIN32)
    list(APPEND PLATFORM_SOURCES ImmediateRenderer/Backends/Win32.cpp)
endif()

if(BACKEND_DX9)
    if(NOT WIN32)
        message(FATAL_ERROR "BACKEND_DX9 builds on Windows only")
    endif()
    add_compile_definitions(IMMEDIATE_DX9)
    list(APPEND BACKEND_SOURCES ImmediateRenderer/Backends/DirectX9.cpp)
    list(APPEND BACKEND_LIBS d3d9 d3dcompiler)
endif()
if(BACKEND_DX10)
    if(NOT WIN32)
        message(FATAL_ERROR "BACKEND_DX10 builds on Windows only")
    endif()
    add_compile_definitions(IMMEDIATE_DX10)
    list(APPEND BACKEND_SOURCES ImmediateRenderer/Backends/DirectX10.cpp)
    list(APPEND BACKEND_LIBS d3d10 dxgi d3dcompiler)
endif()
if(BACKEND_DX11)
    if(NOT WIN32)
        message(FATAL_ERROR "BACKEND_DX11 builds on Windows only")
    endif()
    add_compile_definitions(IMMEDIATE_DX11)
    list(APPEND BACKEND_SOURCES ImmediateRenderer/Backends/DirectX11.cpp)
    list(APPEND BACKEND_LIBS d3d11 dxgi d3dcompiler)
endif()
if(BACKEND_DX12)
    if(NOT WIN32)
        message(FATAL_ERROR "BACKEND_DX12 builds on Windows only")
    endif()
    add_compile_definitions(IMMEDIATE_DX12)
    list(APPEND BACKEND_SOURCES ImmediateRenderer/Backends/DirectX12.cpp)
    list(APPEND BACKEND_LIBS d3d12 dxgi d3dcompiler)
endif()
if(BACKEND_OPENGL)
    if(NOT WIN32)
        message(FATAL_ERROR "BACKEND_OPENGL (WGL) builds on Windows only; use the WebGL backend for other platforms")
    endif()
    add_compile_definitions(IMMEDIATE_OPENGL)
    list(APPEND BACKEND_SOURCES ImmediateRenderer/Backends/OpenGL.cpp)
    list(APPEND BACKEND_LIBS opengl32 gdi32)
endif()
if(BACKEND_VULKAN)
    if(NOT DEFINED ENV{VULKAN_SDK})
        message(FATAL_ERROR "BACKEND_VULKAN needs the VULKAN_SDK environment variable (e.g. C:/VulkanSDK/1.4.x)")
    endif()
    set(VULKAN_SDK "$ENV{VULKAN_SDK}")
    if(NOT EXISTS "${VULKAN_SDK}/Lib/vulkan-1.lib")
        message(FATAL_ERROR "VULKAN_SDK has no Lib/vulkan-1.lib: ${VULKAN_SDK}")
    endif()
    add_compile_definitions(IMMEDIATE_VULKAN)
    list(APPEND BACKEND_SOURCES ImmediateRenderer/Backends/Vulkan.cpp)
    list(APPEND BACKEND_LIBS "${VULKAN_SDK}/Lib/vulkan-1.lib")
endif()
if(BACKEND_METAL)
    if(NOT APPLE)
        message(FATAL_ERROR "BACKEND_METAL builds on macOS only")
    endif()
    add_compile_definitions(IMMEDIATE_METAL)
    list(APPEND BACKEND_SOURCES ImmediateRenderer/Backends/Metal.mm)
endif()
if(BACKEND_WEBGL)
    if(NOT EMSCRIPTEN)
        message(FATAL_ERROR "BACKEND_WEBGL builds under Emscripten only")
    endif()
    add_compile_definitions(IMMEDIATE_WEBGL)
    list(APPEND BACKEND_SOURCES ImmediateRenderer/Backends/WebGL.cpp)
endif()

if(NOT BACKEND_SOURCES)
    message(FATAL_ERROR "Enable at least one graphics backend (BACKEND_DX9/DX10/DX11/DX12/OPENGL/VULKAN/METAL/WEBGL)")
endif()

if(BACKEND_GLFW)
    # Vendored GLFW 3.4 prebuilt binaries (Thirdparty/GLFW). The static /MT
    # import-free lib matches this project's runtime-library setting.
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Thirdparty/GLFW/include/GLFW/glfw3.h")
        message(FATAL_ERROR "BACKEND_GLFW needs Thirdparty/GLFW (glfw-3.4.bin.WIN64); see Thirdparty/GLFW/include")
    endif()
    add_compile_definitions(IMMEDIATE_GLFW_WINDOW)
    list(APPEND BACKEND_SOURCES ImmediateRenderer/Backends/GLFW.cpp)
    if(WIN32)
        list(APPEND BACKEND_LIBS "${CMAKE_CURRENT_SOURCE_DIR}/Thirdparty/GLFW/lib-vc2015/glfw3_mt.lib")
    elseif(APPLE)
        list(APPEND BACKEND_LIBS "${CMAKE_CURRENT_SOURCE_DIR}/Thirdparty/GLFW/lib-macos-universal/libglfw3.a")
    else()
        message(FATAL_ERROR "BACKEND_GLFW has no prebuilt lib for this platform; build GLFW from source and link it manually")
    endif()
endif()

add_library(ImmediateRenderer STATIC
    ImmediateRenderer/Renderer.cpp
    ImmediateRenderer/DrawList.cpp
    ${FONT_SOURCE}
    ImmediateRenderer/Backends/Backend.cpp
    ${PLATFORM_SOURCES}
    ${BACKEND_SOURCES}
    ${GUI_SOURCES}
)

target_include_directories(ImmediateRenderer PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/Thirdparty/FreeType/include
)

if(BACKEND_GLFW)
    target_include_directories(ImmediateRenderer PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Thirdparty/GLFW/include")
endif()

if(BACKEND_VULKAN)
    target_include_directories(ImmediateRenderer BEFORE PUBLIC "${VULKAN_SDK}/Include")
endif()

if(BACKEND_LIBS)
    target_link_libraries(ImmediateRenderer PRIVATE ${BACKEND_LIBS})
endif()

if(BACKEND_METAL)
    target_link_libraries(ImmediateRenderer PRIVATE
        "-framework Metal"
        "-framework QuartzCore"
        "-framework AppKit"
    )
endif()

# Link FreeType from the bundled third-party folder (Windows only; the
# Emscripten build uses FontStub.cpp and does not link FreeType).
if(NOT EMSCRIPTEN)
    set(FREETYPE_LIB "${CMAKE_CURRENT_SOURCE_DIR}/Thirdparty/FreeType/lib/x64/freetype.lib")
    if(EXISTS "${FREETYPE_LIB}")
        target_link_libraries(ImmediateRenderer PRIVATE "${FREETYPE_LIB}")
    else()
        message(WARNING "Bundled FreeType x64 lib not found: ${FREETYPE_LIB}. Expect link errors.")
    endif()
endif()

# The shape-gallery demo is Windows-only (Win32 window + GDI screenshot).
if(NOT EMSCRIPTEN)
    add_executable(Demo Examples/Demo.cpp)
    target_link_libraries(Demo PRIVATE ImmediateRenderer)

    # The GUI demo needs the GUI layer and the Lucide icon font.
    if(IMMEDIATE_GUI AND WIN32)
        add_executable(GuiDemo Examples/GuiDemo.cpp)
        target_link_libraries(GuiDemo PRIVATE ImmediateRenderer)
        add_custom_command(TARGET GuiDemo POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/Thirdparty/Lucide/lucide.ttf"
                "$<TARGET_FILE_DIR:GuiDemo>/lucide.ttf"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/Thirdparty/FreeType/bin/x64/freetype.dll"
                "$<TARGET_FILE_DIR:GuiDemo>/freetype.dll"
            COMMENT "Copying lucide.ttf and freetype.dll next to the GUI demo"
        )
    endif()

    # The platform window layer is optional; the demo uses Win32 by default and
    # GLFW when BACKEND_GLFW is on (selected at runtime with --glfw).
    if(BACKEND_GLFW)
        target_compile_definitions(Demo PRIVATE IMMEDIATE_GLFW_WINDOW)
    endif()

    if(WIN32)
        # The demo needs the FreeType DLL next to it.
        add_custom_command(TARGET Demo POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/Thirdparty/FreeType/bin/x64/freetype.dll"
                "$<TARGET_FILE_DIR:Demo>/freetype.dll"
            COMMENT "Copying freetype.dll next to the demo"
        )
    endif()
endif()

# Emscripten / WebGL smoke test: renders a fixed scene and verifies pixels.
if(BACKEND_WEBGL)
    add_executable(WebglSmoke Examples/WebglSmoke.cpp)
    target_link_libraries(WebglSmoke PRIVATE ImmediateRenderer)
    # The backend is WebGL 2 (GLES 3.0); MIN/MAX also make Emscripten link the
    # WebGL 2 bindings rather than the WebGL 1 ones.
    target_link_options(WebglSmoke PRIVATE
        "--shell-file=${CMAKE_CURRENT_SOURCE_DIR}/Examples/webgl_shell.html"
        "-sALLOW_MEMORY_GROWTH=1"
        "-sMIN_WEBGL_VERSION=2"
        "-sMAX_WEBGL_VERSION=2"
    )
    set_target_properties(WebglSmoke PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/web" SUFFIX ".html")
endif()