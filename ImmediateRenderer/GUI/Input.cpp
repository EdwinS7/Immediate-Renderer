#include "ImmediateRenderer/GUI/Input.h"

#include <bitset>
#include <format>

namespace Immediate::Input
{
    namespace
    {
        constexpr std::size_t KeyCount = 256;

        std::bitset<KeyCount> CurrentKeys;
        std::bitset<KeyCount> PreviousKeys;
        Vector2 CursorPosition;
        float Scrolled = 0.f;
        std::u32string Typed;
        CursorShape RequestedShape = CursorShape::Arrow;

        constexpr bool IsValidKey(int Key) noexcept
        {
            return Key >= 0 && static_cast<std::size_t>(Key) < KeyCount;
        }
    } // namespace

    void SetKeyState(int Key, bool Down) noexcept
    {
        if (IsValidKey(Key))
            CurrentKeys[static_cast<std::size_t>(Key)] = Down;
    }

    void ResetKeys() noexcept
    {
        CurrentKeys.reset();
        Scrolled = 0.f;
        Typed.clear();
    }

    void SetCursorPosition(Vector2 Position) noexcept
    {
        CursorPosition = Position;
    }

    void EndFrame() noexcept
    {
        PreviousKeys = CurrentKeys;
        Scrolled = 0.f;
        Typed.clear();
    }

    bool IsKeyDown(int Key) noexcept
    {
        return IsValidKey(Key) && CurrentKeys[static_cast<std::size_t>(Key)];
    }

    bool WasKeyPressed(int Key) noexcept
    {
        return IsKeyDown(Key) && !PreviousKeys[static_cast<std::size_t>(Key)];
    }

    bool WasKeyReleased(int Key) noexcept
    {
        return IsValidKey(Key) && !IsKeyDown(Key) && PreviousKeys[static_cast<std::size_t>(Key)];
    }

    Vector2 GetCursorPosition() noexcept
    {
        return CursorPosition;
    }

    void AddScroll(float Notches) noexcept
    {
        Scrolled += Notches;
    }

    void AddCharacter(char32_t Codepoint)
    {
        Typed.push_back(Codepoint);
    }

    float GetScroll() noexcept
    {
        return Scrolled;
    }

    std::u32string_view GetCharacters() noexcept
    {
        return Typed;
    }

    std::string GetKeyName(int Key)
    {
        // letters and digits are their own codes
        if ((Key >= '0' && Key <= '9') || (Key >= 'A' && Key <= 'Z'))
            return std::string(1, static_cast<char>(Key));
        if (Key >= 0x70 && Key <= 0x87)
            return std::format("F{}", Key - 0x6F);
        if (Key >= 0x60 && Key <= 0x69)
            return std::format("Num {}", Key - 0x60);

        switch (Key)
        {
        case 0: return "None";
        case MouseLeft: return "Mouse 1";
        case MouseRight: return "Mouse 2";
        case MouseMiddle: return "Mouse 3";
        case MouseBack: return "Mouse 4";
        case MouseForward: return "Mouse 5";
        case KeyBackspace: return "Back";
        case KeyTab: return "Tab";
        case KeyEnter: return "Enter";
        case 0x10: return "Shift";
        case 0x11: return "Ctrl";
        case 0x12: return "Alt";
        case 0x14: return "Caps";
        case KeyEscape: return "Esc";
        case 0x20: return "Space";
        case 0x21: return "PgUp";
        case 0x22: return "PgDn";
        case KeyEnd: return "End";
        case KeyHome: return "Home";
        case KeyLeft: return "Left";
        case 0x26: return "Up";
        case KeyRight: return "Right";
        case 0x28: return "Down";
        case KeyInsert: return "Ins";
        case KeyDelete: return "Del";
        case 0x6A: return "Num *";
        case 0x6B: return "Num +";
        case 0x6D: return "Num -";
        case 0x6E: return "Num .";
        case 0x6F: return "Num /";
        case 0xBA: return ";";
        case 0xBB: return "=";
        case 0xBC: return ",";
        case 0xBD: return "-";
        case 0xBE: return ".";
        case 0xBF: return "/";
        case 0xC0: return "`";
        case 0xDB: return "[";
        case 0xDC: return "\\";
        case 0xDD: return "]";
        case 0xDE: return "'";
        default: return std::format("Key {}", Key);
        }
    }

    void SetCursorShape(CursorShape Shape) noexcept
    {
        RequestedShape = Shape;
    }

    CursorShape GetCursorShape() noexcept
    {
        return RequestedShape;
    }
} // namespace Immediate::Input