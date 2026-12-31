#include "ImmediateRenderer/GUI/Popups.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "ImmediateRenderer/GUI/Shapes.h"
#include "ImmediateRenderer/GUI/Strings.h"
#include "ImmediateRenderer/GUI/Widgets.h"

namespace Immediate::Gui
{
    namespace
    {
        // all 0 to 1
        Color FromHsv(float Hue, float Saturation, float Brightness, std::uint8_t Alpha = 255) noexcept
        {
            const auto Channel = [=](float Offset) {
                const float Turn = std::fmod(Offset + Hue * 6.f, 6.f);
                const float Amount = std::clamp(std::min(Turn, 4.f - Turn), 0.f, 1.f);
                return static_cast<std::uint8_t>(std::round((Brightness - Brightness * Saturation * Amount) * 255.f));
            };
            return {Channel(5.f), Channel(3.f), Channel(1.f), Alpha};
        }

        void ToHsv(Color Source, float& Hue, float& Saturation, float& Brightness) noexcept
        {
            const float Red = Source.R / 255.f;
            const float Green = Source.G / 255.f;
            const float Blue = Source.B / 255.f;
            const float High = std::max({Red, Green, Blue});
            const float Range = High - std::min({Red, Green, Blue});

            Brightness = High;
            Saturation = High > 0.f ? Range / High : 0.f;
            if (Range <= 0.f)
                return; // grey, keep the old hue

            float Sector = 0.f;
            if (High == Red)
                Sector = (Green - Blue) / Range;
            else if (High == Green)
                Sector = (Blue - Red) / Range + 2.f;
            else
                Sector = (Red - Green) / Range + 4.f;
            Hue = std::fmod(Sector / 6.f + 1.f, 1.f);
        }
    } // namespace

    namespace
    {
        constexpr float CardHeaderHeight = 26.f;
        constexpr float MenuGap = 3.f;

        float GetRounding(const Style& Theme, PopupLook Look) noexcept
        {
            switch (Look)
            {
            case PopupLook::Attached: return Theme.FrameRounding;
            case PopupLook::Card: return Theme.ChildRounding;
            default: return Theme.PopupRounding;
            }
        }

        Color GetPopupColor(const Style& Theme, PopupLook Look) noexcept
        {
            switch (Look)
            {
            case PopupLook::Attached: return Theme.FrameBackground;
            case PopupLook::Card: return Theme.GroupBackground;
            default: return Theme.PopupBackground;
            }
        }

        Color GetPopupEdge(const Style& Theme, PopupLook Look) noexcept
        {
            switch (Look)
            {
            case PopupLook::Attached: return Theme.ControlBorder; // matches the box it joins
            case PopupLook::Card: return Theme.ControlBorder;
            default: return Theme.InnerBorder;
            }
        }
    } // namespace

    Popup::Popup(Surface& Host, const void* Owner, PopupLook Look, std::string Title)
        : Host(Host),
          Owner(Owner),
          Look(Look),
          Heading(std::move(Title))
    {
    }

    float Popup::GetHeaderHeight() const noexcept
    {
        return Look == PopupLook::Card ? CardHeaderHeight + 1.f : 0.f;
    }

    Rect Popup::GetBounds() const noexcept
    {
        if (IsClosing())
            return {};
        return Rect::FromPositionSize(Host.GetPopupLayerOrigin() + Position, Size);
    }

    void Popup::Open(const Rect& Opener, Vector2 PopupSize)
    {
        Anchor = Opener.Offset(-Host.GetPopupLayerOrigin());
        Size = PopupSize;
        Reveal.Target = 1.f;
        Locate();
    }

    void Popup::Resize(Vector2 PopupSize)
    {
        if (PopupSize == Size)
            return;
        Size = PopupSize;
        Locate();
    }

    void Popup::Locate()
    {
        const Vector2 Origin = Host.GetPopupLayerOrigin();
        const Rect Area = Host.GetPopupArea().Offset(-Origin);

        // overlap the box border so they look like one
        const float Gap = Look == PopupLook::Attached ? -1.f : MenuGap;
        const float Below = Anchor.Y + Anchor.Height + Gap;
        Above = Below + Size.Y > Area.Y + Area.Height && Anchor.Y - Gap - Size.Y >= Area.Y;

        const float Left = std::clamp(Anchor.X, Area.X, std::max(Area.X, Area.X + Area.Width - Size.X));
        const float Top =
            Above ? Anchor.Y - Gap - Size.Y : std::max(Area.Y, std::min(Below, Area.Y + Area.Height - Size.Y));
        Position = {std::round(Left), std::round(Look == PopupLook::Attached && !Above ? Below : Top)};
    }

    bool Popup::Animate(float Fraction)
    {
        const bool Revealing = Reveal.Step(Fraction);
        return AnimateContent(Fraction) || Revealing;
    }

    Vector2 Popup::ContentOrigin() const
    {
        const float Height = std::round(Size.Y * Reveal.Value);
        const float Hidden = Size.Y - Height;
        Vector2 Origin = Host.GetPopupLayerOrigin() + Position + Vector2{0.f, Above ? Hidden : 0.f};
        if (Above && Look != PopupLook::Card)
            Origin.Y -= Hidden;
        return Origin;
    }

    void Popup::Draw(DrawList& List, Vector2 LayerOrigin)
    {
        const Style& Theme = Host.GetStyle();
        const float Height = std::round(Size.Y * Reveal.Value);
        if (Height <= 0.f)
            return;
        const float Hidden = Size.Y - Height;

        const Vector2 TopLeft{LayerOrigin.X + Position.X, LayerOrigin.Y + Position.Y + (Above ? Hidden : 0.f)};
        List.PushClip(Rect::FromPositionSize(TopLeft, {Size.X, Height}));

        const CornerFlags Corners = Look == PopupLook::Attached ? (Above ? CornerFlags::Top : CornerFlags::Bottom)
                                                                : CornerFlags::All;
        const Rect Background = Rect::FromPositionSize(TopLeft, {Size.X, Height});
        DrawRectangle(List, Background, GetPopupColor(Theme, Look), GetRounding(Theme, Look), Corners);

        if (Look == PopupLook::Card)
        {
            const float Rounding = Theme.ChildRounding;
            const float Under = Height - CardHeaderHeight;
            DrawGradient(List,
                         Rect::FromPositionSize(TopLeft, {Size.X, std::clamp(Height, 0.f, CardHeaderHeight)}),
                         Theme.HeaderTop, Theme.ChromeBackground, GradientDirection::Vertical, Rounding,
                         Under < Rounding ? CornerFlags::All : CornerFlags::Top);
            DrawRectangle(List,
                          Rect::FromPositionSize(TopLeft + Vector2{0.f, CardHeaderHeight}, {Size.X, 1.f}),
                          WithAlpha(Theme.Accent, std::clamp((Under - Rounding) / Rounding, 0.f, 1.f)));
            List.AddText(Host.GetFonts().Heading,
                         TopLeft + Vector2{11.f, CenterText(Host.GetFonts().Heading, CardHeaderHeight)}, Heading,
                         Theme.TextPrimary);
        }

        DrawStroke(List, Background, GetPopupEdge(Theme, Look), StrokePosition::Inner, 0.f, 1.f,
                   GetRounding(Theme, Look), Corners);

        // content: square on the joined side for attached lists
        const Vector2 Content = TopLeft + Vector2{0.f, Above && Look != PopupLook::Card ? -Hidden : 0.f};
        DrawContent(List, Content);

        List.PopClip();
    }

    namespace
    {
        constexpr float OptionHeight = 19.f;
        constexpr float OptionPadding = 4.f;
        constexpr std::size_t VisibleOptions = 8;
    } // namespace

    OptionsPopup::OptionsPopup(Surface& Host, const void* Owner, const Rect& Anchor,
                               const std::vector<std::string>& Options, const std::vector<bool>& Chosen,
                               bool Multiple, PopupLook Look, PickHandler Picked)
        : Popup(Host, Owner, Look),
          Picked(std::move(Picked)),
          Multiple(Multiple),
          Width(Anchor.Width)
    {
        const Style& Theme = Host.GetStyle();
        Font& Typeface = Host.GetFonts().Text;

        // a joined list keeps the box width, long names get cut
        if (Look != PopupLook::Attached)
        {
            for (const std::string& Option : Options)
                Width = std::max(Width, MeasureText(Typeface, Option) + TextPadding * 3.f);
        }
        Width = std::ceil(Width);

        Rows.reserve(Options.size());
        for (std::size_t Index = 0; Index < Options.size(); ++Index)
        {
            Row& Added = Rows.emplace_back();
            Added.Name = FitText(Typeface, Options[Index], Width - TextPadding * 2.f);
            Added.Chosen.Reset(Index < Chosen.size() && Chosen[Index] ? 1.f : 0.f);
        }

        const std::size_t Visible = std::clamp<std::size_t>(Options.size(), 1, VisibleOptions);
        // rows run edge to edge inside the border
        const bool Joined = Look == PopupLook::Attached;
        Padding = Joined ? 1.f : OptionPadding;
        Corner = Joined ? std::max(0.f, Theme.FrameRounding - 1.f) : 0.f;
        ViewHeight = static_cast<float>(Visible) * OptionHeight + Padding * 2.f;
        Open(Anchor, {Width, ViewHeight});
    }

    void OptionsPopup::HandleMouse(Pointer& Mouse)
    {
        const Rect Bounds = GetBounds();
        const bool Over = Mouse.IsOver(Bounds);

        for (std::size_t Index = 0; Index < Rows.size(); ++Index)
        {
            const float Top = Bounds.Y + Padding - std::round(Scroll.Value) + static_cast<float>(Index) * OptionHeight;
            const bool Hovered = Over && Mouse.Position.Y >= Top && Mouse.Position.Y < Top + OptionHeight;
            Rows[Index].Hover.Target = Hovered ? 1.f : 0.f;

            if (Hovered && Mouse.Pressed)
            {
                Mouse.Pressed = false;
                if (Multiple)
                    Rows[Index].Chosen.Target = Rows[Index].Chosen.Target > 0.f ? 0.f : 1.f;
                if (Picked)
                    Picked(Index);
                if (!Multiple)
                    Close();
            }
        }

        if (!Over)
            return;
        const float Longest =
            std::max(0.f, static_cast<float>(Rows.size()) * OptionHeight + Padding * 2.f - ViewHeight);
        Scroll.Target = std::clamp(Scroll.Target - Mouse.Scroll * OptionHeight * 2.f, 0.f, Longest);
        Mouse.Scroll = 0.f;
        Mouse.Pressed = false; // don't click through
    }

    bool OptionsPopup::AnimateContent(float Fraction)
    {
        bool Moving = Scroll.Step(Fraction);
        for (Row& Each : Rows)
        {
            const bool Hovering = Each.Hover.Step(Fraction);
            const bool Choosing = Each.Chosen.Step(Fraction);
            Moving |= Hovering || Choosing;
        }
        return Moving;
    }

    void OptionsPopup::DrawContent(DrawList& List, Vector2 Origin)
    {
        const Style& Theme = Host.GetStyle();
        Font& Typeface = Host.GetFonts().Text;
        float Top = Padding - std::round(Scroll.Value);

        for (const Row& Each : Rows)
        {
            const float Lit = std::max(Each.Chosen.Value, Each.Hover.Value * HoverStrength);
            // round the rows at the open end
            const bool AtBottom = !IsAbove() && Top + OptionHeight >= ViewHeight - Padding - 0.5f;
            const bool AtTop = IsAbove() && Top <= Padding + 0.5f;
            const CornerFlags Rounded = AtBottom ? CornerFlags::Bottom : AtTop ? CornerFlags::Top : CornerFlags::None;

            DrawGradient(List,
                         Rect::FromPositionSize(Origin + Vector2{1.f, Top}, {Width - 2.f, OptionHeight}),
                         WithAlpha(Theme.Accent, Lit * SelectionOpacity), WithAlpha(Theme.Accent, 0.f),
                         GradientDirection::Horizontal, Corner, Rounded);
            DrawRectangle(List, Rect::FromPositionSize(Origin + Vector2{1.f, Top},
                                                       {SelectionMarkerWidth, OptionHeight}),
                          WithAlpha(Theme.Accent, Lit), Corner, Rounded);
            List.AddText(Typeface, Origin + Vector2{TextPadding, Top + CenterText(Typeface, OptionHeight)}, Each.Name,
                         Theme.TextSecondary.Lerp(Theme.TextPrimary, Each.Hover.Value)
                             .Lerp(Theme.Accent, Each.Chosen.Value));
            Top += OptionHeight;
        }
    }

    namespace
    {
        constexpr float PickerPadding = 8.f;
        constexpr Vector2 SquareSize{156.f, 116.f};
        constexpr float StripHeight = 10.f;
        constexpr float HueTop = PickerPadding + SquareSize.Y + PickerPadding;
        constexpr float OpacityTop = HueTop + StripHeight + PickerPadding;
        constexpr float CodeTop = OpacityTop + StripHeight + 4.f;
        constexpr Vector2 PickerSize{SquareSize.X + PickerPadding * 2.f, CodeTop + 20.f};
        constexpr float CheckerSize = 5.f;
    } // namespace

    ColorPopup::ColorPopup(Surface& Host, const void* Owner, const Rect& Anchor, std::string Title, Color Initial,
                           ChangeHandler Changed)
        : Popup(Host, Owner, PopupLook::Card, std::move(Title)),
          Changed(std::move(Changed)),
          Alpha(Initial.A)
    {
        ToHsv(Initial, Hue, Saturation, Brightness);
        Open(Anchor, {PickerSize.X, PickerSize.Y + GetHeaderHeight()});
    }

    Color ColorPopup::GetColor() const noexcept
    {
        return FromHsv(Hue, Saturation, Brightness, Alpha);
    }

    void ColorPopup::DrawContent(DrawList& List, Vector2 Origin)
    {
        const Color Chosen = GetColor();
        const float Opacity = Alpha / 255.f;
        const Vector2 Base = Origin + Vector2{0.f, GetHeaderHeight()};

        // tone square: white to the hue, then black over it
        const Rect Square = Rect::FromPositionSize(Base + Vector2{PickerPadding, PickerPadding}, SquareSize);
        DrawGradient(List, Square, {255, 255, 255}, FromHsv(Hue, 1.f, 1.f), GradientDirection::Horizontal);
        DrawGradient(List, Square, {0, 0, 0, 0}, {0, 0, 0}, GradientDirection::Vertical);

        // hue spectrum
        const float Segment = SquareSize.X / 6.f;
        for (int Index = 0; Index < 6; ++Index)
        {
            DrawGradient(List,
                         Rect::FromPositionSize(Base + Vector2{PickerPadding + Segment * static_cast<float>(Index),
                                                               HueTop},
                                                {Segment, StripHeight}),
                         FromHsv(static_cast<float>(Index) / 6.f, 1.f, 1.f),
                         FromHsv(static_cast<float>(Index + 1) / 6.f, 1.f, 1.f), GradientDirection::Horizontal);
        }

        // checkerboard behind the alpha strip
        DrawRectangle(List,
                      Rect::FromPositionSize(Base + Vector2{PickerPadding, OpacityTop},
                                             {SquareSize.X, StripHeight}),
                      {70, 70, 74});
        const int Columns = static_cast<int>(std::ceil(SquareSize.X / CheckerSize));
        for (int Column = 0; Column < Columns; ++Column)
        {
            const float Left = static_cast<float>(Column) * CheckerSize;
            DrawRectangle(List,
                          Rect::FromPositionSize(Base + Vector2{PickerPadding + Left,
                                                                OpacityTop + (Column % 2 == 0 ? 0.f : CheckerSize)},
                                                 {std::min(CheckerSize, SquareSize.X - Left), CheckerSize}),
                          {130, 130, 136});
        }

        // fade to the chosen color, then the markers
        DrawGradient(List,
                     Rect::FromPositionSize(Base + Vector2{PickerPadding, OpacityTop},
                                            {SquareSize.X, StripHeight}),
                     WithAlpha(Chosen, 0.f), WithAlpha(Chosen, 1.f), GradientDirection::Horizontal);

        const Vector2 Spot{PickerPadding + Saturation * SquareSize.X, PickerPadding + (1.f - Brightness) * SquareSize.Y};
        DrawCircle(List, Base + Spot, 5.f, {255, 255, 255}, 32, true);
        DrawCircle(List, Base + Spot, 3.5f, WithAlpha(Chosen, 1.f), 32, true);

        DrawRectangle(List,
                      Rect::FromPositionSize(Base + Vector2{std::round(PickerPadding + Hue * SquareSize.X) - 2.f,
                                                            HueTop - 2.f},
                                             {4.f, StripHeight + 4.f}),
                      {255, 255, 255}, 1.f);
        DrawRectangle(List,
                      Rect::FromPositionSize(
                          Base + Vector2{std::round(PickerPadding + Opacity * SquareSize.X) - 2.f, OpacityTop - 2.f},
                          {4.f, StripHeight + 4.f}),
                      {255, 255, 255}, 1.f);

        const std::string Code = std::format("#{:02X}{:02X}{:02X}   {}%", Chosen.R, Chosen.G, Chosen.B,
                                             static_cast<int>(std::round(Opacity * 100.f)));
        List.AddText(Host.GetFonts().Text, Base + Vector2{PickerPadding, CodeTop}, Code,
                     Host.GetStyle().TextSecondary);
    }

    void ColorPopup::HandleMouse(Pointer& Mouse)
    {
        const Rect Bounds = GetBounds();
        const Vector2 Local = Mouse.Position - Bounds.GetPosition() - Vector2{0.f, GetHeaderHeight()};

        if (!Mouse.Held)
            Dragging = Part::None;

        if (Mouse.Pressed && Mouse.IsOver(Bounds))
        {
            const Rect Square{PickerPadding, PickerPadding, SquareSize.X, SquareSize.Y};
            const Rect HueStrip{PickerPadding, HueTop - 3.f, SquareSize.X, StripHeight + 6.f};
            const Rect OpacityStrip{PickerPadding, OpacityTop - 3.f, SquareSize.X, StripHeight + 6.f};
            if (Square.Contains(Local))
                Dragging = Part::Square;
            else if (HueStrip.Contains(Local))
                Dragging = Part::Hue;
            else if (OpacityStrip.Contains(Local))
                Dragging = Part::Opacity;
            Mouse.Pressed = false;
        }
        else if (Mouse.IsOver(Bounds))
        {
            Mouse.Pressed = false; // the header eats clicks too
        }

        if (Dragging == Part::None)
            return;

        const Color Before = GetColor();
        const float Across = std::clamp((Local.X - PickerPadding) / SquareSize.X, 0.f, 1.f);
        if (Dragging == Part::Square)
        {
            Saturation = Across;
            Brightness = 1.f - std::clamp((Local.Y - PickerPadding) / SquareSize.Y, 0.f, 1.f);
        }
        else if (Dragging == Part::Hue)
        {
            Hue = std::min(Across, 0.999f);
        }
        else
        {
            Alpha = static_cast<std::uint8_t>(std::round(Across * 255.f));
        }

        if (Changed && GetColor() != Before)
            Changed(GetColor());
    }

    namespace
    {
        constexpr float SettingsWidth = 210.f;
        constexpr float SettingsSide = 11.f;
        constexpr float SettingsPadding = 9.f;
    } // namespace

    SettingsPopup::SettingsPopup(Surface& Host, const void* Owner, std::string Title)
        : Popup(Host, Owner, PopupLook::Card, std::move(Title)),
          Items(std::make_unique<ElementList>(Host))
    {
    }

    SettingsPopup::~SettingsPopup() = default;

    Vector2 SettingsPopup::Arrange()
    {
        ArrangedRevision = Host.GetLayoutRevision();
        const float Top = GetHeaderHeight() + SettingsPadding;
        Items->SetOrigin({SettingsSide, Top});
        const float Height = Items->ArrangeElements(SettingsWidth - SettingsSide * 2.f);
        return {SettingsWidth, Top + Height + SettingsPadding};
    }

    void SettingsPopup::Show(const Rect& Opener)
    {
        Open(Opener, Arrange());
        Arrange(); // again now that it has a position
    }

    void SettingsPopup::HandleMouse(Pointer& Mouse)
    {
        const bool Over = Mouse.IsOver(GetBounds());
        Items->HandleElements(Mouse, ContentOrigin());
        if (Over)
        {
            // eat whatever the elements didn't use
            Mouse.Pressed = false;
            Mouse.SecondaryPressed = false;
            Mouse.Scroll = 0.f;
        }
    }

    bool SettingsPopup::AnimateContent(float Fraction)
    {
        if (IsFinished())
            return false;
        if (ArrangedRevision != Host.GetLayoutRevision())
            Resize(Arrange());
        return Items->AnimateElements(Fraction);
    }

    void SettingsPopup::DrawContent(DrawList& List, Vector2 Origin)
    {
        Items->SetOrigin({SettingsSide, GetHeaderHeight() + SettingsPadding});
        Items->DrawElements(List, Origin);
    }
} // namespace Immediate::Gui