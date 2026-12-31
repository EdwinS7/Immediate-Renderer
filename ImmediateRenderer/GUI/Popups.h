#pragma once

// Popups: the reveal-animated overlays a window shows for dropdowns, the color
// picker and settings. Immediate-mode port of the retained renderer's popups:
// same geometry, animation and input rules; each frame the popup draws itself
// into the window's DrawList instead of holding shapes.

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ImmediateRenderer/GUI/Surface.h"

namespace Immediate::Gui
{
    class Popup
    {
    public:
        Popup(Surface& Host, const void* Owner, PopupLook Look, std::string Title = {});
        virtual ~Popup() = default;
        Popup(const Popup&) = delete;
        Popup& operator=(const Popup&) = delete;

        const void* GetOwner() const noexcept { return Owner; }
        Rect GetBounds() const noexcept; // screen space, empty once closing
        bool IsAbove() const noexcept { return Above; }

        void Close() noexcept { Reveal.Target = 0.f; }
        bool IsClosing() const noexcept { return Reveal.Target == 0.f; }
        bool IsFinished() const noexcept { return IsClosing() && Reveal.Value == 0.f; }

        virtual void HandleMouse(Pointer& Mouse) = 0;

        bool Animate(float Fraction);

        // chrome + content, clipped to the revealed height
        void Draw(DrawList& List, Vector2 LayerOrigin);

    protected:
        // below the anchor, or above if there's no room
        void Open(const Rect& Anchor, Vector2 PopupSize);
        void Resize(Vector2 PopupSize);

        float GetHeaderHeight() const noexcept;

        // screen-space top-left of the content area given the current reveal state
        Vector2 ContentOrigin() const;

        // screen-space top-left of the content area
        virtual void DrawContent(DrawList& List, Vector2 Origin) = 0;
        virtual bool AnimateContent(float Fraction) = 0;

        Surface& Host;

    private:
        void Locate();

        const void* Owner;
        PopupLook Look;
        Rect Anchor; // relative to the popup layer
        Vector2 Size;
        Vector2 Position;
        bool Above = false;
        Eased Reveal;
        std::string Heading;
    };

    class OptionsPopup final : public Popup
    {
    public:
        using PickHandler = std::function<void(std::size_t)>;

        OptionsPopup(Surface& Host, const void* Owner, const Rect& Anchor, const std::vector<std::string>& Options,
                     const std::vector<bool>& Chosen, bool Multiple, PopupLook Look, PickHandler Picked);

        void HandleMouse(Pointer& Mouse) override;

    private:
        bool AnimateContent(float Fraction) override;
        void DrawContent(DrawList& List, Vector2 Origin) override;

        struct Row
        {
            std::string Name;
            Eased Chosen;
            Eased Hover;
        };

        std::vector<Row> Rows;
        PickHandler Picked;
        bool Multiple = false;
        float Width = 0.f;
        float ViewHeight = 0.f;
        float Padding = 0.f; // above and below the rows
        float Corner = 0.f;  // row rounding at the open end
        Eased Scroll;
    };

    class ColorPopup final : public Popup
    {
    public:
        using ChangeHandler = std::function<void(Color)>;

        ColorPopup(Surface& Host, const void* Owner, const Rect& Anchor, std::string Title, Color Initial,
                   ChangeHandler Changed);

        void HandleMouse(Pointer& Mouse) override;

    private:
        enum class Part
        {
            None,
            Square,
            Hue,
            Opacity
        };

        bool AnimateContent(float) override { return false; }
        void DrawContent(DrawList& List, Vector2 Origin) override;
        Color GetColor() const noexcept;

        ChangeHandler Changed;
        float Hue = 0.f; // 0 to 1
        float Saturation = 0.f;
        float Brightness = 0.f;
        std::uint8_t Alpha = 255;
        Part Dragging = Part::None;
    };

    class SettingsPopup final : public Popup
    {
    public:
        SettingsPopup(Surface& Host, const void* Owner, std::string Title);
        ~SettingsPopup() override;

        ElementList& GetItems() noexcept { return *Items; }
        void Show(const Rect& Opener);
        void HandleMouse(Pointer& Mouse) override;

    private:
        bool AnimateContent(float Fraction) override;
        void DrawContent(DrawList& List, Vector2 Origin) override;
        Vector2 Arrange();

        std::unique_ptr<ElementList> Items;
        std::uint64_t ArrangedRevision = 0;
    };
} // namespace Immediate::Gui