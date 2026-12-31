#pragma once

// What a GUI window provides to its elements, plus the shared pointer state,
// layer constants and helpers. The immediate-mode counterpart of the retained
// renderer's Surface/Pointer: same semantics, no scene graph.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "ImmediateRenderer/GUI/Style.h"
#include "ImmediateRenderer/GUI/Text.h"
#include "ImmediateRenderer/Math.h"

namespace Immediate::Gui
{
    class Popup;
    class ElementList;

    // what a window provides to its elements
    class Surface
    {
    public:
        virtual ~Surface() = default;

        virtual const Style& GetStyle() const noexcept = 0;
        virtual const Fonts& GetFonts() const noexcept = 0;

        // Screen-space origin of the popup layer (the window's top-left).
        // Popups position themselves relative to it.
        virtual Vector2 GetPopupLayerOrigin() const noexcept = 0;

        // A popup opened from inside a popup stacks on it, otherwise the open ones close.
        virtual Rect GetPopupArea() const noexcept = 0;
        virtual void OpenPopup(std::shared_ptr<Popup> Opened) = 0;
        virtual void ClosePopup(const void* Owner) = 0; // and anything opened from it
        virtual void CloseAllPopups() = 0;
        virtual bool IsPopupOpenFor(const void* Owner) const noexcept = 0;
        virtual void ShowTooltip(const std::string& Text, Vector2 ScreenPoint) = 0;

        void InvalidateLayout() noexcept { ++LayoutRevision; }
        std::uint64_t GetLayoutRevision() const noexcept { return LayoutRevision; }

        // the focused text box or keybind; keybinds pause meanwhile
        const void* GetKeyboardOwner() const noexcept { return KeyboardOwner; }
        void SetKeyboardOwner(const void* Owner) noexcept { KeyboardOwner = Owner; }

    private:
        const void* KeyboardOwner = nullptr;
        std::uint64_t LayoutRevision = 1;
    };

    // elements clear Pressed and Scroll when they use them
    struct Pointer
    {
        Vector2 Position;
        bool Hovering = false; // not covered by anything
        bool Pressed = false;
        bool Held = false;
        bool SecondaryPressed = false;
        float Scroll = 0.f;
        bool WantsTextCursor = false;

        bool IsOver(const Rect& Area) const noexcept { return Hovering && Area.Contains(Position); }
    };

    // Shared by everything the GUI draws. Within one control, fills cover
    // backgrounds and text covers both. (Draw order replaces the old ZIndex.)
    inline constexpr float FillLayer = 0.1f;
    inline constexpr float TextLayer = 0.2f;

    // Spacing and marks that controls and popups have in common.
    inline constexpr float TextPadding = 6.f;
    inline constexpr float HoverStrength = 0.45f; // hover mark strength next to a selected one

    // for blinking and pulsing
    inline float Seconds() noexcept
    {
        using Clock = std::chrono::steady_clock;
        static const Clock::time_point Start = Clock::now();
        return std::chrono::duration<float>(Clock::now() - Start).count();
    }

    enum class PopupLook
    {
        Menu,     // small list
        Attached, // joined to its box
        Card      // has a header
    };
} // namespace Immediate::Gui