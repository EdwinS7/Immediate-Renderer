#pragma once

// Immediate-mode GUI input state, fed by the platform layer once per frame.
// This is a faithful port of the retained renderer's input API: the same
// names, the same semantics. The platform layer sets state from window
// messages; widgets query it; the app calls EndFrame() once per frame after
// drawing, which rolls Current into Previous and clears per-frame accumulators.

#include <string>
#include <string_view>

#include "ImmediateRenderer/Math.h"

namespace Immediate::Input
{
    enum class CursorShape
    {
        Arrow,
        ResizeHorizontal,
        ResizeVertical,
        ResizeDiagonalDown,
        ResizeDiagonalUp,
        Text,
    };

    // Virtual-key codes match Win32; mouse buttons continue the numbering.
    inline constexpr int MouseLeft = 0x01;
    inline constexpr int MouseRight = 0x02;
    inline constexpr int MouseMiddle = 0x04;
    inline constexpr int MouseBack = 0x05;
    inline constexpr int MouseForward = 0x06;
    inline constexpr int KeyBackspace = 0x08;
    inline constexpr int KeyTab = 0x09;
    inline constexpr int KeyEnter = 0x0D;
    inline constexpr int KeyEscape = 0x1B;
    inline constexpr int KeyEnd = 0x23;
    inline constexpr int KeyHome = 0x24;
    inline constexpr int KeyLeft = 0x25;
    inline constexpr int KeyRight = 0x27;
    inline constexpr int KeyInsert = 0x2D;
    inline constexpr int KeyDelete = 0x2E;
    inline constexpr int KeyCodeCount = 256;

    // --- backend setters ---
    void SetKeyState(int Key, bool Down) noexcept;
    void ResetKeys() noexcept;
    void SetCursorPosition(Vector2 Position) noexcept;
    void AddScroll(float Notches) noexcept; // positive scrolls up
    void AddCharacter(char32_t Codepoint);   // includes backspace and enter

    // Call once per frame after handling input: rolls Current keys into
    // Previous and clears the scroll/character accumulators.
    void EndFrame() noexcept;

    // --- queries ---
    bool IsKeyDown(int Key) noexcept;
    bool WasKeyPressed(int Key) noexcept;
    bool WasKeyReleased(int Key) noexcept;
    Vector2 GetCursorPosition() noexcept;
    float GetScroll() noexcept;                   // since the last EndFrame
    std::u32string_view GetCharacters() noexcept; // typed this frame
    std::string GetKeyName(int Key);
    void SetCursorShape(CursorShape Shape) noexcept;
    CursorShape GetCursorShape() noexcept;
} // namespace Immediate::Input