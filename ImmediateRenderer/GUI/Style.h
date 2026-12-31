#pragma once

// Immediate-mode GUI style: the same theme, metrics and icon codepoints as the
// retained renderer's GUI, ported over unchanged so both look identical.

#include <array>
#include <cmath>
#include <cstddef>

#include "ImmediateRenderer/Font.h"
#include "ImmediateRenderer/Math.h"

namespace Immediate::Gui
{
    inline constexpr std::size_t SeriesColorCount = 6;

    inline constexpr float AccentLineOpacity = 0.9f; // opacity at its right end
    inline constexpr float AccentGlowOpacity = 0.22f;
    inline constexpr float AccentGlowSpread = 7.f;

    // marks the selected entry in the sidebar and lists
    inline constexpr float SelectionOpacity = 0.16f;
    inline constexpr float SelectionMarkerWidth = 2.f;

    struct Style
    {
        Color Accent;
        Color TextPrimary;
        Color TextSecondary;
        Color TextDisabled;
        Color WindowBackground; // content area
        Color ChromeBackground; // sidebar
        Color HeaderTop;        // top of the title bar gradient
        Color FooterBottom;     // bottom of the footer gradient
        Color PopupBackground;
        Color FrameBackground; // boxes and inputs
        Color Border;
        Color InnerBorder;
        Color ScrollBar;
        Color Separator;
        Color IconInactive;
        Color IconHovered;
        Color GroupBackground; // panel body
        Color GroupHeader;     // panel header
        Color ControlHovered;
        Color ControlBorder;
        Color GridLine;

        // Chart colors that stay distinct for color-blind users. The first is the accent.
        std::array<Color, SeriesColorCount> Series;

        float WindowRounding = 4.f;
        float ChildRounding = 7.f;
        float FrameRounding = 3.f;
        float PopupRounding = 4.f;
        float WindowStrokeThickness = 1.f;
        float SeparatorThickness = 1.f;
        float HeaderHeight = 44.f;
        float FooterHeight = 24.f;
        float SidebarWidth = 132.f; // can be dragged wider
        float MinimumSidebarWidth = 88.f;
        float MaximumSidebarWidth = 260.f;
        float ResizeMargin = 6.f;
        float CornerGrabSize = 16.f; // length of a corner grab
        float AnimationSpeed = 22.f; // how fast windows follow the mouse, 0 is instant
        float SelectionSpeed = 16.f; // every other animation

        static Style Dark()
        {
            Style Theme;
            Theme.Accent = {150, 132, 222};
            Theme.TextPrimary = {222, 222, 226};
            Theme.TextSecondary = {160, 160, 166};
            Theme.TextDisabled = {108, 108, 114};
            Theme.WindowBackground = {15, 15, 15};
            Theme.ChromeBackground = {20, 20, 20};
            Theme.HeaderTop = {28, 28, 28};
            Theme.FooterBottom = {15, 15, 15};
            Theme.PopupBackground = {15, 15, 15};
            Theme.FrameBackground = {15, 15, 15};
            Theme.Border = {0, 0, 0};
            Theme.InnerBorder = {42, 42, 45};
            Theme.ScrollBar = {35, 35, 35};
            Theme.Separator = {40, 40, 43};
            Theme.IconInactive = {96, 96, 102};
            Theme.IconHovered = {170, 170, 178};
            Theme.GroupBackground = {18, 18, 19};
            Theme.GroupHeader = {24, 24, 26};
            Theme.ControlHovered = {25, 25, 28};
            Theme.ControlBorder = {33, 33, 36};
            Theme.GridLine = {34, 34, 37};
            Theme.Series = {Color{150, 132, 222}, Color{0, 168, 136},  Color{231, 102, 36},
                            Color{51, 140, 237},  Color{226, 77, 139}, Color{210, 142, 5}};
            return Theme;
        }
    };

    // Lucide codepoints
    namespace Icons
    {
        inline constexpr char32_t Bug = 0xE20C;
        inline constexpr char32_t Settings = 0xE154;
        inline constexpr char32_t Search = 0xE151;
        inline constexpr char32_t LayoutGrid = 0xE0FF;
        inline constexpr char32_t Check = 0xE06C;
        inline constexpr char32_t ChevronDown = 0xE06D;
        inline constexpr char32_t ChevronRight = 0xE06F;
        inline constexpr char32_t Menu = 0xE115;
        inline constexpr char32_t Zap = 0xE1B4;
        inline constexpr char32_t Clock = 0xE087;
        inline constexpr char32_t Cpu = 0xE0A9;
    } // namespace Icons

    struct Fonts
    {
        Font& Title;       // subtab names
        Font& Description; // subtab descriptions
        Font& Heading;     // panel titles
        Font& Text;        // panel contents
        Font& Icons;       // tab icons
        Font& Glyphs;      // small icons on controls
    };

    struct Eased
    {
        float Value = 0.f;
        float Target = 0.f;

        bool IsSettled() const noexcept { return Value == Target; }

        void Reset(float Level) noexcept { Value = Target = Level; }

        // true if it changed
        bool Step(float Fraction) noexcept
        {
            if (IsSettled())
                return false;
            Value += (Target - Value) * Fraction;
            if (std::abs(Target - Value) < 0.005f)
                Value = Target;
            return true;
        }
    };
} // namespace Immediate::Gui