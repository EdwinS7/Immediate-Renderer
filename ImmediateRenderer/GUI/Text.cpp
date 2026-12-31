#include "ImmediateRenderer/GUI/Text.h"

#include <cmath>

#include "ImmediateRenderer/GUI/Strings.h"

namespace Immediate::Gui
{
    Color WithAlpha(Color Base, float Opacity) noexcept
    {
        Base.A = static_cast<std::uint8_t>(std::lround(std::clamp(Opacity, 0.f, 1.f) * 255.f));
        return Base;
    }

    // lit from above
    Color Lighten(Color Base) noexcept
    {
        return Base.Lerp({255, 255, 255, Base.A}, 0.18f);
    }

    Color Darken(Color Base) noexcept
    {
        return Base.Lerp({0, 0, 0, Base.A}, 0.14f);
    }

    float MeasureText(Font& Typeface, std::string_view Text)
    {
        float Width = 0.f;
        std::size_t Offset = 0;
        for (char32_t Codepoint = Strings::DecodeNextUtf8(Text, Offset); Codepoint != Strings::InvalidCodepoint;
             Codepoint = Strings::DecodeNextUtf8(Text, Offset))
        {
            if (const Glyph* Symbol = Typeface.GetGlyph(Codepoint))
                Width += Symbol->Advance;
        }
        return Width;
    }

    std::string FitText(Font& Typeface, std::string_view Text, float Width)
    {
        if (MeasureText(Typeface, Text) <= Width)
            return std::string(Text);

        std::u32string Codepoints;
        std::size_t Offset = 0;
        for (char32_t Codepoint = Strings::DecodeNextUtf8(Text, Offset); Codepoint != Strings::InvalidCodepoint;
             Codepoint = Strings::DecodeNextUtf8(Text, Offset))
        {
            Codepoints.push_back(Codepoint);
        }

        const float Room = Width - MeasureText(Typeface, "...");
        float Used = 0.f;
        std::string Result;
        for (const char32_t Codepoint : Codepoints)
        {
            const Glyph* Symbol = Typeface.GetGlyph(Codepoint);
            Used += Symbol ? Symbol->Advance : 0.f;
            if (Used > Room)
                break;
            Result += Strings::EncodeUtf8(Codepoint);
        }
        Result += "...";
        return Result;
    }

    float CenterText(const Font& Typeface, float Height) noexcept
    {
        const float Above = Typeface.GetAscender() - Typeface.GetCapHeight();
        return std::floor((Height - Typeface.GetCapHeight()) * 0.5f) - Above;
    }

    Vector2 PlaceIcon(Font& IconFont, char32_t Icon, Vector2 Middle)
    {
        const Glyph* Symbol = IconFont.GetGlyph(Icon);
        if (!Symbol)
            return Middle;

        const Vector2 Offset{Symbol->Bearing.X, IconFont.GetAscender() - Symbol->Bearing.Y};
        const Vector2 Corner = Middle - Offset - Symbol->Size * 0.5f;
        return {std::round(Corner.X), std::round(Corner.Y)};
    }
} // namespace Immediate::Gui