#include "Win32.h"

#include <string>

#ifdef IMMEDIATE_GUI
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windowsx.h>

#include "ImmediateRenderer/GUI/Input.h"
#endif

namespace Immediate::Win32
{
#ifdef IMMEDIATE_GUI
    namespace
    {
        HCURSOR LoadShape(Input::CursorShape Shape) noexcept
        {
            switch (Shape)
            {
            case Input::CursorShape::ResizeHorizontal: return LoadCursor(nullptr, IDC_SIZEWE);
            case Input::CursorShape::ResizeVertical: return LoadCursor(nullptr, IDC_SIZENS);
            case Input::CursorShape::ResizeDiagonalDown: return LoadCursor(nullptr, IDC_SIZENWSE);
            case Input::CursorShape::ResizeDiagonalUp: return LoadCursor(nullptr, IDC_SIZENESW);
            case Input::CursorShape::Text: return LoadCursor(nullptr, IDC_IBEAM);
            default: return LoadCursor(nullptr, IDC_ARROW);
            }
        }

        // UTF-16 for unicode windows, ANSI otherwise
        void AddTypedCharacter(HWND Window, WPARAM Value)
        {
            static wchar_t HighSurrogate = 0;
            auto Unit = static_cast<wchar_t>(Value);
            if (!IsWindowUnicode(Window))
            {
                const char Byte = static_cast<char>(Value);
                if (MultiByteToWideChar(CP_ACP, 0, &Byte, 1, &Unit, 1) != 1)
                    return;
            }

            if (IS_HIGH_SURROGATE(Unit))
            {
                HighSurrogate = Unit;
                return;
            }
            char32_t Codepoint = Unit;
            if (IS_LOW_SURROGATE(Unit))
            {
                if (HighSurrogate == 0)
                    return;
                Codepoint = 0x10000u + ((static_cast<char32_t>(HighSurrogate) - 0xD800u) << 10) + (Unit - 0xDC00u);
            }
            HighSurrogate = 0;
            Input::AddCharacter(Codepoint);
        }

        void PressMouseButton(HWND Window, int Button, bool Capture)
        {
            // capture so we still get the release outside the window
            Input::SetKeyState(Button, true);
            if (Capture)
                SetCapture(Window);
        }

        void ReleaseMouseButton(int Button, bool Capture)
        {
            Input::SetKeyState(Button, false);
            if (Capture && !Input::IsKeyDown(Input::MouseLeft) && !Input::IsKeyDown(Input::MouseRight) &&
                !Input::IsKeyDown(Input::MouseMiddle))
            {
                ReleaseCapture();
            }
        }
    } // namespace

    bool ProcessInputMessage(HWND Window, UINT Message, WPARAM WideParameter, LPARAM LongParameter, bool CaptureMouse)
    {
        switch (Message)
        {
        // SYS variants cover Alt
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: Input::SetKeyState(static_cast<int>(WideParameter), true); break;
        case WM_KEYUP:
        case WM_SYSKEYUP: Input::SetKeyState(static_cast<int>(WideParameter), false); break;
        case WM_CHAR: AddTypedCharacter(Window, WideParameter); break;
        case WM_MOUSEWHEEL:
            Input::AddScroll(static_cast<float>(GET_WHEEL_DELTA_WPARAM(WideParameter)) / WHEEL_DELTA);
            break;
        case WM_XBUTTONDOWN:
            PressMouseButton(Window,
                             GET_XBUTTON_WPARAM(WideParameter) == XBUTTON1 ? Input::MouseBack : Input::MouseForward,
                             CaptureMouse);
            break;
        case WM_XBUTTONUP:
            ReleaseMouseButton(GET_XBUTTON_WPARAM(WideParameter) == XBUTTON1 ? Input::MouseBack : Input::MouseForward,
                               CaptureMouse);
            break;
        case WM_LBUTTONDOWN: PressMouseButton(Window, Input::MouseLeft, CaptureMouse); break;
        case WM_LBUTTONUP: ReleaseMouseButton(Input::MouseLeft, CaptureMouse); break;
        case WM_RBUTTONDOWN: PressMouseButton(Window, Input::MouseRight, CaptureMouse); break;
        case WM_RBUTTONUP: ReleaseMouseButton(Input::MouseRight, CaptureMouse); break;
        case WM_MBUTTONDOWN: PressMouseButton(Window, Input::MouseMiddle, CaptureMouse); break;
        case WM_MBUTTONUP: ReleaseMouseButton(Input::MouseMiddle, CaptureMouse); break;

        case WM_MOUSEMOVE:
            Input::SetCursorPosition(
                {static_cast<float>(GET_X_LPARAM(LongParameter)), static_cast<float>(GET_Y_LPARAM(LongParameter))});
            break;

        case WM_KILLFOCUS: Input::ResetKeys(); break;

        case WM_CAPTURECHANGED:
            // capturing again for a second button is fine
            if (reinterpret_cast<HWND>(LongParameter) != Window)
            {
                Input::SetKeyState(Input::MouseLeft, false);
                Input::SetKeyState(Input::MouseRight, false);
                Input::SetKeyState(Input::MouseMiddle, false);
            }
            break;

        case WM_SETCURSOR:
            // Windows handles the frame cursors
            if (LOWORD(LongParameter) == HTCLIENT)
            {
                SetCursor(LoadShape(Input::GetCursorShape()));
                return true;
            }
            break;
        }
        return false;
    }

    void UpdateCursor() noexcept
    {
        static Input::CursorShape Applied = Input::CursorShape::Arrow;

        const Input::CursorShape Wanted = Input::GetCursorShape();
        if (Applied == Wanted)
            return;

        Applied = Wanted;
        SetCursor(LoadShape(Wanted));
    }
#endif // IMMEDIATE_GUI

    namespace
    {
        constexpr const wchar_t* ClassName = L"ImmediateRendererWindow";
        bool Registered = false;
    } // namespace

    LRESULT CALLBACK WindowProcedure(HWND Host, UINT Message, WPARAM WideParameter, LPARAM LongParameter)
    {
#ifdef IMMEDIATE_GUI
        // Feed the GUI input state first; handled messages skip DefWindowProc.
        if (ProcessInputMessage(Host, Message, WideParameter, LongParameter, true))
            return true;
#endif
        if (Message == WM_SIZE)
        {
            auto* Impl = reinterpret_cast<Window*>(reinterpret_cast<void*>(GetWindowLongPtrW(Host, GWLP_USERDATA)));
            if (Impl)
            {
                Impl->ClientWidth = LOWORD(LongParameter);
                Impl->ClientHeight = HIWORD(LongParameter);
            }
        }
        else if (Message == WM_CLOSE || Message == WM_DESTROY)
        {
            auto* Impl = reinterpret_cast<Window*>(reinterpret_cast<void*>(GetWindowLongPtrW(Host, GWLP_USERDATA)));
            if (Impl)
                Impl->Running = false;
            if (Message == WM_DESTROY)
                PostQuitMessage(0);
        }
        return DefWindowProcW(Host, Message, WideParameter, LongParameter);
    }

    static void EnsureRegistered()
    {
        if (Registered)
            return;
        WNDCLASSEXW Class{};
        Class.cbSize = sizeof(WNDCLASSEXW);
        Class.style = CS_HREDRAW | CS_VREDRAW;
        Class.lpfnWndProc = WindowProcedure;
        Class.hInstance = GetModuleHandleW(nullptr);
        Class.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // IDC_ARROW
        Class.hbrBackground = nullptr;
        Class.lpszClassName = ClassName;
        if (RegisterClassExW(&Class))
            Registered = true;
    }

    Window::Window(std::wstring_view Title, std::uint32_t Width, std::uint32_t Height)
    {
        EnsureRegistered();

        RECT Bounds{0, 0, static_cast<LONG>(Width), static_cast<LONG>(Height)};
        AdjustWindowRectEx(&Bounds, WS_OVERLAPPEDWINDOW, FALSE, 0);
        const int FrameWidth = Bounds.right - Bounds.left;
        const int FrameHeight = Bounds.bottom - Bounds.top;

        Handle = CreateWindowExW(0, ClassName, Title.data(), WS_OVERLAPPEDWINDOW,
                                 CW_USEDEFAULT, CW_USEDEFAULT, FrameWidth, FrameHeight,
                                 nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!Handle)
            return;

        SetWindowLongPtrW(Handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

        RECT Client = {0, 0, 0, 0};
        GetClientRect(Handle, &Client);
        ClientWidth = static_cast<std::uint32_t>(Client.right - Client.left);
        ClientHeight = static_cast<std::uint32_t>(Client.bottom - Client.top);

        ShowWindow(Handle, SW_SHOWDEFAULT);
        UpdateWindow(Handle);
    }

    Window::~Window()
    {
        if (Handle)
        {
            SetWindowLongPtrW(Handle, GWLP_USERDATA, 0);
            DestroyWindow(Handle);
            Handle = nullptr;
        }
    }

    bool Window::PumpMessage()
    {
        MSG Message{};
        while (PeekMessageW(&Message, Handle, 0, 0, PM_REMOVE))
        {
            if (Message.message == WM_QUIT)
            {
                Running = false;
                return false;
            }
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
        return Running;
    }

    void Window::PumpAllMessages()
    {
        MSG Message{};
        while (PeekMessageW(&Message, Handle, 0, 0, PM_REMOVE))
        {
            if (Message.message == WM_QUIT)
            {
                Running = false;
                return;
            }
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
    }

    std::wstring ToWide(std::string_view Utf8)
    {
        if (Utf8.empty())
            return {};
        const int Size = MultiByteToWideChar(CP_UTF8, 0, Utf8.data(), static_cast<int>(Utf8.size()), nullptr, 0);
        if (Size <= 0)
            return {};

        std::wstring Result(Size, 0);
        MultiByteToWideChar(CP_UTF8, 0, Utf8.data(), static_cast<int>(Utf8.size()), Result.data(), Size);
        return Result;
    }

    std::string ToNarrow(std::wstring_view Wide)
    {
        if (Wide.empty())
            return {};
        const int Size = WideCharToMultiByte(CP_UTF8, 0, Wide.data(), static_cast<int>(Wide.size()), nullptr, 0, nullptr, nullptr);
        if (Size <= 0)
            return {};

        std::string Result(Size, 0);
        WideCharToMultiByte(CP_UTF8, 0, Wide.data(), static_cast<int>(Wide.size()), Result.data(), Size, nullptr, nullptr);
        return Result;
    }
} // namespace Immediate::Win32
