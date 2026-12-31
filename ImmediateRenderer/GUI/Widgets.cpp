#include "ImmediateRenderer/GUI/Widgets.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <ranges>

#include "ImmediateRenderer/GUI/Input.h"
#include "ImmediateRenderer/GUI/Popups.h"
#include "ImmediateRenderer/GUI/Shapes.h"
#include "ImmediateRenderer/GUI/Strings.h"

namespace Immediate::Gui
{
    namespace
    {
        constexpr float ElementGap = 4.f;
        constexpr float RowHeight = 15.f;
        constexpr float BoxHeight = 20.f;
        constexpr float BoxTopBelowName = 17.f;
        constexpr float AccessorySpacing = 5.f;
        constexpr float TrackTop = 17.f;
        constexpr float TrackHeight = 7.f;
        constexpr float HelpSize = 12.f; // behind the "?"

        float CenterIn(float Height, float Content) noexcept
        {
            return std::round((Height - Content) * 0.5f);
        }

        // idle button and box text
        Color Faint(const Style& Theme) noexcept
        {
            return Theme.TextDisabled.Lerp(Theme.TextSecondary, 0.45f);
        }
    } // namespace

    Element::Element(Surface& Host, std::string Label)
        : Host(Host)
    {
        if (!Label.empty())
        {
            HasName = true;
            Name = std::move(Label);
            NameWidth = MeasureText(Host.GetFonts().Text, Name);
        }
        Host.InvalidateLayout();
    }

    ColorPicker& Element::AddColorPicker(Color Initial)
    {
        auto Added = std::make_unique<ColorPicker>(Host, Initial);
        ColorPicker& Result = *Added;
        if (HasName && Name != " ")
            Result.SetTitle(Name);
        Accessories.push_back(std::move(Added));
        Host.InvalidateLayout();
        return Result;
    }

    Keybind& Element::AddKeybind(int Key, KeybindMode Mode)
    {
        auto Added = std::make_unique<Keybind>(Host, Key, Mode);
        Keybind& Result = *Added;
        Accessories.push_back(std::move(Added));
        Host.InvalidateLayout();
        return Result;
    }

    ElementList& Element::AddSettings()
    {
        if (!SettingsItems)
        {
            const bool Named = HasName && Name != " ";
            auto Added = std::make_unique<SettingsCog>(Host, Named ? Name : std::string("Settings"));
            SettingsItems = &Added->GetItems();
            Accessories.push_back(std::move(Added));
            Host.InvalidateLayout();
        }
        return *SettingsItems;
    }

    void Element::SetTooltip(std::string Text)
    {
        HelpText = std::move(Text);
        HasHelp = true;
        Host.InvalidateLayout();
    }

    float Element::GetLabelRight() const noexcept
    {
        return HasName ? NameWidth : 0.f;
    }

    float Element::GetHelpCenter() const noexcept
    {
        return RowHeight * 0.5f;
    }

    float Element::GetAccessoryCenter() const noexcept
    {
        return RowHeight * 0.5f;
    }

    float Element::Arrange(Vector2 Position, float Width)
    {
        LocalPosition = Position;

        // first added ends up leftmost
        float Space = Width;
        for (auto Each = Accessories.rbegin(); Each != Accessories.rend(); ++Each)
        {
            Space -= (*Each)->GetWidth();
            (*Each)->SetPosition({Space, GetAccessoryCenter()});
            Space -= AccessorySpacing;
        }

        LastWidth = Width;
        LastHeight = Layout(Width, Space);
        if (HasHelp)
            HelpCorner = {std::round(GetLabelRight()) + 5.f, std::floor(GetHelpCenter() - HelpSize * 0.5f)};
        return LastHeight;
    }

    Rect Element::GetBounds() const noexcept
    {
        return GetScreenArea({0.f, 0.f, LastWidth, LastHeight});
    }

    void Element::HandleMouse(Pointer& Mouse, Vector2 Screen)
    {
        ScreenPosition = Screen;
        for (const std::unique_ptr<Accessory>& Each : Accessories)
            Each->HandleMouse(Mouse, ScreenPosition);

        if (HasHelp)
        {
            const Rect Marker = GetScreenArea(Rect::FromPositionSize(HelpCorner, {HelpSize, HelpSize}));
            if (Mouse.IsOver(Marker))
                Host.ShowTooltip(HelpText, {Marker.X, Marker.Y + Marker.Height});
        }
        OnMouse(Mouse);
    }

    void Element::Update()
    {
        for (const std::unique_ptr<Accessory>& Each : Accessories)
            Each->Update();
        OnUpdate();
    }

    bool Element::Animate(float Fraction)
    {
        bool Moving = OnAnimate(Fraction);
        for (const std::unique_ptr<Accessory>& Each : Accessories)
            Moving |= Each->Animate(Fraction);
        return Moving;
    }

    void Element::Draw(DrawList& List, Vector2 Screen)
    {
        ScreenPosition = Screen;
        if (HasName)
            List.AddText(Host.GetFonts().Text, ScreenPosition + GetNamePosition(), Name, GetNameColor());

        DrawExtras(List, ScreenPosition);

        if (HasHelp)
        {
            const Style& Theme = Host.GetStyle();
            const Vector2 Corner = ScreenPosition + HelpCorner;
            DrawCircle(List, Corner + Vector2{HelpSize * 0.5f, HelpSize * 0.5f}, HelpSize * 0.5f,
                       Theme.FrameBackground, 16, true);
            DrawStroke(List, Rect::FromPositionSize(Corner, {HelpSize, HelpSize}), Theme.ControlBorder,
                       StrokePosition::Inner, 0.f, Theme.WindowStrokeThickness, HelpSize * 0.5f);
            const std::string Question = "?";
            const float QuestionWidth = MeasureText(Host.GetFonts().Text, Question);
            List.AddText(Host.GetFonts().Text,
                         Corner + Vector2{std::round((HelpSize - QuestionWidth) * 0.5f),
                                          CenterText(Host.GetFonts().Text, HelpSize)},
                         Question, Theme.TextDisabled);
        }

        for (const std::unique_ptr<Accessory>& Each : Accessories)
            Each->Draw(List, ScreenPosition);
    }

    Vector2 Element::GetNamePosition() const noexcept
    {
        return {0.f, CenterText(Host.GetFonts().Text, RowHeight)};
    }

    Color Element::GetNameColor() const noexcept
    {
        return Host.GetStyle().TextPrimary;
    }

    Rect Element::GetScreenArea(const Rect& Local) const noexcept
    {
        return Local.Offset(ScreenPosition);
    }

    Label::Label(Surface& Host, std::string Text)
        : Element(Host, Text.empty() ? std::string(" ") : std::move(Text))
    {
    }

    void Label::SetText(std::string Text)
    {
        if (Name == Text)
            return;
        Name = std::move(Text);
        NameWidth = MeasureText(Host.GetFonts().Text, Name);
        Host.InvalidateLayout();
    }

    float Label::Layout(float, float)
    {
        return RowHeight;
    }

    void Label::DrawExtras(DrawList&, Vector2) const
    {
    }

    Separator::Separator(Surface& Host)
        : Element(Host, {})
    {
    }

    float Separator::Layout(float, float)
    {
        return 7.f;
    }

    void Separator::DrawExtras(DrawList& List, Vector2 Origin) const
    {
        DrawRectangle(List, Rect::FromPositionSize(Origin + Vector2{0.f, 3.f}, {LastWidth, 1.f}),
                      Host.GetStyle().Separator);
    }

    namespace
    {
        constexpr float CheckSize = 11.f;
        constexpr float CheckTop = (RowHeight - CheckSize) * 0.5f;
        constexpr Color TickColor{17, 17, 20};
    } // namespace

    Checkbox::Checkbox(Surface& Host, std::string Label, bool Initial)
        : Element(Host, std::move(Label)),
          Value(Initial)
    {
        Checked.Reset(Value ? 1.f : 0.f);
    }

    float Checkbox::Layout(float, float Space)
    {
        RowWidth = Space;
        return RowHeight;
    }

    void Checkbox::SetValue(bool NewValue)
    {
        Value = NewValue;
        Checked.Target = Value ? 1.f : 0.f;
    }

    void Checkbox::OnMouse(Pointer& Mouse)
    {
        const bool Over = Mouse.IsOver(GetScreenArea({0.f, 0.f, RowWidth, RowHeight}));
        Hover.Target = Over ? 1.f : 0.f;
        if (!Over || !Mouse.Pressed)
            return;

        Mouse.Pressed = false;
        SetValue(!Value);
        if (OnChange)
            OnChange(Value);
    }

    bool Checkbox::OnAnimate(float Fraction)
    {
        const bool Checking = Checked.Step(Fraction);
        const bool Hovering = Hover.Step(Fraction);
        return Checking || Hovering;
    }

    Vector2 Checkbox::GetNamePosition() const noexcept
    {
        return {CheckSize + 6.f, CenterText(Host.GetFonts().Text, RowHeight)};
    }

    Color Checkbox::GetNameColor() const noexcept
    {
        const Style& Theme = Host.GetStyle();
        return Theme.TextDisabled.Lerp(Theme.TextSecondary, Hover.Value).Lerp(Theme.TextPrimary, Checked.Value);
    }

    void Checkbox::DrawExtras(DrawList& List, Vector2 Origin) const
    {
        const Style& Theme = Host.GetStyle();
        const Color Accent = WithAlpha(Theme.Accent, Checked.Value);
        const Rect Box = Rect::FromPositionSize(Origin + Vector2{0.f, CheckTop}, {CheckSize, CheckSize});

        DrawRectangle(List, Box, Theme.FrameBackground.Lerp(Theme.ControlHovered, Hover.Value), 2.f);
        DrawStroke(List, Box, Theme.ControlBorder.Lerp(Theme.Accent, Hover.Value * 0.5f), StrokePosition::Inner, 0.f,
                   Theme.WindowStrokeThickness, 2.f);
        DrawGradient(List, Box, Lighten(Accent), Darken(Accent), GradientDirection::Vertical, 2.f);
        List.AddText(Host.GetFonts().Glyphs,
                     PlaceIcon(Host.GetFonts().Glyphs, Icons::Check,
                               Origin + Vector2{CheckSize * 0.5f, CheckTop + CheckSize * 0.5f}),
                     Strings::EncodeUtf8(Icons::Check), WithAlpha(TickColor, Checked.Value));
    }

    Slider::Slider(Surface& Host, std::string Label, float Minimum, float Maximum, float Initial, float Step,
                   std::string Suffix)
        : Element(Host, std::move(Label)),
          Minimum(Minimum),
          Maximum(std::max(Maximum, Minimum)),
          Value(std::clamp(Initial, Minimum, std::max(Maximum, Minimum))),
          Step(Step),
          Suffix(std::move(Suffix))
    {
        Shown.Reset(this->Maximum > Minimum ? (Value - Minimum) / (this->Maximum - Minimum) : 0.f);
    }

    std::string Slider::Describe() const
    {
        const int Decimals = Step >= 1.f ? 0 : Step >= 0.1f ? 1 : 2;
        return std::format("{:.{}f}{}", Value, Decimals, Suffix);
    }

    float Slider::Layout(float Width, float Space)
    {
        AmountRight = Space;
        TrackWidth = Width;
        return TrackTop + TrackHeight + 1.f;
    }

    void Slider::SetValue(float NewValue)
    {
        if (Step > 0.f)
            NewValue = Minimum + std::round((NewValue - Minimum) / Step) * Step;
        NewValue = std::clamp(NewValue, Minimum, Maximum);
        if (NewValue == Value)
            return;
        Value = NewValue;
        Shown.Target = Maximum > Minimum ? (Value - Minimum) / (Maximum - Minimum) : 0.f;
    }

    void Slider::OnMouse(Pointer& Mouse)
    {
        const bool Over = Mouse.IsOver(GetScreenArea({0.f, TrackTop - 6.f, TrackWidth, TrackHeight + 12.f}));
        if (!Mouse.Held)
            Dragging = false;
        if (Over && Mouse.Pressed)
        {
            Mouse.Pressed = false;
            Dragging = true;
        }
        Hover.Target = Over || Dragging ? 1.f : 0.f;

        if (!Dragging || TrackWidth <= 0.f)
            return;

        const float Left = GetScreenArea({}).X;
        const float Across = std::clamp((Mouse.Position.X - Left) / TrackWidth, 0.f, 1.f);
        const float Before = Value;
        SetValue(Minimum + Across * (Maximum - Minimum));
        if (Value != Before && OnChange)
            OnChange(Value);
    }

    bool Slider::OnAnimate(float Fraction)
    {
        const bool Filling = Shown.Step(Fraction);
        const bool Hovering = Hover.Step(Fraction);
        return Filling || Hovering;
    }

    void Slider::DrawExtras(DrawList& List, Vector2 Origin) const
    {
        const Style& Theme = Host.GetStyle();
        const float Filled = std::round(TrackWidth * Shown.Value);
        const float Grow = std::round(Hover.Value);

        const std::string Amount = Describe();
        const float AmountWidth = MeasureText(Host.GetFonts().Text, Amount);
        List.AddText(Host.GetFonts().Text,
                     Origin + Vector2{std::round(AmountRight - AmountWidth),
                                      CenterText(Host.GetFonts().Text, RowHeight)},
                     Amount, Theme.TextDisabled);

        const Rect Track = Rect::FromPositionSize(Origin + Vector2{0.f, TrackTop}, {TrackWidth, TrackHeight});
        DrawRectangle(List, Track, Theme.FrameBackground, 3.f);
        DrawStroke(List, Track, Theme.ControlBorder, StrokePosition::Inner, 0.f, Theme.WindowStrokeThickness, 3.f);
        DrawGradient(List, Rect::FromPositionSize(Origin + Vector2{0.f, TrackTop}, {Filled, TrackHeight}),
                     Lighten(Theme.Accent), Darken(Theme.Accent), GradientDirection::Vertical, 3.f);

        const float HandleTop = TrackTop - 1.f - Grow;
        DrawRectangle(List,
                      Rect::FromPositionSize(
                          Origin + Vector2{std::clamp(Filled - 3.f, 0.f, std::max(0.f, TrackWidth - 4.f)), HandleTop},
                          {4.f, TrackHeight + 2.f + Grow * 2.f}),
                      Theme.TextSecondary.Lerp(Theme.TextPrimary, Hover.Value), 1.5f);
    }

    Button::Button(Surface& Host, std::string Caption)
        : Element(Host, {}),
          FullCaption(std::move(Caption))
    {
    }

    void Button::SetCaption(std::string Caption)
    {
        FullCaption = std::move(Caption);
        PlaceCaption();
    }

    float Button::GetAccessoryCenter() const noexcept
    {
        return std::floor(BoxHeight * 0.5f);
    }

    float Button::Layout(float, float Space)
    {
        BoxWidth = Space;
        PlaceCaption();
        return BoxHeight;
    }

    void Button::PlaceCaption()
    {
        Shown = FitText(Host.GetFonts().Text, FullCaption, BoxWidth - TextPadding);
    }

    void Button::OnMouse(Pointer& Mouse)
    {
        const bool Over = Mouse.IsOver(GetScreenArea({0.f, 0.f, BoxWidth, BoxHeight}));
        Hover.Target = Over ? 1.f : 0.f;
        if (!Over || !Mouse.Pressed)
            return;

        Mouse.Pressed = false;
        Flash.Value = 1.f;
        Flash.Target = 0.f;
        if (OnClick)
            OnClick();
    }

    bool Button::OnAnimate(float Fraction)
    {
        const bool Hovering = Hover.Step(Fraction);
        const bool Flashing = Flash.Step(Fraction * 0.5f); // slower so the click shows
        return Hovering || Flashing;
    }

    void Button::DrawExtras(DrawList& List, Vector2 Origin) const
    {
        const Style& Theme = Host.GetStyle();
        const Rect Box = Rect::FromPositionSize(Origin, {BoxWidth, BoxHeight});

        DrawRectangle(List, Box, Theme.FrameBackground.Lerp(Theme.ControlHovered, Hover.Value)
                                      .Lerp(Theme.Accent, Flash.Value * 0.45f),
                      Theme.FrameRounding);
        DrawStroke(List, Box, Theme.ControlBorder.Lerp(Theme.Accent, std::max(Flash.Value, Hover.Value * 0.35f)),
                   StrokePosition::Inner, 0.f, Theme.WindowStrokeThickness, Theme.FrameRounding);

        const float TextWidth = MeasureText(Host.GetFonts().Text, Shown);
        List.AddText(Host.GetFonts().Text,
                     Origin + Vector2{CenterIn(BoxWidth, TextWidth),
                                      CenterText(Host.GetFonts().Text, BoxHeight)},
                     Shown, Faint(Theme).Lerp(Theme.TextPrimary, std::max(Hover.Value, Flash.Value)));
    }

    Dropdown::Dropdown(Surface& Host, std::string Label, std::vector<std::string> Options, bool Multiple)
        : Element(Host, std::move(Label)),
          Options(std::move(Options)),
          Chosen(this->Options.size(), false),
          Multiple(Multiple)
    {
        BoxTop = HasName ? BoxTopBelowName : 0.f;
    }

    Dropdown::Dropdown(Surface& Host, std::string Label, std::vector<std::string> Options, std::size_t Selected)
        : Dropdown(Host, std::move(Label), std::move(Options), false)
    {
        if (Selected < Chosen.size())
            Chosen[Selected] = true;
    }

    Dropdown::Dropdown(Surface& Host, std::string Label, std::vector<std::string> Options,
                       const std::vector<std::size_t>& Selected)
        : Dropdown(Host, std::move(Label), std::move(Options), true)
    {
        for (const std::size_t Option : Selected)
        {
            if (Option < Chosen.size())
                Chosen[Option] = true;
        }
    }

    std::size_t Dropdown::GetSelected() const noexcept
    {
        const auto Found = std::ranges::find(Chosen, true);
        return static_cast<std::size_t>(Found - Chosen.begin());
    }

    bool Dropdown::IsSelected(std::size_t Option) const noexcept
    {
        return Option < Chosen.size() && Chosen[Option];
    }

    void Dropdown::SetSelected(std::size_t Option, bool Selected)
    {
        if (Option >= Chosen.size())
            return;
        if (!Multiple && Selected)
            Chosen.assign(Chosen.size(), false);
        Chosen[Option] = Selected;
        Refresh();
    }

    std::string Dropdown::Describe() const
    {
        std::string Text;
        for (std::size_t Index = 0; Index < Options.size(); ++Index)
        {
            if (!Chosen[Index])
                continue;
            Text += Text.empty() ? "" : ", ";
            Text += Options[Index];
        }
        return Text.empty() ? "None" : Text;
    }

    void Dropdown::Refresh()
    {
        ValueText = FitText(Host.GetFonts().Text, Describe(), BoxWidth - TextPadding * 2.f - 13.f);
    }

    float Dropdown::GetAccessoryCenter() const noexcept
    {
        return (HasName ? BoxTopBelowName : 0.f) + BoxHeight * 0.5f; // beside the box
    }

    float Dropdown::Layout(float, float Space)
    {
        BoxWidth = Space;
        Refresh();
        return BoxTop + BoxHeight;
    }

    void Dropdown::Pick(std::size_t Option)
    {
        SetSelected(Option, Multiple ? !IsSelected(Option) : true);
        if (OnChange)
            OnChange(Option);
    }

    Rect Dropdown::GetBoxArea() const noexcept
    {
        return GetScreenArea({0.f, BoxTop, BoxWidth, BoxHeight});
    }

    void Dropdown::OnMouse(Pointer& Mouse)
    {
        const bool Over = Mouse.IsOver(GetBoxArea());
        Hover.Target = Over && !Host.IsPopupOpenFor(this) ? 1.f : 0.f;
        if (!Over || !Mouse.Pressed)
            return;

        Mouse.Pressed = false;
        if (Host.IsPopupOpenFor(this))
        {
            Host.ClosePopup(this);
            return;
        }
        auto List = std::make_shared<OptionsPopup>(Host, this, GetBoxArea(), Options, Chosen, Multiple,
                                                   PopupLook::Attached, [this](std::size_t Option) { Pick(Option); });
        OpensUp = List->IsAbove();
        Host.OpenPopup(std::move(List));
    }

    bool Dropdown::OnAnimate(float Fraction)
    {
        Open.Target = Host.IsPopupOpenFor(this) ? 1.f : 0.f;
        const bool Opening = Open.Step(Fraction);
        const bool Hovering = Hover.Step(Fraction);
        return Opening || Hovering;
    }

    void Dropdown::DrawExtras(DrawList& List, Vector2 Origin) const
    {
        const Style& Theme = Host.GetStyle();
        const bool Joined = Open.Value > 0.f || Host.IsPopupOpenFor(this);
        const CornerFlags Rounded = !Joined ? CornerFlags::All : OpensUp ? CornerFlags::Bottom : CornerFlags::Top;

        // highlight only as a hint before opening
        const float Lit = Joined ? 0.f : Hover.Value;
        const Rect Box = Rect::FromPositionSize(Origin + Vector2{0.f, BoxTop}, {BoxWidth, BoxHeight});

        DrawRectangle(List, Box, Theme.FrameBackground.Lerp(Theme.ControlHovered, Lit), Theme.FrameRounding, Rounded);
        DrawStroke(List, Box, Theme.ControlBorder.Lerp(Theme.Accent, Lit * 0.35f), StrokePosition::Inner, 0.f,
                   Theme.WindowStrokeThickness, Theme.FrameRounding, Rounded);

        List.AddText(Host.GetFonts().Text,
                     Origin + Vector2{TextPadding, BoxTop + CenterText(Host.GetFonts().Text, BoxHeight)}, ValueText,
                     Faint(Theme).Lerp(Theme.TextPrimary, Lit));
        List.AddText(Host.GetFonts().Glyphs,
                     PlaceIcon(Host.GetFonts().Glyphs, Icons::Menu,
                               Origin + Vector2{BoxWidth - TextPadding - 5.f, BoxTop + BoxHeight * 0.5f}),
                     Strings::EncodeUtf8(Icons::Menu), Theme.TextDisabled.Lerp(Theme.TextSecondary, Lit));
    }

    TextInput::TextInput(Surface& Host, std::string Label, std::string Initial, std::string Placeholder)
        : Element(Host, std::move(Label)),
          Placeholder(std::move(Placeholder))
    {
        BoxTop = HasName ? BoxTopBelowName : 0.f;
        SetValue(Initial);
    }

    TextInput::~TextInput()
    {
        if (IsFocused())
            Host.SetKeyboardOwner(nullptr);
    }

    std::string TextInput::GetValue() const
    {
        std::string Result;
        for (const char32_t Codepoint : Value)
            Result += Strings::EncodeUtf8(Codepoint);
        return Result;
    }

    void TextInput::SetValue(std::string_view NewValue)
    {
        Value.clear();
        std::size_t Offset = 0;
        for (char32_t Codepoint = Strings::DecodeNextUtf8(NewValue, Offset); Codepoint != Strings::InvalidCodepoint;
             Codepoint = Strings::DecodeNextUtf8(NewValue, Offset))
        {
            Value.push_back(Codepoint);
        }
        Caret = Value.size();
        Refresh();
    }

    float TextInput::GetAccessoryCenter() const noexcept
    {
        return (HasName ? BoxTopBelowName : 0.f) + BoxHeight * 0.5f;
    }

    float TextInput::Layout(float, float Space)
    {
        BoxWidth = Space;
        Refresh();
        return BoxTop + BoxHeight;
    }

    void TextInput::Refresh()
    {
        Font& Typeface = Host.GetFonts().Text;
        const std::string Text = GetValue();
        const bool Empty = Value.empty() && !IsFocused();

        Shown = Empty ? Placeholder : Text;

        std::string Before;
        for (std::size_t Index = 0; Index < std::min(Caret, Value.size()); ++Index)
            Before += Strings::EncodeUtf8(Value[Index]);
        CaretAt = MeasureText(Typeface, Before);

        // scroll long text to keep the caret visible
        const float Room = std::max(0.f, BoxWidth - TextPadding * 2.f - 1.f);
        Slide = IsFocused() ? std::max(0.f, CaretAt - Room) : 0.f;
    }

    std::size_t TextInput::FindCaret(float Offset) const
    {
        float Used = 0.f;
        for (std::size_t Index = 0; Index < Value.size(); ++Index)
        {
            const Glyph* Symbol = Host.GetFonts().Text.GetGlyph(Value[Index]);
            const float Advance = Symbol ? Symbol->Advance : 0.f;
            if (Offset < Used + Advance * 0.5f)
                return Index;
            Used += Advance;
        }
        return Value.size();
    }

    void TextInput::OnMouse(Pointer& Mouse)
    {
        const bool Over = Mouse.IsOver(GetScreenArea({0.f, BoxTop, BoxWidth, BoxHeight}));
        Hover.Target = Over ? 1.f : 0.f;
        if (!Over)
            return;

        Mouse.WantsTextCursor = true;
        if (Mouse.Pressed)
        {
            Mouse.Pressed = false;
            Host.SetKeyboardOwner(this);
            const float Origin = GetScreenArea({}).X + TextPadding - std::round(Slide);
            Caret = FindCaret(Mouse.Position.X - Origin);
            Refresh();
        }
    }

    bool TextInput::Edit()
    {
        bool Changed = false;
        for (const char32_t Typed : Input::GetCharacters())
        {
            if (Typed == U'\b')
            {
                if (Caret > 0)
                {
                    Value.erase(--Caret, 1);
                    Changed = true;
                }
            }
            else if (Typed == U'\r' || Typed == U'\x1b')
            {
                Host.SetKeyboardOwner(nullptr);
                break;
            }
            else if (Typed >= U' ' && Typed != U'\x7f')
            {
                Value.insert(Value.begin() + static_cast<std::ptrdiff_t>(Caret++), Typed);
                Changed = true;
            }
        }

        if (Input::WasKeyPressed(Input::KeyLeft) && Caret > 0)
            --Caret;
        if (Input::WasKeyPressed(Input::KeyRight) && Caret < Value.size())
            ++Caret;
        if (Input::WasKeyPressed(Input::KeyHome))
            Caret = 0;
        if (Input::WasKeyPressed(Input::KeyEnd))
            Caret = Value.size();
        if (Input::WasKeyPressed(Input::KeyDelete) && Caret < Value.size())
        {
            Value.erase(Caret, 1);
            Changed = true;
        }
        return Changed;
    }

    bool TextInput::OnAnimate(float Fraction)
    {
        const bool Focused = IsFocused();
        const bool Changed = Focused && Edit();
        Focus.Target = IsFocused() ? 1.f : 0.f;
        const bool Focusing = Focus.Step(Fraction);
        const bool Hovering = Hover.Step(Fraction);

        Refresh();
        if (Changed && OnChange)
            OnChange(GetValue());
        return Focused || Focusing || Hovering;
    }

    void TextInput::DrawExtras(DrawList& List, Vector2 Origin) const
    {
        const Style& Theme = Host.GetStyle();
        const Rect Box = Rect::FromPositionSize(Origin + Vector2{0.f, BoxTop}, {BoxWidth, BoxHeight});

        DrawRectangle(List, Box, Theme.FrameBackground.Lerp(Theme.ControlHovered, Hover.Value),
                      Theme.FrameRounding);
        DrawStroke(List, Box, Theme.ControlBorder.Lerp(Theme.Accent, std::max(Focus.Value, Hover.Value * 0.35f)),
                   StrokePosition::Inner, 0.f, Theme.WindowStrokeThickness, Theme.FrameRounding);

        // the text window clips to the box
        const float Top = BoxTop + CenterText(Host.GetFonts().Text, BoxHeight);
        List.PushClip(Rect::FromPositionSize(Origin + Vector2{TextPadding, BoxTop},
                                             {std::max(0.f, BoxWidth - TextPadding * 2.f), BoxHeight}));
        List.AddText(Host.GetFonts().Text, Origin + Vector2{TextPadding - std::round(Slide), Top}, Shown,
                     Value.empty() && !IsFocused() ? Theme.TextDisabled
                                                   : Faint(Theme).Lerp(Theme.TextPrimary, Focus.Value));

        const bool Lit = IsFocused() && std::fmod(Seconds(), 1.f) < 0.55f;
        if (Lit)
            DrawRectangle(List,
                          Rect::FromPositionSize(
                              Origin + Vector2{TextPadding + std::round(CaretAt - Slide), BoxTop + 4.f},
                              {1.f, BoxHeight - 8.f}),
                          Theme.Accent);
        List.PopClip();
    }

    ProgressBar::ProgressBar(Surface& Host, std::string Label, float Initial)
        : Element(Host, std::move(Label))
    {
        SetValue(Initial);
        Shown.Reset(Value);
    }

    void ProgressBar::SetValue(float NewValue)
    {
        Value = std::clamp(NewValue, 0.f, 1.f);
        Shown.Target = Value;
        Amount = std::format("{}%", static_cast<int>(std::round(Value * 100.f)));
        PlaceAmount();
    }

    float ProgressBar::Layout(float Width, float Space)
    {
        AmountRight = Space;
        TrackWidth = Width;
        return TrackTop + TrackHeight + 1.f;
    }

    void ProgressBar::PlaceAmount()
    {
    }

    bool ProgressBar::OnAnimate(float Fraction)
    {
        return Shown.Step(Fraction);
    }

    void ProgressBar::DrawExtras(DrawList& List, Vector2 Origin) const
    {
        const Style& Theme = Host.GetStyle();

        const float AmountWidth = MeasureText(Host.GetFonts().Text, Amount);
        List.AddText(Host.GetFonts().Text,
                     Origin + Vector2{std::round(AmountRight - AmountWidth),
                                      CenterText(Host.GetFonts().Text, RowHeight)},
                     Amount, Theme.TextDisabled);

        const Rect Track = Rect::FromPositionSize(Origin + Vector2{0.f, TrackTop}, {TrackWidth, TrackHeight});
        DrawRectangle(List, Track, Theme.FrameBackground, 3.f);
        DrawStroke(List, Track, Theme.ControlBorder, StrokePosition::Inner, 0.f, Theme.WindowStrokeThickness, 3.f);
        DrawGradient(List, Rect::FromPositionSize(Origin + Vector2{0.f, TrackTop},
                                                  {std::round(TrackWidth * Shown.Value), TrackHeight}),
                     Lighten(Theme.Accent), Darken(Theme.Accent), GradientDirection::Vertical, 3.f);
    }

    namespace
    {
        constexpr float ListTitleHeight = 22.f;
        constexpr float ListItemHeight = 19.f;
        constexpr float ListRounding = 5.f;
    } // namespace

    ListBox::ListBox(Surface& Host, std::string Title, std::vector<std::string> Items, std::size_t VisibleRows)
        : Element(Host, {}),
          Items(std::move(Items)),
          Title(std::move(Title)),
          VisibleRows(std::max<std::size_t>(1, VisibleRows))
    {
        ViewHeight = static_cast<float>(this->VisibleRows) * ListItemHeight;
        Rebuild();
    }

    void ListBox::Rebuild()
    {
        Scroll.Target = std::min(Scroll.Target, GetLongestScroll());
        Scroll.Value = std::min(Scroll.Value, GetLongestScroll());
        Host.InvalidateLayout();
    }

    void ListBox::Select(std::optional<std::size_t> Index)
    {
        if (Index && *Index >= Items.size())
            Index.reset();
        Selected = Index;
        Chosen.Target = Selected ? 1.f : 0.f;
        if (!Selected)
            return;

        Slot.Target = static_cast<float>(*Selected);
        if (Chosen.Value == 0.f)
            Slot.Value = Slot.Target; // don't slide in from the top

        // scroll into view
        const float Top = static_cast<float>(*Selected) * ListItemHeight;
        Scroll.Target = std::clamp(Scroll.Target, std::max(0.f, Top + ListItemHeight - ViewHeight), Top);
    }

    void ListBox::AddItem(std::string Item)
    {
        Items.push_back(std::move(Item));
        Rebuild();
    }

    void ListBox::RemoveItem(std::size_t Index)
    {
        if (Index >= Items.size())
            return;
        Items.erase(Items.begin() + static_cast<std::ptrdiff_t>(Index));
        if (Selected && *Selected >= Index)
        {
            // stay on the same item, or its neighbour
            const std::size_t Next = *Selected > Index ? *Selected - 1 : *Selected;
            Select(Items.empty() ? std::nullopt : std::optional(std::min(Next, Items.size() - 1)));
            Slot.Value = Slot.Target;
        }
        Rebuild();
    }

    void ListBox::SetItems(std::vector<std::string> NewItems)
    {
        Items = std::move(NewItems);
        Select(std::nullopt);
        Rebuild();
    }

    float ListBox::GetLongestScroll() const noexcept
    {
        return std::max(0.f, static_cast<float>(Items.size()) * ListItemHeight - ViewHeight);
    }

    float ListBox::GetLabelRight() const noexcept
    {
        return TitleWidth;
    }

    float ListBox::GetHelpCenter() const noexcept
    {
        return ListTitleHeight * 0.5f;
    }

    float ListBox::Layout(float Width, float)
    {
        BoxWidth = Width;
        TitleWidth = MeasureText(Host.GetFonts().Heading, Title);
        return ListTitleHeight + 1.f + ViewHeight + 1.f;
    }

    void ListBox::OnMouse(Pointer& Mouse)
    {
        const Rect Area = GetScreenArea({0.f, ListTitleHeight + 1.f, BoxWidth, ViewHeight});
        Hover.Target = 0.f;
        if (!Mouse.IsOver(Area))
            return;

        if (Mouse.Scroll != 0.f && GetLongestScroll() > 0.f)
        {
            Scroll.Target = std::clamp(Scroll.Target - Mouse.Scroll * ListItemHeight * 2.f, 0.f, GetLongestScroll());
            Mouse.Scroll = 0.f;
        }

        const float Down = Mouse.Position.Y - Area.Y + Scroll.Value;
        const auto Index = static_cast<std::size_t>(std::max(0.f, Down / ListItemHeight));
        if (Index >= Items.size())
            return;

        if (Hover.Value == 0.f)
            HoverSlot.Value = static_cast<float>(Index);
        HoverSlot.Target = static_cast<float>(Index);
        Hover.Target = Selected == Index ? 0.f : 1.f;

        if (Mouse.Pressed)
        {
            Mouse.Pressed = false;
            const bool Changed = Selected != Index;
            Select(Index);
            if (Changed && OnChange)
                OnChange(Index);
        }
    }

    bool ListBox::OnAnimate(float Fraction)
    {
        bool Moving = Scroll.Step(Fraction);
        Moving |= Slot.Step(Fraction);
        Moving |= Chosen.Step(Fraction);
        Moving |= HoverSlot.Step(Fraction);
        Moving |= Hover.Step(Fraction);
        return Moving;
    }

    void ListBox::DrawExtras(DrawList& List, Vector2 Origin) const
    {
        const Style& Theme = Host.GetStyle();
        Font& Typeface = Host.GetFonts().Text;
        const float Offset = std::round(Scroll.Value);
        const float RowWidth = std::max(0.f, BoxWidth - 2.f);

        const Rect Box = Rect::FromPositionSize(Origin,
                                                {BoxWidth, ListTitleHeight + 1.f + ViewHeight + 1.f});
        DrawRectangle(List, Box, Theme.FrameBackground, ListRounding);

        // title bar
        DrawGradient(List, Rect::FromPositionSize(Origin, {BoxWidth, ListTitleHeight}), Theme.HeaderTop,
                     Theme.ChromeBackground, GradientDirection::Vertical, ListRounding, CornerFlags::Top);
        DrawRectangle(List, Rect::FromPositionSize(Origin + Vector2{0.f, ListTitleHeight}, {BoxWidth, 1.f}),
                      Theme.Accent);
        DrawStroke(List, Box, Theme.ControlBorder, StrokePosition::Inner, 0.f, Theme.WindowStrokeThickness,
                   ListRounding);
        List.AddText(Host.GetFonts().Heading,
                     Origin + Vector2{8.f, CenterText(Host.GetFonts().Heading, ListTitleHeight)}, Title,
                     Theme.TextPrimary);

        // rows, clipped to the view
        const Vector2 View{1.f, ListTitleHeight + 1.f};
        List.PushClip(Rect::FromPositionSize(Origin + View, {std::max(0.f, BoxWidth - 2.f), ViewHeight}));

        const auto FollowCorners = [this](float Top) {
            const bool AtBottom = Top + ListItemHeight >= ViewHeight - 0.5f;
            return AtBottom ? std::make_pair(CornerFlags::Bottom, ListRounding - 1.f)
                            : std::make_pair(CornerFlags::None, ListRounding - 1.f);
        };

        const float HoverTop = std::round(HoverSlot.Value * ListItemHeight) - Offset;
        {
            const auto [Corners, Radius] = FollowCorners(HoverTop);
            const float Faded = Hover.Value * HoverStrength;
            DrawGradient(List,
                         Rect::FromPositionSize(Origin + View + Vector2{0.f, HoverTop}, {RowWidth, ListItemHeight}),
                         WithAlpha(Theme.Accent, Faded * SelectionOpacity), WithAlpha(Theme.Accent, 0.f),
                         GradientDirection::Horizontal, Radius, Corners);
            DrawRectangle(List,
                          Rect::FromPositionSize(Origin + View + Vector2{0.f, HoverTop},
                                                 {SelectionMarkerWidth, ListItemHeight}),
                          WithAlpha(Theme.Accent, Faded), Radius, Corners);
        }

        const float SelectionTop = std::round(Slot.Value * ListItemHeight) - Offset;
        {
            const auto [Corners, Radius] = FollowCorners(SelectionTop);
            DrawGradient(List,
                         Rect::FromPositionSize(Origin + View + Vector2{0.f, SelectionTop},
                                                {RowWidth, ListItemHeight}),
                         WithAlpha(Theme.Accent, Chosen.Value * SelectionOpacity), WithAlpha(Theme.Accent, 0.f),
                         GradientDirection::Horizontal, Radius, Corners);
            DrawRectangle(List,
                          Rect::FromPositionSize(Origin + View + Vector2{0.f, SelectionTop},
                                                 {SelectionMarkerWidth, ListItemHeight}),
                          WithAlpha(Theme.Accent, Chosen.Value), Radius, Corners);
        }

        for (std::size_t Index = 0; Index < Items.size(); ++Index)
        {
            List.AddText(Typeface,
                         Origin + View + Vector2{8.f, static_cast<float>(Index) * ListItemHeight - Offset +
                                                          CenterText(Typeface, ListItemHeight)},
                         Items[Index], Selected == Index ? Theme.TextPrimary : Theme.TextSecondary);
        }
        List.PopClip();

        // thumb
        const float Longest = GetLongestScroll();
        if (Longest > 0.f)
        {
            const float Total = static_cast<float>(Items.size()) * ListItemHeight;
            const float Track = ViewHeight - 4.f; // clear of the rounded corner
            const float Length = std::max(16.f, Track * ViewHeight / Total);
            const float Down = (Track - Length) * Offset / Longest;
            DrawRectangle(List,
                          Rect::FromPositionSize(
                              Origin + Vector2{BoxWidth - 5.f, ListTitleHeight + 3.f + std::round(Down)},
                              {3.f, std::round(Length)}),
                          Theme.ScrollBar, 1.5f);
        }
    }

    ElementList::ElementList(Surface& Shell)
        : Shell(Shell)
    {
    }

    Label& ElementList::AddLabel(std::string Text)
    {
        return Add<Label>(std::move(Text));
    }

    Checkbox& ElementList::AddCheckbox(std::string Label, bool Initial)
    {
        return Add<Checkbox>(std::move(Label), Initial);
    }

    Slider& ElementList::AddSlider(std::string Label, float Minimum, float Maximum, float Initial, float Step,
                                   std::string Suffix)
    {
        return Add<Slider>(std::move(Label), Minimum, Maximum, Initial, Step, std::move(Suffix));
    }

    Button& ElementList::AddButton(std::string Caption)
    {
        return Add<Button>(std::move(Caption));
    }

    Dropdown& ElementList::AddDropdown(std::string Label, std::vector<std::string> Options, std::size_t Selected)
    {
        return Add<Dropdown>(std::move(Label), std::move(Options), Selected);
    }

    Dropdown& ElementList::AddMultiDropdown(std::string Label, std::vector<std::string> Options,
                                            const std::vector<std::size_t>& Selected)
    {
        return Add<Dropdown>(std::move(Label), std::move(Options), Selected);
    }

    TextInput& ElementList::AddTextInput(std::string Label, std::string Initial, std::string Placeholder)
    {
        return Add<TextInput>(std::move(Label), std::move(Initial), std::move(Placeholder));
    }

    ProgressBar& ElementList::AddProgressBar(std::string Label, float Initial)
    {
        return Add<ProgressBar>(std::move(Label), Initial);
    }

    ListBox& ElementList::AddList(std::string Title, std::vector<std::string> Items, std::size_t VisibleRows)
    {
        return Add<ListBox>(std::move(Title), std::move(Items), VisibleRows);
    }

    void ElementList::AddSeparator()
    {
        Add<Separator>();
    }

    float ElementList::ArrangeElements(float Width)
    {
        float Top = 0.f;
        for (const std::unique_ptr<Element>& Each : Elements)
            Top += Each->Arrange(Origin + Vector2{0.f, Top}, Width) + ElementGap;
        return Elements.empty() ? 0.f : Top - ElementGap;
    }

    void ElementList::HandleElements(Pointer& Mouse, Vector2 ScreenOrigin)
    {
        for (const std::unique_ptr<Element>& Each : Elements)
            Each->HandleMouse(Mouse, ScreenOrigin + Each->GetLocalPosition());
    }

    void ElementList::UpdateElements()
    {
        for (const std::unique_ptr<Element>& Each : Elements)
            Each->Update();
    }

    bool ElementList::AnimateElements(float Fraction)
    {
        bool Moving = false;
        for (const std::unique_ptr<Element>& Each : Elements)
            Moving |= Each->Animate(Fraction);
        return Moving;
    }

    void ElementList::DrawElements(DrawList& List, Vector2 ScreenOrigin)
    {
        if (!Shown_)
            return;
        for (const std::unique_ptr<Element>& Each : Elements)
            Each->Draw(List, ScreenOrigin + Each->GetLocalPosition());
    }
} // namespace Immediate::Gui