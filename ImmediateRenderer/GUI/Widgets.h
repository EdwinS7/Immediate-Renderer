#pragma once

// Panel rows: labels, checkboxes, sliders, buttons, dropdowns, text inputs,
// progress bars and list boxes, plus the list that stacks them. Immediate-mode
// port of the retained renderer's widgets: identical layout metrics, colors
// and interaction rules; each frame the widgets draw themselves into the
// DrawList instead of holding shapes.

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ImmediateRenderer/GUI/Accessories.h"
#include "ImmediateRenderer/GUI/Surface.h"

namespace Immediate::Gui
{
    // A row in a panel. Color pickers and keybinds can go on any of them.
    class Element
    {
    public:
        virtual ~Element() = default;
        Element(const Element&) = delete;
        Element& operator=(const Element&) = delete;

        ColorPicker& AddColorPicker(Color Initial);
        Keybind& AddKeybind(int Key = 0, KeybindMode Mode = KeybindMode::Toggle);

        // Things added to the returned list live in a cog popup instead of on the page.
        ElementList& AddSettings();

        void SetTooltip(std::string Text);

        // Position is parent-local; the screen position is passed at hit-test
        // and draw time, like the retained renderer's ToScreen.
        float Arrange(Vector2 Position, float Width);

        Rect GetBounds() const noexcept;
        Vector2 GetLocalPosition() const noexcept { return LocalPosition; }

        void HandleMouse(Pointer& Mouse, Vector2 ScreenPosition);
        void Update();
        bool Animate(float Fraction);
        void Draw(DrawList& List, Vector2 ScreenPosition);

    protected:
        Element(Surface& Host, std::string Label);

        // Space is the width left of the accessories.
        virtual float Layout(float Width, float Space) = 0;
        virtual void OnMouse(Pointer& Mouse) { (void)Mouse; }
        virtual void OnUpdate() {}
        virtual bool OnAnimate(float Fraction)
        {
            (void)Fraction;
            return false;
        }

        Rect GetScreenArea(const Rect& Local) const noexcept;
        virtual float GetLabelRight() const noexcept;
        virtual float GetAccessoryCenter() const noexcept;
        virtual float GetHelpCenter() const noexcept;

        // widget-specific drawing between the name and the accessories
        virtual void DrawExtras(DrawList& List, Vector2 Origin) const
        {
            (void)List;
            (void)Origin;
        }

        // where and in what color the element's name is drawn
        virtual Vector2 GetNamePosition() const noexcept;
        virtual Color GetNameColor() const noexcept;

        Surface& Host;
        std::vector<std::unique_ptr<Accessory>> Accessories;
        ElementList* SettingsItems = nullptr; // owned by its accessory
        std::string HelpText;
        bool HasHelp = false;
        Vector2 HelpCorner;
        Vector2 LocalPosition;
        Vector2 ScreenPosition; // set by HandleMouse/Draw
        float LastWidth = 0.f;
        float LastHeight = 0.f;
        std::string Name;
        bool HasName = false;
        float NameWidth = 0.f; // measured in Layout
    };

    class Label final : public Element
    {
    public:
        Label(Surface& Host, std::string Text);
        void SetText(std::string Text);

    private:
        float Layout(float Width, float Space) override;
        void DrawExtras(DrawList& List, Vector2 Origin) const;
    };

    class Separator final : public Element
    {
    public:
        Separator(Surface& Host);

    private:
        float Layout(float Width, float Space) override;
        void DrawExtras(DrawList& List, Vector2 Origin) const;
    };

    class Checkbox final : public Element
    {
    public:
        Checkbox(Surface& Host, std::string Label, bool Initial);

        bool GetValue() const noexcept { return Value; }
        void SetValue(bool NewValue);
        std::function<void(bool)> OnChange;

    private:
        float Layout(float Width, float Space) override;
        void OnMouse(Pointer& Mouse) override;
        bool OnAnimate(float Fraction) override;
        Color GetNameColor() const noexcept override;
        Vector2 GetNamePosition() const noexcept override;
        void DrawExtras(DrawList& List, Vector2 Origin) const;

        bool Value = false;
        float RowWidth = 0.f;
        Eased Checked;
        Eased Hover;
    };

    class Slider final : public Element
    {
    public:
        Slider(Surface& Host, std::string Label, float Minimum, float Maximum, float Initial, float Step,
               std::string Suffix);

        float GetValue() const noexcept { return Value; }
        void SetValue(float NewValue);
        std::function<void(float)> OnChange;

    private:
        float Layout(float Width, float Space) override;
        void OnMouse(Pointer& Mouse) override;
        bool OnAnimate(float Fraction) override;
        std::string Describe() const;
        void DrawExtras(DrawList& List, Vector2 Origin) const;

        float Minimum = 0.f;
        float Maximum = 1.f;
        float Value = 0.f;
        float Step = 1.f;
        std::string Suffix;
        float TrackWidth = 0.f;
        float AmountRight = 0.f;
        bool Dragging = false;
        Eased Shown;
        Eased Hover;
    };

    class Button final : public Element
    {
    public:
        Button(Surface& Host, std::string Caption);

        void SetCaption(std::string Caption);
        std::function<void()> OnClick;

    private:
        float GetAccessoryCenter() const noexcept override;
        float Layout(float Width, float Space) override;
        void OnMouse(Pointer& Mouse) override;
        bool OnAnimate(float Fraction) override;
        void PlaceCaption();
        void DrawExtras(DrawList& List, Vector2 Origin) const;

        float BoxWidth = 0.f;
        Eased Hover;
        Eased Flash;
        std::string FullCaption; // cut to fit the box
        std::string Shown;       // the fitted caption
    };

    class Dropdown final : public Element
    {
    public:
        Dropdown(Surface& Host, std::string Label, std::vector<std::string> Options, std::size_t Selected);
        Dropdown(Surface& Host, std::string Label, std::vector<std::string> Options,
                 const std::vector<std::size_t>& Selected); // multi-select

        std::size_t GetSelected() const noexcept;
        bool IsSelected(std::size_t Option) const noexcept;
        void SetSelected(std::size_t Option, bool Chosen = true);
        std::function<void(std::size_t)> OnChange;

    private:
        Dropdown(Surface& Host, std::string Label, std::vector<std::string> Options, bool Multiple);

        float GetAccessoryCenter() const noexcept override;
        float Layout(float Width, float Space) override;
        void OnMouse(Pointer& Mouse) override;
        bool OnAnimate(float Fraction) override;
        std::string Describe() const;
        void Refresh();
        void Pick(std::size_t Option);
        Rect GetBoxArea() const noexcept;
        void DrawExtras(DrawList& List, Vector2 Origin) const;

        std::vector<std::string> Options;
        std::vector<bool> Chosen;
        bool Multiple = false;
        bool OpensUp = false;
        float BoxTop = 0.f;
        float BoxWidth = 0.f;
        Eased Hover;
        Eased Open;
        std::string ValueText;
    };

    class TextInput final : public Element
    {
    public:
        TextInput(Surface& Host, std::string Label, std::string Initial, std::string Placeholder);
        ~TextInput() override;

        std::string GetValue() const;
        void SetValue(std::string_view NewValue);
        bool IsFocused() const noexcept { return Host.GetKeyboardOwner() == this; }
        std::function<void(const std::string&)> OnChange;

    private:
        float GetAccessoryCenter() const noexcept override;
        float Layout(float Width, float Space) override;
        void OnMouse(Pointer& Mouse) override;
        bool OnAnimate(float Fraction) override;
        bool Edit();
        void Refresh();
        std::size_t FindCaret(float Offset) const;
        void DrawExtras(DrawList& List, Vector2 Origin) const;

        std::u32string Value;
        std::string Placeholder;
        std::size_t Caret = 0;
        float BoxTop = 0.f;
        float BoxWidth = 0.f;
        Eased Focus;
        Eased Hover;
        std::string Shown; // value or placeholder
        float Slide = 0.f; // horizontal scroll keeping the caret visible
        float CaretAt = 0.f;
    };

    class ProgressBar final : public Element
    {
    public:
        ProgressBar(Surface& Host, std::string Label, float Initial);

        float GetValue() const noexcept { return Value; }
        void SetValue(float NewValue); // 0 to 1

    private:
        float Layout(float Width, float Space) override;
        bool OnAnimate(float Fraction) override;
        void PlaceAmount();
        void DrawExtras(DrawList& List, Vector2 Origin) const;

        float Value = 0.f;
        float TrackWidth = 0.f;
        float AmountRight = 0.f;
        Eased Shown;
        std::string Amount;
    };

    // A titled list with one item selected.
    class ListBox final : public Element
    {
    public:
        ListBox(Surface& Host, std::string Title, std::vector<std::string> Items, std::size_t VisibleRows);

        const std::vector<std::string>& GetItems() const noexcept { return Items; }
        std::optional<std::size_t> GetSelected() const noexcept { return Selected; }
        void Select(std::optional<std::size_t> Index);

        void AddItem(std::string Item);
        void RemoveItem(std::size_t Index);
        void SetItems(std::vector<std::string> NewItems);

        std::function<void(std::size_t)> OnChange;

    private:
        using Element::AddColorPicker; // no accessories on lists
        using Element::AddKeybind;

        float Layout(float Width, float Space) override;
        void OnMouse(Pointer& Mouse) override;
        bool OnAnimate(float Fraction) override;
        float GetLabelRight() const noexcept override;
        float GetHelpCenter() const noexcept override;
        void Rebuild();
        float GetLongestScroll() const noexcept;
        void DrawExtras(DrawList& List, Vector2 Origin) const;

        std::vector<std::string> Items;
        std::optional<std::size_t> Selected;
        std::string Title;
        float TitleWidth = 0.f;
        std::size_t VisibleRows = 6;
        float BoxWidth = 0.f;
        float ViewHeight = 0.f;
        Eased Scroll;
        Eased Slot;
        Eased Chosen;
        Eased HoverSlot;
        Eased Hover;
    };

    class ElementList
    {
    public:
        explicit ElementList(Surface& Shell);
        ElementList(const ElementList&) = delete;
        ElementList& operator=(const ElementList&) = delete;

        Label& AddLabel(std::string Text);
        Checkbox& AddCheckbox(std::string Label, bool Initial = false);
        Slider& AddSlider(std::string Label, float Minimum, float Maximum, float Initial, float Step = 1.f,
                          std::string Suffix = {});
        Button& AddButton(std::string Caption);
        Dropdown& AddDropdown(std::string Label, std::vector<std::string> Options, std::size_t Selected = 0);
        Dropdown& AddMultiDropdown(std::string Label, std::vector<std::string> Options,
                                   const std::vector<std::size_t>& Selected = {});
        TextInput& AddTextInput(std::string Label, std::string Initial = {}, std::string Placeholder = {});
        ProgressBar& AddProgressBar(std::string Label, float Initial = 0.f);
        void AddSeparator();
        ListBox& AddList(std::string Title, std::vector<std::string> Items, std::size_t VisibleRows = 6);

        bool IsEmpty() const noexcept { return Elements.empty(); }
        void SetOrigin(Vector2 Position) noexcept { Origin = Position; }
        Vector2 GetOrigin() const noexcept { return Origin; }
        void SetShown(bool Shown) noexcept { Shown_ = Shown; }
        bool IsShown() const noexcept { return Shown_; }

        float ArrangeElements(float Width); // returns the height
        void HandleElements(Pointer& Mouse, Vector2 ScreenOrigin);
        void UpdateElements();
        bool AnimateElements(float Fraction);
        void DrawElements(DrawList& List, Vector2 ScreenOrigin);

    private:
        template <typename Kind, typename... Arguments> Kind& Add(Arguments&&... Values)
        {
            auto Added = std::make_unique<Kind>(Shell, std::forward<Arguments>(Values)...);
            Kind& Result = *Added;
            Elements.push_back(std::move(Added));
            Shell.InvalidateLayout();
            return Result;
        }

        Surface& Shell;
        Vector2 Origin;
        bool Shown_ = true;
        std::vector<std::unique_ptr<Element>> Elements;
    };
} // namespace Immediate::Gui