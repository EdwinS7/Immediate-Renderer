#include "GLFW.h"

#ifdef IMMEDIATE_GLFW_WINDOW

#include <GLFW/glfw3.h>

namespace Immediate::GLFW
{
    namespace
    {
        // Reference-counted GLFW initialization: the library may be initialized
        // once and terminated when the last window goes away.
        int InitializationCount = 0;

        void EnsureInitialized()
        {
            if (InitializationCount++ == 0)
                glfwInit();
        }

        void Shutdown()
        {
            if (--InitializationCount <= 0)
            {
                InitializationCount = 0;
                glfwTerminate();
            }
        }
    } // namespace

    void Window::FramebufferSizeCallbackImpl(::GLFWwindow* NativeWindow, int Width, int Height)
    {
        auto* Self = static_cast<Window*>(glfwGetWindowUserPointer(NativeWindow));
        if (!Self)
            return;
        Self->FramebufferWidth = Width > 0 ? static_cast<std::uint32_t>(Width) : 0;
        Self->FramebufferHeight = Height > 0 ? static_cast<std::uint32_t>(Height) : 0;
    }

    void Window::KeyCallbackImpl(::GLFWwindow* NativeWindow, int Key, int, int Action, int)
    {
        // Esc closes the window, matching the Win32 layer's close button.
        if (Key == GLFW_KEY_ESCAPE && Action == GLFW_PRESS)
            glfwSetWindowShouldClose(NativeWindow, GLFW_TRUE);
    }

    Window::Window(const char* Title, std::uint32_t Width, std::uint32_t Height)
    {
        EnsureInitialized();

        Handle = glfwCreateWindow(static_cast<int>(Width), static_cast<int>(Height), Title, nullptr, nullptr);
        if (!Handle)
        {
            Shutdown();
            return;
        }

        glfwSetWindowUserPointer(Handle, this);
        glfwSetFramebufferSizeCallback(Handle, FramebufferSizeCallbackImpl);
        glfwSetKeyCallback(Handle, KeyCallbackImpl);

        int FrameWidth = 0;
        int FrameHeight = 0;
        glfwGetFramebufferSize(Handle, &FrameWidth, &FrameHeight);
        FramebufferWidth = FrameWidth > 0 ? static_cast<std::uint32_t>(FrameWidth) : 0;
        FramebufferHeight = FrameHeight > 0 ? static_cast<std::uint32_t>(FrameHeight) : 0;
    }

    Window::~Window()
    {
        if (Handle)
        {
            glfwSetWindowUserPointer(Handle, nullptr);
            glfwDestroyWindow(Handle);
            Handle = nullptr;
            Shutdown();
        }
    }

    bool Window::IsRunning() const noexcept
    {
        return Handle != nullptr && glfwWindowShouldClose(Handle) == GLFW_FALSE;
    }

    bool Window::PumpMessage()
    {
        glfwPollEvents();
        return IsRunning();
    }

    void Window::PumpAllMessages()
    {
        glfwPollEvents();
    }
} // namespace Immediate::GLFW

#endif // IMMEDIATE_GLFW_WINDOW