#pragma once

// Small controls at the right of an element: the color picker, the keybind
// box and the settings cog. Immediate-mode port of the retained renderer's
// accessories: same behavior, drawn into the DrawList each frame.

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ImmediateRenderer/GUI/Popups.h"
#include "ImmediateRenderer/GUI/Surface.h"

namespace Immediate::Gui
{
    class Element;

    // small control at the right of an element
    class Accessory
    {
    public:
        explicit Accessory(Surface& Host)
            : Host(Host)
        {
        }
        virtual ~Accessory() = default;
        Accessory(const Accessory&) = delete;
        Accessory& operator=(const Accessory&) = delete;

        // left edge, vertical center, element-local
        void SetPosition(Vector2 Position) noexcept { Position_ = Position; }
        Vector2 GetPosition() const noexcept { return Position_; }

        // ScreenOrigin is the element's screen-space top-left.
        Rect GetBounds(float Height, Vector2 ScreenOrigin) const noexcept;

        virtual float GetWidth() const noexcept = 0;

        virtual void HandleMouse(Pointer& Mouse, Vector2 ScreenOrigin) = 0;
        virtual void Update() {} // runs even while off screen
        virtual bool Animate(float Fraction) = 0;
        virtual void Draw(DrawList& List, Vector2 ScreenOrigin) = 0;

    protected:
        Surface& Host;

    private:
        Vector2 Position_;
    };

    class ColorPicker final : public Accessory
    {
    public:
        ColorPicker(Surface& Host, Color Initial);

        Color GetValue() const noexcept { return Value; }
        void SetValue(Color NewValue);
        std::function<void(Color)> OnChange;

        void SetTitle(std::string Text) { Title = std::move(Text); }

        float GetWidth() const noexcept override;
        void HandleMouse(Pointer& Mouse, Vector2 ScreenOrigin) override;
        bool Animate(float Fraction) override;
        void Draw(DrawList& List, Vector2 ScreenOrigin) override;

    private:
        Color Value;
        std::string Title = "Color";
        Eased Hover;
    };

    enum class KeybindMode
    {
        Press,  // the frame the key goes down
        Hold,   // while held
        Toggle, // flips on each press
        AlwaysOn,
        AlwaysOff
    };

    // Click to rebind, right-click to change the mode.
    class Keybind final : public Accessory
    {
    public:
        Keybind(Surface& Host, int Key, KeybindMode Mode);
        ~Keybind() override;

        int GetKey() const noexcept { return Key; }
        KeybindMode GetMode() const noexcept { return Mode; }
        void SetKey(int NewKey);
        void SetMode(KeybindMode NewMode);
        bool IsActive() const noexcept;

        std::function<void()> OnChange;

        float GetWidth() const noexcept override;
        void HandleMouse(Pointer& Mouse, Vector2 ScreenOrigin) override;
        void Update() override;
        bool Animate(float Fraction) override;
        void Draw(DrawList& List, Vector2 ScreenOrigin) override;

    private:
        void Refresh();

        int Key = 0;
        KeybindMode Mode = KeybindMode::Toggle;
        bool Toggled = false;
        bool Listening = false;
        float Pulse = 0.f;
        std::string Caption;
        Eased Hover;
        Eased Active;
        Eased BoxWidth;
    };

    class SettingsCog final : public Accessory
    {
    public:
        SettingsCog(Surface& Host, std::string Title);
        ~SettingsCog() override;

        ElementList& GetItems() noexcept { return Menu->GetItems(); }

        float GetWidth() const noexcept override;
        void HandleMouse(Pointer& Mouse, Vector2 ScreenOrigin) override;
        void Update() override;
        bool Animate(float Fraction) override;
        void Draw(DrawList& List, Vector2 ScreenOrigin) override;

    private:
        std::shared_ptr<SettingsPopup> Menu; // kept while closed so values persist
        Eased Hover;
        Eased Open;
    };
} // namespace Immediate::Gui