#include "ImmediateRenderer/GUI/Panels.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <ranges>

#include "ImmediateRenderer/GUI/Input.h"
#include "ImmediateRenderer/GUI/Shapes.h"
#include "ImmediateRenderer/GUI/Strings.h"

namespace Immediate::Gui
{
    namespace
    {
        constexpr float PanelHeaderHeight = 28.f;
        constexpr float PanelPadding = 9.f;
        constexpr float PanelMargin = 11.f;
    } // namespace

    Panel::Panel(Surface& Host, std::string Title)
        : Host(Host),
          Title(std::move(Title))
    {
    }

    ElementList& Panel::AddSettings()
    {
        if (!Cog)
        {
            Cog = std::make_unique<SettingsCog>(Host, Title);
            Host.InvalidateLayout();
        }
        return Cog->GetItems();
    }

    void Panel::HandleSettings(Pointer& Mouse)
    {
        if (Cog)
            Cog->HandleMouse(Mouse, ScreenPosition);
    }

    void Panel::UpdateSettings()
    {
        if (Cog)
            Cog->Update();
    }

    float Panel::Resize(float Width)
    {
        const float Full = LayoutBody(Width - PanelMargin * 2.f);
        const float Shown = std::round((Full + 1.f) * Unfolded.Value);
        const float Height = PanelHeaderHeight + Shown;
        Extent = {Width, Height};

        if (Cog) // left of the chevron
            Cog->SetPosition({Width - PanelMargin - 14.f - Cog->GetWidth(), PanelHeaderHeight * 0.5f});
        return Height;
    }

    void Panel::SetCollapsed(bool Collapsed)
    {
        Unfolded.Target = Collapsed ? 0.f : 1.f;
        Host.InvalidateLayout();
    }

    bool Panel::AnimateHeader(float Fraction)
    {
        const bool Folding = Unfolded.Step(Fraction);
        const bool Lighting = HeaderHover.Step(Fraction);
        if (Folding)
            Host.InvalidateLayout();
        const bool Turning = Cog && Cog->Animate(Fraction);
        return Folding || Lighting || Turning;
    }

    Rect Panel::GetBounds() const noexcept
    {
        return Rect::FromPositionSize(ScreenPosition, Extent);
    }

    Rect Panel::GetHeaderArea() const noexcept
    {
        return Rect::FromPositionSize(ScreenPosition, {Extent.X, PanelHeaderHeight});
    }

    Vector2 Panel::GetBodyOrigin() const noexcept
    {
        return ScreenPosition + Vector2{PanelMargin, PanelHeaderHeight + 1.f};
    }

    Rect Panel::GetBodyArea(const Rect& Local) const noexcept
    {
        return Local.Offset(GetBodyOrigin());
    }

    void Panel::Draw(DrawList& List)
    {
        const Style& Theme = Host.GetStyle();
        const float Rounding = Theme.ChildRounding;
        const float Shown = std::round((Extent.Y - PanelHeaderHeight + 1.f) * Unfolded.Value);
        const bool Folding = Unfolded.Value < 1.f;

        const Rect Background = Rect::FromPositionSize(ScreenPosition, Extent);
        DrawRectangle(List, Background, Theme.GroupBackground, Rounding);
        DrawGradient(List, Rect::FromPositionSize(ScreenPosition, {Extent.X, PanelHeaderHeight}), Theme.HeaderTop,
                     Theme.ChromeBackground, GradientDirection::Vertical, Rounding,
                     Shown < Rounding ? CornerFlags::All : CornerFlags::Top);

        // fade the line before the corners reach it
        const float Opacity = Folding ? std::clamp((Shown - Rounding * 1.5f) / (Rounding * 2.f), 0.f, 1.f) : 1.f;
        DrawRectangle(List, Rect::FromPositionSize(ScreenPosition + Vector2{0.f, PanelHeaderHeight},
                                                   {Extent.X, 1.f}),
                      WithAlpha(Theme.Accent, Opacity));

        DrawStroke(List, Background, Lifted_ ? Theme.Accent : Theme.ControlBorder, StrokePosition::Inner, 0.f,
                   Theme.WindowStrokeThickness, Rounding);

        List.AddText(Host.GetFonts().Heading,
                     ScreenPosition + Vector2{PanelMargin,
                                              CenterText(Host.GetFonts().Heading, PanelHeaderHeight)},
                     Title, Theme.TextPrimary);

        // chevrons
        const Vector2 Middle{ScreenPosition.X + Extent.X - PanelMargin - 4.f,
                             ScreenPosition.Y + PanelHeaderHeight * 0.5f};
        const Color Tint = Theme.TextDisabled.Lerp(Theme.TextPrimary, HeaderHover.Value);
        List.AddText(Host.GetFonts().Glyphs,
                     PlaceIcon(Host.GetFonts().Glyphs, Icons::ChevronDown, Middle),
                     Strings::EncodeUtf8(Icons::ChevronDown), WithAlpha(Tint, Unfolded.Value));
        List.AddText(Host.GetFonts().Glyphs,
                     PlaceIcon(Host.GetFonts().Glyphs, Icons::ChevronRight, Middle),
                     Strings::EncodeUtf8(Icons::ChevronRight), WithAlpha(Tint, 1.f - Unfolded.Value));

        if (Cog)
            Cog->Draw(List, ScreenPosition);

        // the body, kept out of the rounded corners while folding
        const float FoldHeight = Folding ? std::max(0.f, Extent.Y - Rounding) : Extent.Y;
        List.PushClip(Rect::FromPositionSize(ScreenPosition, {Extent.X, FoldHeight}));
        DrawBody(List, GetBodyOrigin());
        List.PopClip();
    }

    Group::Group(Surface& Host, std::string Title)
        : Panel(Host, std::move(Title)),
          ElementList(Host)
    {
    }

    ElementList& Group::AddTab(std::string Name)
    {
        Tab& Added = Tabs.emplace_back();
        Added.Name = std::move(Name);
        Added.Content = std::make_unique<ElementList>(Host);

        const bool First = Tabs.size() == 1;
        Added.Chosen.Reset(First ? 1.f : 0.f);
        Added.Content->SetShown(First);
        Host.InvalidateLayout();
        return *Added.Content;
    }

    void Group::SetActiveTab(std::size_t Index)
    {
        if (Index >= Tabs.size() || Index == ActiveTab)
            return;

        ActiveTab = Index;
        Slot.Target = static_cast<float>(Index);
        for (std::size_t Each = 0; Each < Tabs.size(); ++Each)
        {
            Tabs[Each].Chosen.Target = Each == Index ? 1.f : 0.f;
            Tabs[Each].Content->SetShown(Each == Index);
        }
        Entrance.Value = 1.f;
        Entrance.Target = 0.f;
        Host.CloseAllPopups();
        Host.InvalidateLayout();
    }

    float Group::LayoutBody(float Width)
    {
        const float OwnHeight = ArrangeElements(Width);
        SetOrigin({0.f, PanelPadding});
        const float Bottom = PanelPadding + OwnHeight;
        if (Tabs.empty())
            return Bottom + PanelPadding;

        // full width, right under the header if the group has nothing above the tabs
        constexpr float StripHeight = 23.f;
        StripTop = IsEmpty() ? 0.f : Bottom + PanelPadding;
        StripWidth = Width + PanelMargin * 2.f;

        float ActiveHeight = 0.f;
        for (std::size_t Index = 0; Index < Tabs.size(); ++Index)
        {
            const float Tall = Tabs[Index].Content->ArrangeElements(Width);
            if (Index == ActiveTab)
                ActiveHeight = Tall;
        }
        if (Height.Target == 0.f && Height.Value == 0.f)
            Height.Reset(ActiveHeight); // no growing in the first time
        Height.Target = ActiveHeight;

        return StripTop + StripHeight + 1.f + PanelPadding + std::round(Height.Value) + PanelPadding;
    }

    void Group::DrawBody(DrawList& List, Vector2 BodyOrigin)
    {
        const Style& Theme = Host.GetStyle();
        if (Tabs.empty())
        {
            DrawElements(List, BodyOrigin);
            return;
        }

        constexpr float StripHeight = 23.f;
        const float TabWidth = StripWidth / static_cast<float>(Tabs.size());

        DrawElements(List, BodyOrigin);

        // the strip under the elements
        DrawRectangle(List, Rect::FromPositionSize(BodyOrigin + Vector2{-PanelMargin, StripTop},
                                                   {StripWidth, StripHeight}),
                      Theme.FrameBackground);
        DrawRectangle(List,
                      Rect::FromPositionSize(
                          BodyOrigin + Vector2{std::round(TabWidth * Slot.Value) - PanelMargin, StripTop},
                          {std::round(TabWidth), StripHeight}),
                      Theme.FrameBackground.Lerp({0, 0, 0}, 0.28f));
        DrawRectangle(List, Rect::FromPositionSize(BodyOrigin + Vector2{-PanelMargin, StripTop + StripHeight},
                                                   {StripWidth, 1.f}),
                      Theme.ControlBorder);
        for (std::size_t Index = 1; Index < Tabs.size(); ++Index)
        {
            const float Left = std::round(TabWidth * static_cast<float>(Index)) - PanelMargin;
            DrawRectangle(List, Rect::FromPositionSize(BodyOrigin + Vector2{Left, StripTop}, {1.f, StripHeight}),
                          Theme.ControlBorder);
        }

        const float TextTop = StripTop + CenterText(Host.GetFonts().Text, StripHeight);
        for (std::size_t Index = 0; Index < Tabs.size(); ++Index)
        {
            const Tab& Each = Tabs[Index];
            const float NameWidth = MeasureText(Host.GetFonts().Text, Each.Name);
            const float Middle = TabWidth * (static_cast<float>(Index) + 0.5f) - PanelMargin;
            List.AddText(Host.GetFonts().Text,
                         BodyOrigin + Vector2{std::round(Middle - NameWidth * 0.5f), TextTop}, Each.Name,
                         Theme.TextDisabled.Lerp(Theme.TextSecondary, Each.Hover.Value)
                             .Lerp(Theme.Accent, Each.Chosen.Value));
        }

        const float Below = StripTop + StripHeight + 1.f + PanelPadding;
        Tabs[ActiveTab].Content->SetOrigin({0.f, Below + std::round(Entrance.Value * 8.f)});
        Tabs[ActiveTab].Content->DrawElements(List, BodyOrigin);
    }

    void Group::HandleMouse(Pointer& Mouse)
    {
        const Vector2 BodyOrigin = GetBodyOrigin();
        HandleElements(Mouse, BodyOrigin);
        if (Tabs.empty())
            return;

        constexpr float StripHeight = 23.f;
        const float TabWidth = StripWidth / static_cast<float>(Tabs.size());
        for (std::size_t Index = 0; Index < Tabs.size(); ++Index)
        {
            const bool Over = Mouse.IsOver(
                GetBodyArea({TabWidth * static_cast<float>(Index) - PanelMargin, StripTop, TabWidth, StripHeight}));
            Tabs[Index].Hover.Target = Over ? 1.f : 0.f;
            if (Over && Mouse.Pressed)
            {
                Mouse.Pressed = false;
                SetActiveTab(Index);
            }
        }
        const float Below = StripTop + StripHeight + 1.f + PanelPadding;
        Tabs[ActiveTab].Content->SetOrigin({0.f, Below + std::round(Entrance.Value * 8.f)});
        Tabs[ActiveTab].Content->HandleElements(Mouse, BodyOrigin);
    }

    void Group::Update()
    {
        UpdateElements();
        for (const Tab& Each : Tabs)
            Each.Content->UpdateElements();
    }

    bool Group::Animate(float Fraction)
    {
        bool Moving = AnimateElements(Fraction);
        if (Tabs.empty())
            return Moving;

        bool Restyle = Slot.Step(Fraction);
        Restyle |= Entrance.Step(Fraction);
        for (Tab& Each : Tabs)
        {
            const bool Hovering = Each.Hover.Step(Fraction);
            const bool Choosing = Each.Chosen.Step(Fraction);
            Restyle |= Hovering || Choosing;
            Moving |= Each.Content->AnimateElements(Fraction);
        }
        const bool Resizing = Height.Step(Fraction);
        if (Resizing)
            Host.InvalidateLayout();
        return Moving || Restyle || Resizing;
    }

    namespace
    {
        constexpr float LegendRowHeight = 16.f;
        constexpr float LegendGap = 12.f;
        constexpr float AxisTitleHeight = 16.f;
        constexpr float TipRowHeight = 15.f;
        constexpr std::size_t MaximumGridSteps = 8;

        // 12500 -> "12.5K"
        std::string FormatValue(float Value)
        {
            const float Magnitude = std::abs(Value);
            const float Scale = Magnitude >= 1.0e6f ? 1.0e6f : Magnitude >= 1.0e3f ? 1.0e3f : 1.f;
            const char* Suffix = Scale == 1.0e6f ? "M" : Scale == 1.0e3f ? "K" : "";

            std::string Number = std::format("{:.1f}", Value / Scale);
            if (Number.ends_with(".0"))
                Number.resize(Number.size() - 2);
            return Number + Suffix;
        }

        // next 1, 2, 2.5 or 5 x 10^n
        float RoundUp(float Value) noexcept
        {
            const float Power = std::pow(10.f, std::floor(std::log10(Value)));
            for (const float Step : {1.f, 2.f, 2.5f, 5.f})
            {
                if (Value <= Step * Power * 1.0001f)
                    return Step * Power;
            }
            return 10.f * Power;
        }
    } // namespace

    LineChart::LineChart(Surface& Host, std::string Title, std::vector<std::string> Categories,
                         std::vector<ChartSeries> Series, float PlotHeight)
        : Panel(Host, std::move(Title)),
          Categories(std::move(Categories)),
          PlotHeight(PlotHeight)
    {
        Lines.reserve(Series.size());
        for (std::size_t Index = 0; Index < Series.size(); ++Index)
        {
            Line& Added = Lines.emplace_back();
            Added.Data = std::move(Series[Index]);
            Added.Data.Values.resize(this->Categories.size());
            Added.Shown = Added.Data.Values;
            Added.Opacity.Reset(1.f);
            Added.NameWidth = MeasureText(Host.GetFonts().Text, Added.Data.Name);
        }
        UpdateRange(false);
        Growth.Target = 1.f;
    }

    void LineChart::SetAxisTitles(std::string Horizontal, std::string Vertical)
    {
        HorizontalTitle = std::move(Horizontal);
        VerticalTitle = std::move(Vertical);
        Host.InvalidateLayout();
    }

    void LineChart::SetValues(const std::vector<std::vector<float>>& Values, bool Animated)
    {
        for (std::size_t Index = 0; Index < std::min(Values.size(), Lines.size()); ++Index)
        {
            Lines[Index].Data.Values = Values[Index];
            Lines[Index].Data.Values.resize(Categories.size());
            if (!Animated)
                Lines[Index].Shown = Lines[Index].Data.Values;
        }
        UpdateRange(Animated);
        if (Hovered)
            ShowReadout();
    }

    void LineChart::SetSeriesShown(std::size_t Index, bool Shown)
    {
        if (Index >= Lines.size())
            return;
        Lines[Index].Opacity.Target = Shown ? 1.f : 0.f;
        UpdateRange(true);
    }

    void LineChart::OnShown()
    {
        Growth.Value = 0.f;
        Growth.Target = 1.f;
    }

    void LineChart::UpdateRange(bool Animated)
    {
        float Highest = 0.f;
        for (const Line& Each : Lines)
        {
            if (Each.Opacity.Target > 0.f)
            {
                for (const float Value : Each.Data.Values)
                    Highest = std::max(Highest, Value);
            }
        }
        if (Highest <= 0.f)
            Highest = 1.f;

        GridInterval = RoundUp(Highest / 4.f);
        const float Top = GridInterval * std::ceil(Highest / GridInterval - 0.001f);
        Ceiling.Target = std::max(Top, GridInterval);
        if (!Animated)
            Ceiling.Value = Ceiling.Target;
    }

    float LineChart::GetColumn(std::size_t Index) const noexcept
    {
        if (Categories.size() < 2)
            return Area.X + Area.Width * 0.5f;
        return Area.X + Area.Width * static_cast<float>(Index) / static_cast<float>(Categories.size() - 1);
    }

    float LineChart::LayoutBody(float Available)
    {
        Width = Available;
        Font& Typeface = Host.GetFonts().Text;

        // wrap the legend
        float Left = 0.f;
        float Top = PanelPadding - 2.f;
        for (Line& Each : Lines)
        {
            Each.LegendWidth = 13.f + Each.NameWidth;
            if (Left > 0.f && Left + Each.LegendWidth > Width)
            {
                Left = 0.f;
                Top += LegendRowHeight;
            }
            Each.LegendLeft = Left;
            Each.LegendTop = Top;
            Left += Each.LegendWidth + LegendGap;
        }
        Top += LegendRowHeight + 4.f;

        const bool HasVertical = !VerticalTitle.empty();
        if (HasVertical)
            Top += AxisTitleHeight;
        Top += 6.f;

        // room for the widest y label
        float Margin = 0.f;
        for (std::size_t Index = 0; Index < MaximumGridSteps; ++Index)
        {
            const float Value = GridInterval * static_cast<float>(Index);
            if (Value <= Ceiling.Target)
                Margin = std::max(Margin, MeasureText(Typeface, FormatValue(Value)));
        }
        Margin = std::ceil(Margin) + 8.f;

        const float EndMark = Categories.empty() ? 0.f
                                               : std::ceil(MeasureText(Typeface, Categories.back()) * 0.5f);
        Area = {Margin, Top, std::max(10.f, Width - Margin - EndMark), PlotHeight};
        (void)Top;

        float Bottom = Area.Y + Area.Height + 5.f + AxisTitleHeight;
        if (!HorizontalTitle.empty())
            Bottom += AxisTitleHeight;

        return Bottom + PanelPadding - 4.f;
    }

    void LineChart::ShowReadout()
    {
        const std::size_t Column = Hovered.value_or(0);
        const float X = std::round(GetColumn(Column));

        float Widest = MeasureText(Host.GetFonts().Text,
                                   Column < Categories.size() ? Categories[Column] : std::string());
        float Row = 8.f + TipRowHeight;

        for (std::size_t Index = 0; Index < Lines.size(); ++Index)
        {
            const Line& Each = Lines[Index];
            const bool Visible = Each.Opacity.Target > 0.f;
            const float Value = Column < Each.Data.Values.size() ? Each.Data.Values[Column] : 0.f;
            if (!Visible)
                continue;

            const std::string Tip = std::format("{}  {}", Each.Data.Name, FormatValue(Value));
            Widest = std::max(Widest, MeasureText(Host.GetFonts().Text, Tip) + 12.f);
            Row += TipRowHeight;
        }

        ReadoutSize = {std::ceil(Widest) + 18.f, Row + 5.f};

        // flip to whichever side has room
        const bool Flip = X + 10.f + ReadoutSize.X > Width;
        ReadoutGoal = {Flip ? X - 10.f - ReadoutSize.X : X + 10.f, Area.Y};
        if (Readout.Value <= 0.f)
            ReadoutAt = ReadoutGoal;
    }

    void LineChart::DrawBody(DrawList& List, Vector2 BodyOrigin)
    {
        const Style& Theme = Host.GetStyle();
        Font& Typeface = Host.GetFonts().Text;
        const float Top = std::max(Ceiling.Value, 1.0e-6f);
        const float Base = Area.Y + Area.Height;

        // legend
        for (std::size_t Index = 0; Index < Lines.size(); ++Index)
        {
            const Line& Each = Lines[Index];
            const Color Tint = Theme.Series[Index % Theme.Series.size()];
            const float Lit = 0.3f + 0.7f * Each.Opacity.Value;
            DrawCircle(List, BodyOrigin + Vector2{Each.LegendLeft + 4.f, Each.LegendTop + LegendRowHeight * 0.5f},
                       3.5f, WithAlpha(Tint, Lit), 16, true);
            List.AddText(Typeface, BodyOrigin + Vector2{Each.LegendLeft + 13.f,
                                                        Each.LegendTop + CenterText(Typeface, LegendRowHeight)},
                         Each.Data.Name, Theme.TextDisabled.Lerp(Theme.TextSecondary, Each.Opacity.Value));
        }

        // axis titles
        const float TitleTop = Area.Y - 6.f - (VerticalTitle.empty() ? 0.f : AxisTitleHeight);
        if (!VerticalTitle.empty())
            List.AddText(Typeface, BodyOrigin + Vector2{0.f, TitleTop}, VerticalTitle, Theme.TextDisabled);

        // grid
        for (std::size_t Index = 0; Index < MaximumGridSteps; ++Index)
        {
            const float Value = GridInterval * static_cast<float>(Index);
            const bool Inside = Value <= Top * 1.001f;
            if (!Inside)
                continue;
            const float Y = std::round(Base - Area.Height * Value / Top);
            DrawRectangle(List, Rect::FromPositionSize(BodyOrigin + Vector2{Area.X, Y}, {Area.Width, 1.f}),
                          Theme.GridLine);
            const std::string Caption = FormatValue(Value);
            const float CaptionWidth = MeasureText(Typeface, Caption);
            List.AddText(Typeface,
                         BodyOrigin + Vector2{std::round(Area.X - 8.f - CaptionWidth),
                                              Y + CenterText(Typeface, 1.f)},
                         Caption, Theme.TextDisabled);
        }

        // x marks, thinned so they don't overlap
        if (!Categories.empty())
        {
            float Widest = 0.f;
            for (const std::string& Category : Categories)
                Widest = std::max(Widest, MeasureText(Typeface, Category));
            const float Spacing = Categories.size() > 1
                                      ? Area.Width / static_cast<float>(Categories.size() - 1)
                                      : Area.Width;
            const auto Every =
                static_cast<std::size_t>(std::max(1.f, std::ceil((Widest + 10.f) / std::max(1.f, Spacing))));
            for (std::size_t Index = 0; Index < Categories.size(); ++Index)
            {
                if (Index % Every != 0)
                    continue;
                const float MarkWidth = MeasureText(Typeface, Categories[Index]);
                List.AddText(Typeface,
                             BodyOrigin +
                                 Vector2{std::round(GetColumn(Index) - MarkWidth * 0.5f),
                                         Area.Y + Area.Height + 5.f},
                             Categories[Index], Theme.TextDisabled);
            }
        }

        if (!HorizontalTitle.empty())
        {
            const float Bottom = Area.Y + Area.Height + 5.f + AxisTitleHeight;
            const float TitleWidth = MeasureText(Typeface, HorizontalTitle);
            List.AddText(Typeface,
                         BodyOrigin + Vector2{std::round(Area.X + (Area.Width - TitleWidth) * 0.5f), Bottom},
                         HorizontalTitle, Theme.TextDisabled);
        }

        // crosshair under the lines
        const float Alpha = Readout.Value;
        if (Hovered && Alpha > 0.f)
        {
            const float X = std::round(GetColumn(*Hovered));
            DrawRectangle(List, Rect::FromPositionSize(BodyOrigin + Vector2{X, Area.Y}, {1.f, Area.Height}),
                          WithAlpha(Theme.TextDisabled, Alpha * 0.7f));
        }

        // lines
        for (std::size_t Index = 0; Index < Lines.size(); ++Index)
        {
            const Line& Each = Lines[Index];
            const Color Tint = Theme.Series[Index % Theme.Series.size()];

            std::vector<Vector2> Points;
            Points.reserve(Each.Shown.size());
            for (std::size_t Column = 0; Column < Each.Shown.size(); ++Column)
            {
                const float Level = std::min(Each.Shown[Column] / Top, 1.f) * Growth.Value;
                Points.push_back({BodyOrigin.X + GetColumn(Column), BodyOrigin.Y + Base - Area.Height * Level});
            }
            DrawPolyline(List, Points, WithAlpha(Tint, Each.Opacity.Value), 1.6f);
        }

        // readout
        if (!Hovered || Alpha <= 0.f)
            return;

        const std::size_t Column = *Hovered;
        const float X = std::round(GetColumn(Column));

        for (std::size_t Index = 0; Index < Lines.size(); ++Index)
        {
            const Line& Each = Lines[Index];
            const Color Tint = Theme.Series[Index % Theme.Series.size()];
            const bool Visible = Each.Opacity.Target > 0.f;
            if (!Visible)
                continue;
            const float Level = Column < Each.Shown.size() ? std::min(Each.Shown[Column] / Top, 1.f) : 0.f;
            const Vector2 Spot{X, Base - Area.Height * Level * Growth.Value};

            DrawCircle(List, BodyOrigin + Spot, 5.f, WithAlpha(Theme.GroupBackground, Alpha), 16, true);
            DrawCircle(List, BodyOrigin + Spot, 3.5f, WithAlpha(Tint, Alpha), 16, true);
        }

        const Vector2 Tip = BodyOrigin + Vector2{std::round(ReadoutAt.X), std::round(ReadoutAt.Y)};
        const Rect TipBox = Rect::FromPositionSize(Tip, ReadoutSize);
        DrawRectangle(List, TipBox, WithAlpha(Theme.PopupBackground, Alpha * 0.96f), 4.f);
        DrawStroke(List, TipBox, WithAlpha(Theme.InnerBorder, Alpha), StrokePosition::Inner, 0.f, 1.f, 4.f);

        const std::string CategoryTitle = Column < Categories.size() ? Categories[Column] : std::string();
        List.AddText(Typeface, Tip + Vector2{8.f, 8.f + CenterText(Typeface, TipRowHeight) - 2.f}, CategoryTitle,
                     WithAlpha(Theme.TextPrimary, Alpha));
        float Row = 8.f + TipRowHeight;
        for (std::size_t Index = 0; Index < Lines.size(); ++Index)
        {
            const Line& Each = Lines[Index];
            const Color Tint = Theme.Series[Index % Theme.Series.size()];
            if (Each.Opacity.Target <= 0.f)
                continue;
            const float Value = Column < Each.Data.Values.size() ? Each.Data.Values[Column] : 0.f;
            DrawCircle(List, Tip + Vector2{12.f, Row + TipRowHeight * 0.5f}, 3.f, WithAlpha(Tint, Alpha), 16, true);
            const std::string TipValue = std::format("{}  {}", Each.Data.Name, FormatValue(Value));
            List.AddText(Typeface, Tip + Vector2{20.f, Row + CenterText(Typeface, TipRowHeight)}, TipValue,
                         WithAlpha(Theme.TextSecondary, Alpha));
            Row += TipRowHeight;
        }
    }

    void LineChart::HandleMouse(Pointer& Mouse)
    {
        for (std::size_t Index = 0; Index < Lines.size(); ++Index)
        {
            const Line& Each = Lines[Index];
            const Rect Entry{Each.LegendLeft, Each.LegendTop, Each.LegendWidth, LegendRowHeight};
            if (Mouse.Pressed && Mouse.IsOver(GetBodyArea(Entry)))
            {
                Mouse.Pressed = false;
                SetSeriesShown(Index, Lines[Index].Opacity.Target == 0.f);
                if (Hovered)
                    ShowReadout();
            }
        }

        const Rect Plotted = GetBodyArea(Area);
        const bool Over = !Categories.empty() && Mouse.IsOver(Plotted);
        Readout.Target = Over ? 1.f : 0.f;
        if (!Over)
            return;

        const float Across = std::clamp((Mouse.Position.X - Plotted.X) / std::max(1.f, Plotted.Width), 0.f, 1.f);
        const auto Column = static_cast<std::size_t>(std::round(Across * static_cast<float>(Categories.size() - 1)));
        if (Hovered != Column)
        {
            Hovered = Column;
            ShowReadout();
        }
    }

    bool LineChart::Animate(float Fraction)
    {
        bool Replot = Ceiling.Step(Fraction);
        Replot |= Growth.Step(Fraction * 0.45f); // slow enough to watch
        for (Line& Each : Lines)
        {
            Replot |= Each.Opacity.Step(Fraction);
            for (std::size_t Index = 0; Index < Each.Shown.size(); ++Index)
            {
                const float Goal = Each.Data.Values[Index];
                if (Each.Shown[Index] == Goal)
                    continue;
                Each.Shown[Index] += (Goal - Each.Shown[Index]) * Fraction;
                if (std::abs(Goal - Each.Shown[Index]) <= std::abs(Goal) * 0.001f + 0.001f)
                    Each.Shown[Index] = Goal;
                Replot = true;
            }
        }

        bool Moving = Readout.Step(Fraction);
        if (ReadoutAt != ReadoutGoal)
        {
            const Vector2 Next = ReadoutAt.Lerp(ReadoutGoal, Fraction);
            ReadoutAt = (ReadoutGoal - Next).LengthSquared() < 0.25f ? ReadoutGoal : Next;
            Moving = true;
        }
        if (Hovered && (Moving || Replot))
            ShowReadout();
        return Moving || Replot;
    }

    namespace
    {
        constexpr float PageGap = 12.f;
        constexpr float MinimumColumnWidth = 165.f;
        constexpr float ScrollStep = 48.f;
        constexpr float ThumbWidth = 4.f;
    } // namespace

    Page::Page(Surface& Host)
        : Host(Host)
    {
    }

    void Page::SetColumns(std::size_t Count)
    {
        Columns = std::max<std::size_t>(1, Count);
        Host.InvalidateLayout();
    }

    Group& Page::AddGroup(std::string Title, std::size_t Column)
    {
        return Place(std::make_unique<Group>(Host, std::move(Title)), Column);
    }

    LineChart& Page::AddLineChart(std::string Title, std::vector<std::string> Categories,
                                  std::vector<ChartSeries> Series, std::size_t Column, float PlotHeight)
    {
        return Place(std::make_unique<LineChart>(Host, std::move(Title), std::move(Categories), std::move(Series),
                                                 PlotHeight),
                     Column);
    }

    void Page::SetShown(bool Show)
    {
        if (Shown == Show)
            return;
        Shown = Show;
        DraggingThumb = false;
        if (!Show)
        {
            if (Grabbed)
                Panels[*Grabbed].Content->SetLifted(false);
            Grabbed.reset();
            Carried = false;
            return;
        }

        // slide up
        Entrance.Value = 1.f;
        Entrance.Target = 0.f;
        for (const Entry& Each : Panels)
            Each.Content->OnShown();
        ApplyScroll();
    }

    void Page::Arrange(Vector2 Position, Vector2 NewSize)
    {
        Size = NewSize;
        RootPosition = Position;
        ComputeSlots();

        const float Longest = GetLongestScroll();
        Scroll.Target = std::min(Scroll.Target, Longest);
        Scroll.Value = std::min(Scroll.Value, Longest);
        ApplyScroll();
        PlacePanels();
    }

    void Page::ComputeSlots()
    {
        const auto Room =
            static_cast<std::size_t>(std::max(1.f, std::floor((Size.X - PageGap) / (MinimumColumnWidth + PageGap))));
        Fitting = std::min(Columns, Room);
        ColumnWidth = std::floor((Size.X - PageGap * static_cast<float>(Fitting + 1)) / static_cast<float>(Fitting));

        std::vector<float> Heights(Fitting, PageGap);
        for (Entry& Each : Panels)
        {
            if (Each.Column == FullWidth)
            {
                const float Top = *std::ranges::max_element(Heights);
                Each.Slot = {PageGap, Top};
                Each.Width = Size.X - PageGap * 2.f;
                Each.Height = Each.Content->Resize(Each.Width);
                std::ranges::fill(Heights, Top + Each.Height + PageGap);
                continue;
            }
            const std::size_t Column = Each.Column % Fitting;
            Each.Slot = {PageGap + static_cast<float>(Column) * (ColumnWidth + PageGap), Heights[Column]};
            Each.Width = ColumnWidth;
            Each.Height = Each.Content->Resize(Each.Width);
            Heights[Column] += Each.Height + PageGap;
        }
        ContentHeight = Panels.empty() ? 0.f : *std::ranges::max_element(Heights);
    }

    void Page::PlacePanels()
    {
        const Vector2 Origin = GetSheetOrigin();
        for (std::size_t Index = 0; Index < Panels.size(); ++Index)
        {
            const Entry& Each = Panels[Index];
            const bool InHand = Carried && Grabbed == Index;
            const Vector2 Where = InHand ? CarriedPosition : Each.Slot + Vector2{Each.ShiftX.Value, Each.ShiftY.Value};
            Each.Content->Place(Origin + Vector2{std::round(Where.X), std::round(Where.Y)});
        }
    }

    Vector2 Page::GetSheetOrigin() const noexcept
    {
        return RootPosition + SheetPosition;
    }

    void Page::DragPanel(Vector2 Mouse)
    {
        const Vector2 Origin = GetSheetOrigin();
        CarriedPosition = Mouse - GrabOffset - Origin;
        const Entry& Held = Panels[*Grabbed];

        std::size_t Column = Held.Column;
        if (Column != FullWidth)
        {
            const float Middle = std::max(0.f, CarriedPosition.X + Held.Width * 0.5f);
            Column = std::min(static_cast<std::size_t>(Middle / (ColumnWidth + PageGap)), Fitting - 1);
        }

        // goes before the first panel whose middle is below the mouse
        const float Level = Mouse.Y - Origin.Y;
        std::size_t Target = Panels.size() - 1;
        std::optional<std::size_t> Last;
        std::size_t Position = 0; // not counting the dragged one
        bool Found = false;
        for (std::size_t Index = 0; Index < Panels.size(); ++Index)
        {
            if (Index == *Grabbed)
                continue;
            const Entry& Other = Panels[Index];
            const bool Shares = Column == FullWidth || Other.Column == FullWidth || Other.Column % Fitting == Column;
            if (Shares)
            {
                if (Level < Other.Slot.Y + Other.Height * 0.5f)
                {
                    Target = Position;
                    Found = true;
                    break;
                }
                Last = Position;
            }
            ++Position;
        }
        if (!Found && Last)
            Target = *Last + 1;

        const bool SameColumn = Held.Column == FullWidth || Held.Column % Fitting == Column;
        if (Target == *Grabbed && SameColumn)
            return;

        // animate the others into their new spots
        std::vector<std::pair<const Panel*, Vector2>> Before;
        for (const Entry& Each : Panels)
            Before.emplace_back(Each.Content.get(), Each.Slot + Vector2{Each.ShiftX.Value, Each.ShiftY.Value});

        Entry Moved = std::move(Panels[*Grabbed]);
        Panels.erase(Panels.begin() + static_cast<std::ptrdiff_t>(*Grabbed));
        if (!SameColumn)
            Moved.Column = Column;
        Panels.insert(Panels.begin() + static_cast<std::ptrdiff_t>(Target), std::move(Moved));
        Grabbed = Target;
        ComputeSlots();

        for (Entry& Each : Panels)
        {
            const auto Was = std::ranges::find(Before, Each.Content.get(), &std::pair<const Panel*, Vector2>::first);
            const Vector2 Shift = Was->second - Each.Slot;
            Each.ShiftX = {Shift.X, 0.f};
            Each.ShiftY = {Shift.Y, 0.f};
        }
    }

    // let go without moving: it was a click
    void Page::Release(Vector2 Mouse)
    {
        Entry& Held = Panels[*Grabbed];
        if (!Carried)
        {
            if (Held.Content->GetHeaderArea().Contains(Mouse))
                Held.Content->SetCollapsed(!Held.Content->IsCollapsed());
        }
        else
        {
            const Vector2 Shift = CarriedPosition - Held.Slot; // settle into the slot
            Held.ShiftX = {Shift.X, 0.f};
            Held.ShiftY = {Shift.Y, 0.f};
            Held.Content->SetLifted(false);
        }
        Grabbed.reset();
        Carried = false;
        Host.InvalidateLayout();
    }

    float Page::GetLongestScroll() const noexcept
    {
        return std::max(0.f, ContentHeight - Size.Y);
    }

    Rect Page::GetScreenArea() const noexcept
    {
        return Rect::FromPositionSize(RootPosition, Size);
    }

    void Page::ApplyScroll()
    {
        const float Offset = std::round(Scroll.Value);
        SheetPosition = {0.f, std::round(Entrance.Value * 12.f) - Offset};

        const float Longest = GetLongestScroll();
        const float Length = Longest > 0.f ? std::max(24.f, Size.Y * Size.Y / ContentHeight) : 0.f;
        const float Down = Longest > 0.f ? (Size.Y - Length - 4.f) * Offset / Longest : 0.f;
        ThumbState.Visible = Longest > 0.f;
        ThumbState.Position = {Size.X - ThumbWidth - 3.f, 2.f + std::round(Down)};
        ThumbState.Size = {ThumbWidth, std::round(Length)};
    }

    void Page::HandleMouse(Pointer& Mouse)
    {
        const Rect Area = GetScreenArea();
        const bool Inside = Mouse.IsOver(Area);
        const float Longest = GetLongestScroll();

        const Vector2 Bar = Area.GetPosition() + ThumbState.Position;
        const Rect Grip{Bar.X - 3.f, Bar.Y, ThumbWidth + 6.f, ThumbState.Size.Y};
        const bool OverGrip = Longest > 0.f && Mouse.IsOver(Grip);
        if (!Mouse.Held)
            DraggingThumb = false;
        if (OverGrip && Mouse.Pressed)
        {
            Mouse.Pressed = false;
            DraggingThumb = true;
            ThumbGrab = Mouse.Position.Y - Bar.Y;
        }
        ThumbHover.Target = OverGrip || DraggingThumb ? 1.f : 0.f;
        if (DraggingThumb)
        {
            const float Room = std::max(1.f, Size.Y - ThumbState.Size.Y - 4.f);
            const float Across = (Mouse.Position.Y - ThumbGrab - Area.Y - 2.f) / Room;
            Scroll.Target = std::clamp(Across, 0.f, 1.f) * Longest;
            Host.CloseAllPopups();
        }

        // press grabs the header; release folds, moving drags
        for (std::size_t Index = 0; Index < Panels.size(); ++Index)
        {
            Panel& Each = *Panels[Index].Content;
            const bool Pointing = Mouse.Hovering;
            Mouse.Hovering = Inside && !OverGrip && !Grabbed;
            Each.HandleSettings(Mouse);
            Mouse.Hovering = Pointing;
            const bool OverHeader = Inside && !OverGrip && Mouse.IsOver(Each.GetHeaderArea());
            Each.SetHeaderHovered(Grabbed ? Grabbed == Index : OverHeader);
            if (OverHeader && Mouse.Pressed)
            {
                Mouse.Pressed = false;
                Grabbed = Index;
                GrabbedAt = Mouse.Position;
                GrabOffset = Mouse.Position - Each.GetBounds().GetPosition();
                Host.CloseAllPopups();
            }
        }
        if (Grabbed)
        {
            constexpr float DragDistance = 5.f;
            if (Mouse.Held && !Carried && (Mouse.Position - GrabbedAt).Length() > DragDistance)
            {
                Carried = true;
                Panels[*Grabbed].Content->SetLifted(true);
            }
            if (Carried)
            {
                DragPanel(Mouse.Position);
                PlacePanels();
            }
            if (!Mouse.Held)
                Release(Mouse.Position);
        }

        const bool Hovering = Mouse.Hovering;
        for (const Entry& Each : Panels)
        {
            Mouse.Hovering =
                Inside && !DraggingThumb && !OverGrip && !Grabbed && Each.Content->GetBounds().Contains(Mouse.Position);
            Each.Content->HandleMouse(Mouse);
        }
        Mouse.Hovering = Hovering;

        // leftover scroll moves the page
        if (Inside && Mouse.Scroll != 0.f && Longest > 0.f)
        {
            Scroll.Target = std::clamp(Scroll.Target - Mouse.Scroll * ScrollStep, 0.f, Longest);
            Mouse.Scroll = 0.f;
            Host.CloseAllPopups();
        }
    }

    void Page::Update()
    {
        for (const Entry& Each : Panels)
        {
            Each.Content->Update();
            Each.Content->UpdateSettings();
        }
    }

    bool Page::Animate(float Fraction)
    {
        bool Moving = false;

        // auto-scroll near the edges
        if (Carried)
        {
            const Rect Area = GetScreenArea();
            const float Y = Input::GetCursorPosition().Y;
            const float Push = Y < Area.Y + 24.f ? -1.f : Y > Area.Y + Area.Height - 24.f ? 1.f : 0.f;
            if (Push != 0.f)
                Scroll.Target = std::clamp(Scroll.Target + Push * Fraction * 40.f, 0.f, GetLongestScroll());
        }

        bool Scrolling = Scroll.Step(Fraction);
        Scrolling |= Entrance.Step(Fraction);
        Scrolling |= ThumbHover.Step(Fraction);
        if (Scrolling)
            ApplyScroll();

        bool Sliding = false;
        for (Entry& Each : Panels)
        {
            Sliding |= Each.ShiftX.Step(Fraction);
            Sliding |= Each.ShiftY.Step(Fraction);
            Moving |= Each.Content->AnimateHeader(Fraction);
            Moving |= Each.Content->Animate(Fraction);
        }
        if (Sliding)
            PlacePanels();
        return Moving || Scrolling || Sliding;
    }

    void Page::Draw(DrawList& List)
    {
        if (!Shown)
            return;

        const Style& Theme = Host.GetStyle();
        const Rect Area = GetScreenArea();
        List.PushClip(Area);

        // lifted panels draw over the others
        for (const Entry& Each : Panels)
            if (!Each.Content->IsLifted())
                Each.Content->Draw(List);
        for (const Entry& Each : Panels)
            if (Each.Content->IsLifted())
                Each.Content->Draw(List);

        List.PopClip();

        if (ThumbState.Visible)
        {
            DrawRectangle(List,
                          Rect::FromPositionSize(RootPosition + ThumbState.Position, ThumbState.Size),
                          Theme.ScrollBar.Lerp(Theme.Accent, ThumbHover.Value), 2.f);
        }
    }
} // namespace Immediate::Gui