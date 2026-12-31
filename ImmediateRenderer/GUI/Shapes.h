#pragma once

// Immediate-mode shapes: the same geometry the retained renderer's Shapes
// classes build, emitted straight into a DrawList each frame. All functions
// take screen-space coordinates; the caller owns layout.

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "ImmediateRenderer/Math.h"
#include "ImmediateRenderer/Renderer.h"

namespace Immediate::Gui
{
    enum class CornerFlags : std::uint8_t
    {
        None = 0,
        TopLeft = 1 << 0,
        TopRight = 1 << 1,
        BottomLeft = 1 << 2,
        BottomRight = 1 << 3,

        Top = TopLeft | TopRight,
        Bottom = BottomLeft | BottomRight,
        Left = TopLeft | BottomLeft,
        Right = TopRight | BottomRight,

        All = Top | Bottom
    };

    enum class TriangleCorners : std::uint8_t
    {
        None = 0,
        First = 1 << 0,
        Second = 1 << 1,
        Third = 1 << 2,

        All = First | Second | Third
    };

    enum class StrokePosition : std::uint8_t
    {
        Outer,
        Center,
        Inner
    };

    constexpr CornerFlags operator|(CornerFlags Left, CornerFlags Right) noexcept
    {
        return static_cast<CornerFlags>(static_cast<std::uint8_t>(Left) | static_cast<std::uint8_t>(Right));
    }

    constexpr TriangleCorners operator|(TriangleCorners Left, TriangleCorners Right) noexcept
    {
        return static_cast<TriangleCorners>(static_cast<std::uint8_t>(Left) | static_cast<std::uint8_t>(Right));
    }

    constexpr bool HasFlag(CornerFlags Value, CornerFlags Flag) noexcept
    {
        return (static_cast<std::uint8_t>(Value) & static_cast<std::uint8_t>(Flag)) != 0;
    }

    constexpr bool HasFlag(TriangleCorners Value, TriangleCorners Flag) noexcept
    {
        return (static_cast<std::uint8_t>(Value) & static_cast<std::uint8_t>(Flag)) != 0;
    }

    enum class GradientDirection : std::uint8_t
    {
        Horizontal,
        Vertical
    };

    // Filled or outlined box with optional per-corner rounding. Negative
    // Segments picks the corner tessellation from the radius.
    void DrawRectangle(DrawList& List, const Rect& Box, Color Tint, float Radius = 0.f,
                       CornerFlags Corners = CornerFlags::All, int Segments = -1, bool Filled = true,
                       float Thickness = 1.f);

    // Same box geometry, colors lerped across the texture coordinates.
    void DrawGradient(DrawList& List, const Rect& Box, Color StartColor, Color EndColor,
                      GradientDirection Direction = GradientDirection::Vertical, float Radius = 0.f,
                      CornerFlags Corners = CornerFlags::All, int Segments = -1, bool Filled = true,
                      float Thickness = 1.f);

    // Soft light around a rectangle: rings of rounded outlines, each fainter.
    void DrawGlow(DrawList& List, Vector2 Position, Vector2 Size, Color StartColor, Color EndColor,
                  float Spread = 8.f);

    void DrawCircle(DrawList& List, Vector2 Center, float Radius, Color Tint, int Segments = 32,
                    bool Filled = true, float Thickness = 1.f);

    // Segments are independent quads, like the retained renderer's Polyline.
    void DrawPolyline(DrawList& List, std::span<const Vector2> Points, Color Tint, float Thickness = 1.f,
                      bool Closed = false);

    // Convex fan fill.
    void DrawPolygon(DrawList& List, std::span<const Vector2> Points, Color Tint);

    void DrawTriangle(DrawList& List, const std::array<Vector2, 3>& Points, Color Tint, float Radius = 0.f,
                      TriangleCorners Corners = TriangleCorners::All, int Segments = -1, bool Filled = true,
                      float Thickness = 1.f);

    // Outlined box: a ring between two rectangle paths.
    void DrawStroke(DrawList& List, const Rect& Box, Color Tint, StrokePosition Placement = StrokePosition::Center,
                    float BorderOffset = 0.f, float Thickness = 1.f, float Radius = 0.f,
                    CornerFlags Corners = CornerFlags::All, int Segments = -1);
} // namespace Immediate::Gui