#pragma once

// The optional GLFW platform window layer. Not a graphics backend: it only
// creates and pumps a window. Graphics backends still need a native window
// handle (HWND on Windows, NSWindow* on macOS); convert with
// glfwGetWin32Window()/glfwGetCocoaWindow() before handing it to the
// RendererDescription. Built only when IMMEDIATE_GLFW_WINDOW is defined.

#ifdef IMMEDIATE_GLFW_WINDOW

#include <GLFW/glfw3.h>

#include <cstdint>

namespace Immediate::GLFW
{
    // A simple window to draw into. Mirrors the Win32 window layer's API.
    // Esc or the window close button terminates it.
    class Window
    {
    public:
        Window(const char* Title, std::uint32_t Width, std::uint32_t Height);
        ~Window();

        Window(const Window&) = delete;
        Window& operator=(const Window&) = delete;

        ::GLFWwindow* GetHandle() const noexcept { return Handle; }
        // Framebuffer size in pixels (may exceed the window size on HiDPI).
        std::uint32_t GetWidth() const noexcept { return FramebufferWidth; }
        std::uint32_t GetHeight() const noexcept { return FramebufferHeight; }

        bool IsRunning() const noexcept;

        // Polls events once. Returns false when the window is gone.
        bool PumpMessage();

        // Polls every queued event and returns. Use in a loop with a sleep.
        void PumpAllMessages();

    private:
        static void FramebufferSizeCallbackImpl(::GLFWwindow* NativeWindow, int Width, int Height);
        static void KeyCallbackImpl(::GLFWwindow* NativeWindow, int Key, int Scancode, int Action, int Mods);

        ::GLFWwindow* Handle = nullptr;
        std::uint32_t FramebufferWidth = 0;
        std::uint32_t FramebufferHeight = 0;
    };
} // namespace Immediate::GLFW

#endif // IMMEDIATE_GLFW_WINDOW