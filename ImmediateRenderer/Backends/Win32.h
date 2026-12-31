#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>
#include <string_view>

#ifdef IMMEDIATE_GUI
#include "ImmediateRenderer/GUI/Input.h"
#endif

namespace Immediate::Win32
{
#ifdef IMMEDIATE_GUI
    // Feeds the GUI input state from window messages. Returns true when the
    // message was handled (and DefWindowProc should be skipped).
    bool ProcessInputMessage(HWND Window, UINT Message, WPARAM WideParameter, LPARAM LongParameter,
                             bool CaptureMouse);

    // Applies the GUI's requested cursor shape if it changed since last call.
    void UpdateCursor() noexcept;
#endif
    // A simple window to draw into. The platform owns the message pump.
    class Window;

    class Window
    {
    public:
        friend LRESULT CALLBACK WindowProcedure(HWND Host, UINT Message, WPARAM WideParameter, LPARAM LongParameter);
        Window(std::wstring_view Title, std::uint32_t Width, std::uint32_t Height);
        ~Window();

        Window(const Window&) = delete;
        Window& operator=(const Window&) = delete;

        HWND GetHandle() const noexcept { return Handle; }
        std::uint32_t GetWidth() const noexcept { return ClientWidth; }
        std::uint32_t GetHeight() const noexcept { return ClientHeight; }

        bool IsRunning() const noexcept { return Running; }

        // Pumps a single message. Returns false when the window is gone.
        bool PumpMessage();

        // Pumps every queued message and returns. Use in a loop with a sleep.
        void PumpAllMessages();

    private:
        HWND Handle = nullptr;
        std::uint32_t ClientWidth = 0;
        std::uint32_t ClientHeight = 0;
        bool Running = true;
    };

    std::wstring ToWide(std::string_view Utf8);
    std::string ToNarrow(std::wstring_view Wide);
} // namespace Immediate::Win32
