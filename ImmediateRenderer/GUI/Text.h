#pragma once

// Text helpers shared by the GUI layer: measuring, centering, ellipsizing and
// icon placement. Same semantics as the retained renderer's Popups helpers.

#include <string>
#include <string_view>

#include "ImmediateRenderer/Font.h"
#include "ImmediateRenderer/Math.h"

namespace Immediate::Gui
{
    Color WithAlpha(Color Base, float Opacity) noexcept;

    // lit from above
    Color Lighten(Color Base) noexcept;

    Color Darken(Color Base) noexcept;

    float MeasureText(Font& Typeface, std::string_view Text);

    // Ellipsizes to fit the width.
    std::string FitText(Font& Typeface, std::string_view Text, float Width);

    // Y offset that optically centers cap height in a row of the given height.
    float CenterText(const Font& Typeface, float Height) noexcept;

    // Corner the glyph should be drawn at so it sits centered on Middle.
    Vector2 PlaceIcon(Font& IconFont, char32_t Icon, Vector2 Middle);
} // namespace Immediate::Gui