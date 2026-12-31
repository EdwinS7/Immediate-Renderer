#include "ImmediateRenderer/GUI/Accessories.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "ImmediateRenderer/GUI/Input.h"
#include "ImmediateRenderer/GUI/Shapes.h"
#include "ImmediateRenderer/GUI/Strings.h"
#include "ImmediateRenderer/GUI/Widgets.h"

namespace Immediate::Gui
{
    Rect Accessory::GetBounds(float Height, Vector2 ScreenOrigin) const noexcept
    {
        const Vector2 Corner = ScreenOrigin + GetPosition();
        return {Corner.X, Corner.Y - Height * 0.5f, GetWidth(), Height};
    }

    namespace
    {
        constexpr float SwatchWidth = 18.f;
        constexpr float SwatchHeight = 10.f;
        constexpr float SwatchSquare = 4.f;
    } // namespace

    ColorPicker::ColorPicker(Surface& Host, Color Initial)
        : Accessory(Host),
          Value(Initial)
    {
    }

    float ColorPicker::GetWidth() const noexcept
    {
        return SwatchWidth;
    }

    void ColorPicker::SetValue(Color NewValue)
    {
        Value = NewValue;
    }

    void ColorPicker::HandleMouse(Pointer& Mouse, Vector2 ScreenOrigin)
    {
        const Rect Area = GetBounds(SwatchHeight + 4.f, ScreenOrigin);
        const bool Over = Mouse.IsOver(Area);
        Hover.Target = Over ? 1.f : 0.f;
        if (!Over || !Mouse.Pressed)
            return;

        Mouse.Pressed = false;
        if (Host.IsPopupOpenFor(this))
        {
            Host.ClosePopup(this);
            return;
        }
        Host.OpenPopup(std::make_shared<ColorPopup>(Host, this, Area, Title, Value, [this](Color Picked) {
            SetValue(Picked);
            if (OnChange)
                OnChange(Picked);
        }));
    }

    bool ColorPicker::Animate(float Fraction)
    {
        return Hover.Step(Fraction);
    }

    void ColorPicker::Draw(DrawList& List, Vector2 ScreenOrigin)
    {
        const Style& Theme = Host.GetStyle();
        const Vector2 Corner = ScreenOrigin + GetPosition();

        // frame first, like the reference's filled DescribeBox: the 1px inset
        // swatch/checker sit on top of it and the border shows around them
        DrawRectangle(List, Rect::FromPositionSize(Corner + Vector2{0.f, -SwatchHeight * 0.5f},
                                                   {SwatchWidth, SwatchHeight}),
                      Theme.ControlBorder.Lerp(Theme.TextSecondary, Hover.Value), 3.f);

        // checkerboard shows through transparent colors
        if (Value.A < 255)
        {
            const Vector2 Inside{1.f, -SwatchHeight * 0.5f + 1.f};
            DrawRectangle(List, Rect::FromPositionSize(Corner + Inside, {SwatchWidth - 2.f, SwatchHeight - 2.f}),
                          {70, 70, 74}, 2.f, CornerFlags::All, 8, true);
            for (int Row = 0; Row < 2; ++Row)
            {
                for (int Column = Row; Column < 4; Column += 2)
                {
                    // round the corner squares like the swatch
                    const CornerFlags Rounded = Row == 0 && Column == 0   ? CornerFlags::TopLeft
                                                : Row == 1 && Column == 3 ? CornerFlags::BottomRight
                                                                          : CornerFlags::None;
                    const Vector2 Offset{static_cast<float>(Column) * SwatchSquare,
                                         static_cast<float>(Row) * SwatchSquare};
                    DrawRectangle(
                        List, Rect::FromPositionSize(Corner + Inside + Offset, {SwatchSquare, SwatchSquare}),
                        {150, 150, 156}, 2.f, Rounded, 8, true);
                }
            }
        }

        // the swatch itself, lit from above
        DrawGradient(List, Rect::FromPositionSize(Corner + Vector2{1.f, -SwatchHeight * 0.5f + 1.f},
                                                  {SwatchWidth - 2.f, SwatchHeight - 2.f}),
                     Lighten(Value), Darken(Value), GradientDirection::Vertical, 2.f);
    }

    namespace
    {
        constexpr float KeyBoxHeight = 16.f;
        constexpr float KeyBoxPadding = 6.f;

        // right-click menu order
        constexpr KeybindMode MenuModes[] = {KeybindMode::AlwaysOn, KeybindMode::Hold, KeybindMode::Toggle,
                                             KeybindMode::Press, KeybindMode::AlwaysOff};
    } // namespace

    Keybind::Keybind(Surface& Host, int Key, KeybindMode Mode)
        : Accessory(Host),
          Key(Key),
          Mode(Mode)
    {
        Refresh();
        BoxWidth.Reset(BoxWidth.Target);
    }

    Keybind::~Keybind()
    {
        if (Host.GetKeyboardOwner() == this)
            Host.SetKeyboardOwner(nullptr);
    }

    float Keybind::GetWidth() const noexcept
    {
        return BoxWidth.Target;
    }

    void Keybind::Refresh()
    {
        std::string Text;
        if (Listening)
            Text = "Press a key";
        else if (Mode == KeybindMode::AlwaysOn)
            Text = "Always On";
        else if (Mode == KeybindMode::AlwaysOff)
            Text = "Always Off";
        else
        {
            const char* Verb = Mode == KeybindMode::Hold ? "Hold On" : Mode == KeybindMode::Toggle ? "Toggle" : "Key";
            Text = std::format("{}: {}", Verb, Input::GetKeyName(Key));
        }

        const float Wide = std::ceil(MeasureText(Host.GetFonts().Text, Text)) + KeyBoxPadding * 2.f;
        Caption = std::move(Text);
        if (Wide != BoxWidth.Target)
        {
            BoxWidth.Target = Wide;
            BoxWidth.Value = std::max(BoxWidth.Value, Wide); // grow right away, only shrinking animates
            Host.InvalidateLayout();
        }
    }

    void Keybind::SetKey(int NewKey)
    {
        const bool Changed = NewKey != Key;
        Key = NewKey;
        Toggled = false;
        Refresh();
        if (Changed && OnChange)
            OnChange();
    }

    void Keybind::SetMode(KeybindMode NewMode)
    {
        const bool Changed = NewMode != Mode;
        Mode = NewMode;
        Toggled = false;
        Refresh();
        if (Changed && OnChange)
            OnChange();
    }

    bool Keybind::IsActive() const noexcept
    {
        const bool Free = !Host.GetKeyboardOwner();
        switch (Mode)
        {
        case KeybindMode::Press: return Free && Key != 0 && Input::WasKeyPressed(Key);
        case KeybindMode::Hold: return Free && Key != 0 && Input::IsKeyDown(Key);
        case KeybindMode::Toggle: return Toggled;
        case KeybindMode::AlwaysOn: return true;
        default: return false;
        }
    }

    void Keybind::HandleMouse(Pointer& Mouse, Vector2 ScreenOrigin)
    {
        const Rect Area = GetBounds(KeyBoxHeight, ScreenOrigin);
        const bool Over = Mouse.IsOver(Area);
        Hover.Target = Over ? 1.f : 0.f;
        if (!Over || Listening)
            return;

        if (Mouse.Pressed)
        {
            Mouse.Pressed = false;
            Listening = true;
            Host.SetKeyboardOwner(this);
            Refresh();
        }
        else if (Mouse.SecondaryPressed)
        {
            Mouse.SecondaryPressed = false;
            std::vector<bool> Current;
            for (const KeybindMode Each : MenuModes)
                Current.push_back(Each == Mode);
            Host.OpenPopup(std::make_shared<OptionsPopup>(
                Host, this, Area, std::vector<std::string>{"Always On", "Hold", "Toggle", "Press", "Always Off"},
                Current, false, PopupLook::Menu, [this](std::size_t Picked) { SetMode(MenuModes[Picked]); }));
        }
    }

    void Keybind::Update()
    {
        if (Listening)
        {
            // clicked elsewhere
            if (Host.GetKeyboardOwner() != this)
            {
                Listening = false;
                Refresh();
                return;
            }
            // left click started listening, so it can't be bound
            for (int Candidate = Input::MouseRight; Candidate < Input::KeyCodeCount; ++Candidate)
            {
                if (!Input::WasKeyPressed(Candidate))
                    continue;
                Listening = false;
                Host.SetKeyboardOwner(nullptr);
                SetKey(Candidate == Input::KeyEscape ? 0 : Candidate);
                Refresh();
                return;
            }
            return;
        }

        if (Mode == KeybindMode::Toggle && Key != 0 && !Host.GetKeyboardOwner() && Input::WasKeyPressed(Key))
            Toggled = !Toggled;
    }

    bool Keybind::Animate(float Fraction)
    {
        Active.Target = !Listening && IsActive() ? 1.f : 0.f;
        if (Listening)
            Pulse = 0.5f + 0.5f * std::sin(Seconds() * 6.f);

        const bool Hovering = Hover.Step(Fraction);
        const bool Lighting = Active.Step(Fraction);
        const bool Sizing = BoxWidth.Step(Fraction);
        return Hovering || Lighting || Sizing || Listening;
    }

    void Keybind::Draw(DrawList& List, Vector2 ScreenOrigin)
    {
        const Style& Theme = Host.GetStyle();
        const Vector2 Corner = ScreenOrigin + GetPosition();

        const float Width = std::round(BoxWidth.Value);
        const float Left = BoxWidth.Target - Width; // right edge stays put
        const float Top = -KeyBoxHeight * 0.5f;
        const Rect Box{Corner.X + Left, Corner.Y + Top, Width, KeyBoxHeight};

        DrawRectangle(List, Box, Theme.FrameBackground.Lerp(Theme.ControlHovered, Hover.Value)
                                      .Lerp(Theme.Accent, Listening ? 0.15f + 0.2f * Pulse : 0.f),
                      3.f);
        DrawStroke(List, Box, Theme.ControlBorder.Lerp(Theme.Accent, Listening ? 1.f : Hover.Value * 0.35f),
                   StrokePosition::Inner, 0.f, Theme.WindowStrokeThickness, 3.f);

        const std::string& Text = Caption;
        const float TextWidth = MeasureText(const_cast<Font&>(Host.GetFonts().Text), Text);
        List.AddText(Host.GetFonts().Text,
                     {std::round(Corner.X + Left + (Width - TextWidth) * 0.5f),
                      Corner.Y + Top + CenterText(Host.GetFonts().Text, KeyBoxHeight)},
                     Text, Theme.TextDisabled.Lerp(Theme.TextSecondary, Hover.Value)
                              .Lerp(Theme.Accent, Active.Value)
                              .Lerp(Theme.TextPrimary, Listening ? 1.f : 0.f));
    }

    namespace
    {
        constexpr float CogSize = 13.f;
    } // namespace

    SettingsCog::SettingsCog(Surface& Host, std::string Title)
        : Accessory(Host),
          Menu(std::make_shared<SettingsPopup>(Host, this, std::move(Title)))
    {
    }

    SettingsCog::~SettingsCog() = default;

    float SettingsCog::GetWidth() const noexcept
    {
        return CogSize;
    }

    void SettingsCog::HandleMouse(Pointer& Mouse, Vector2 ScreenOrigin)
    {
        const Rect Area = GetBounds(CogSize + 2.f, ScreenOrigin);
        const bool Over = Mouse.IsOver(Area);
        Hover.Target = Over ? 1.f : 0.f;
        if (!Over || !Mouse.Pressed)
            return;

        Mouse.Pressed = false;
        if (Host.IsPopupOpenFor(this))
        {
            Host.ClosePopup(this);
            return;
        }
        Menu->Show(Area);
        Host.OpenPopup(Menu);
    }

    void SettingsCog::Update()
    {
        Menu->GetItems().UpdateElements(); // keybinds in here still need updating
    }

    bool SettingsCog::Animate(float Fraction)
    {
        Open.Target = Host.IsPopupOpenFor(this) ? 1.f : 0.f;
        const bool Opening = Open.Step(Fraction);
        const bool Hovering = Hover.Step(Fraction);
        return Opening || Hovering;
    }

    void SettingsCog::Draw(DrawList& List, Vector2 ScreenOrigin)
    {
        const Style& Theme = Host.GetStyle();
        const Vector2 Corner = ScreenOrigin + GetPosition();

        const Color Tint = Theme.TextDisabled.Lerp(Theme.TextPrimary, Hover.Value).Lerp(Theme.Accent, Open.Value);
        List.AddText(Host.GetFonts().Glyphs, PlaceIcon(Host.GetFonts().Glyphs, Icons::Settings,
                                                       Corner + Vector2{CogSize * 0.5f, 0.f}),
                     Strings::EncodeUtf8(Icons::Settings), Tint);
    }
} // namespace Immediate::Gui