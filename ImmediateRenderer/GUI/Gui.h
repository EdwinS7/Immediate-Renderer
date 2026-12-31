#pragma once

// The GUI window: tabs, subtabs, a resizable sidebar, header/footer chrome,
// popups and tooltips. Immediate-mode port of the retained renderer's Gui:
// same chrome, same animation and interaction rules; every frame the window
// draws itself into the caller's DrawList instead of holding a scene graph.

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ImmediateRenderer/GUI/Input.h"
#include "ImmediateRenderer/GUI/Panels.h"
#include "ImmediateRenderer/GUI/Style.h"

#ifndef IMMEDIATE_GUI
#error The GUI isn't built in: define IMMEDIATE_GUI (the CMake option IMMEDIATE_GUI=ON does it)
#endif

namespace Immediate::Gui
{
    // left to right
    enum class WindowTab
    {
        Demo,
        Debug,
        Settings,
        Search
    };
    inline constexpr std::size_t WindowTabCount = 4;

    class TabButton
    {
    public:
        explicit TabButton(const Style& WindowStyle, WindowTab Kind);

        void SetShown(bool Shown) noexcept { Shown_ = Shown; }
        bool IsShown() const noexcept { return Shown_; }
        void SetState(bool Active, bool Hovered) noexcept;
        void Animate(float Fraction);
        bool IsAnimating() const noexcept { return !Hover.IsSettled() || !Selection.IsSettled(); }
        void SetPosition(Vector2 Position) noexcept { Position_ = Position; }
        bool Contains(Vector2 ScreenPoint) const noexcept;

        WindowTab GetKind() const noexcept { return Kind; }
        Vector2 GetPosition() const noexcept { return Position_; }
        Color GetActive() const noexcept { return ActiveColor; }
        Color GetHovered() const noexcept { return HoveredColor; }
        Color GetInactive() const noexcept { return InactiveColor; }
        const Eased& GetHover() const noexcept { return Hover; }
        const Eased& GetSelection() const noexcept { return Selection; }

    private:
        WindowTab Kind;
        Color ActiveColor;
        Color HoveredColor;
        Color InactiveColor;
        float Height = 0.f;
        Eased Hover;
        Eased Selection;
        Vector2 Position_;
        bool Shown_ = true;
    };

    class SubtabButton
    {
    public:
        SubtabButton(const Style& WindowStyle, const Fonts& Typefaces, std::string Name, std::string Summary);

        void SetPosition(Vector2 Position) noexcept { Position_ = Position; }
        void SetWidth(float Width) noexcept { Size.X = Width; } // clickable width
        void SetShown(bool Shown) noexcept { Shown_ = Shown; }
        bool IsShown() const noexcept { return Shown_; }
        float GetContentWidth() const noexcept;
        void SetState(bool Active, bool Hovered) noexcept;
        void Animate(float Fraction);
        bool IsAnimating() const noexcept { return !Hover.IsSettled() || !Selection.IsSettled(); }
        bool Contains(Vector2 ScreenPoint) const noexcept;

        const std::string& GetName() const noexcept { return Name; }
        const std::string& GetSummary() const noexcept { return Summary; }
        Color GetActive() const noexcept { return ActiveColor; }
        Color GetInactive() const noexcept { return InactiveColor; }
        const Eased& GetHover() const noexcept { return Hover; }
        const Eased& GetSelection() const noexcept { return Selection; }
        Vector2 GetPosition() const noexcept { return Position_; }
        Vector2 GetSize() const noexcept { return Size; }

    private:
        Color ActiveColor;
        Color InactiveColor;
        std::string Name;
        std::string Summary;
        float NameWidth = 0.f;
        float SummaryWidth = 0.f;
        Vector2 Size;
        Eased Hover;
        Eased Selection;
        Vector2 Position_;
        bool Shown_ = true;
    };

    struct ResizeEdges
    {
        bool Left = false;
        bool Top = false;
        bool Right = false;
        bool Bottom = false;

        bool Any() const noexcept { return Left || Top || Right || Bottom; }
    };

    // Drag the title bar to move it and the edges to resize. Each subtab has a page of panels,
    // and only tabs with pages are shown.
    class Window final : public Surface
    {
    public:
        Window(const Fonts& Typefaces, const Style& WindowStyle, std::string WindowTitle, Vector2 InitialPosition,
               Vector2 InitialSize);

        Page& AddPage(WindowTab Tab, std::string Name, std::string Summary);

        // the window stays inside this area
        void SetViewport(Vector2 Size);

        WindowTab GetActiveTab() const noexcept { return ActiveTab; }
        void SetActiveTab(WindowTab Tab);

        // each tab remembers its own
        std::size_t GetActiveSubtab() const noexcept;
        void SetActiveSubtab(std::size_t Index);

        // no animation
        void SetPosition(Vector2 NewPosition);
        void SetSize(Vector2 NewSize);

        float GetSidebarWidth() const noexcept;
        void SetSidebarWidth(float Width);

        Vector2 GetPosition() const noexcept { return RoundToPixel(CurrentMin); }
        Vector2 GetSize() const noexcept;
        const std::string& GetTitle() const noexcept { return Title; }

        // Tinted with the accent color. Pass the texture's own size to keep it sharp.
        void SetLogo(std::uint32_t Texture, Vector2 Size);

        // Returns true if the mouse belongs to this window.
        bool HandleInput(bool CanStartInteraction);

        void Animate(float DeltaSeconds);

        void Draw(DrawList& List);

        bool IsInteracting() const noexcept { return Dragging || Resizing.Any() || ResizingSidebar; }
        bool IsAnimating() const noexcept { return Moving; }
        Input::CursorShape GetCursorShape() const noexcept { return Cursor; }

        const Style& GetStyle() const noexcept override { return Theme; }
        const Fonts& GetFonts() const noexcept override { return Typefaces; }
        Vector2 GetPopupLayerOrigin() const noexcept override { return GetPosition(); }
        Rect GetPopupArea() const noexcept override;
        void OpenPopup(std::shared_ptr<Popup> Opened) override;
        void ClosePopup(const void* Owner) override;
        void CloseAllPopups() override;
        bool IsPopupOpenFor(const void* Owner) const noexcept override;
        void ShowTooltip(const std::string& Text, Vector2 ScreenPoint) override;

    private:
        struct Section
        {
            std::unique_ptr<SubtabButton> Button;
            std::unique_ptr<Page> Content;
        };

        bool IsMoving() const noexcept { return CurrentMin != TargetMin || CurrentMax != TargetMax; }
        ResizeEdges FindResizeEdges(Vector2 Point) const noexcept;
        bool IsOverSidebarEdge(Vector2 Point) const noexcept;
        float ClampSidebarWidth(float Width) const noexcept;
        TabButton* FindTab(Vector2 ScreenPoint) noexcept;
        std::optional<std::size_t> FindSubtab(Vector2 ScreenPoint) const noexcept;
        std::vector<Section>& GetSections() noexcept { return Sections[static_cast<std::size_t>(ActiveTab)]; }
        const std::vector<Section>& GetSections() const noexcept
        {
            return Sections[static_cast<std::size_t>(ActiveTab)];
        }
        Page* GetActivePage() noexcept;
        std::size_t CountShownTabs(std::size_t Before = WindowTabCount) const noexcept; // those with pages
        void ShowActivePage();
        void ArrangeContent();
        void BeginInteraction(Vector2 Mouse, const ResizeEdges& Edges);
        void ResizeTarget(Vector2 Delta) noexcept;
        void KeepInside(Vector2& Min, Vector2& Max) const noexcept;
        Vector2 GetMinimumSize() const noexcept;
        void ApplyBounds();
        void Layout(Vector2 Size);
        void PlaceIndicators();
        void UpdateButtons(const TabButton* HoveredTab, std::optional<std::size_t> HoveredSubtab) noexcept;
        void CloseFrom(std::size_t Level);
        std::optional<std::size_t> FindPopup(Vector2 Point) const noexcept;
        void HandlePopups(Pointer& Mouse, std::optional<std::size_t> Under);

        static Vector2 RoundToPixel(Vector2 Point) noexcept;

        Style Theme;
        Fonts Typefaces;
        std::string Title;

        std::array<TabButton, WindowTabCount> Tabs;
        std::array<std::vector<Section>, WindowTabCount> Sections;
        std::vector<std::shared_ptr<Popup>> Popups; // each opened from the one before it
        std::vector<std::shared_ptr<Popup>> ClosingPopups;
        std::size_t OpeningLevel = 0;

        WindowTab ActiveTab = WindowTab::Debug;
        std::array<std::size_t, WindowTabCount> ActiveSubtabs{};
        // The underline's two ends. The trailing one lags, so it stretches.
        Eased TabSlot;
        Eased TabTrail;
        Eased SubtabSlot;
        Eased TooltipFade;

        // current and target corners
        Vector2 CurrentMin;
        Vector2 CurrentMax;
        Vector2 TargetMin;
        Vector2 TargetMax;

        Vector2 AreaMin{-1.0e6f, -1.0e6f};
        Vector2 AreaMax{1.0e6f, 1.0e6f};

        Eased SidebarSize;

        bool Dragging = false;
        bool ResizingSidebar = false;
        std::uint64_t ArrangedRevision = 0;
        bool Moving = false;
        ResizeEdges Resizing;
        Vector2 GrabPoint; // mouse and window corners when a drag started
        Vector2 GrabMin;
        Vector2 GrabMax;
        float GrabSidebarWidth = 0.f;
        Input::CursorShape Cursor = Input::CursorShape::Arrow;

        // indicators (window-local)
        Vector2 UnderlinePosition;
        Vector2 UnderlineExtent;
        Vector2 HighlightPosition;
        Vector2 HighlightSize;
        Vector2 MarkerPosition;
        Vector2 MarkerExtent;

        // tooltip
        std::string TooltipText;
        Vector2 TooltipSize;
        Vector2 TooltipPosition;

        // logo
        std::uint32_t LogoTexture = 0;
        Vector2 LogoSize;
    };

    class Context
    {
    public:
        explicit Context(const Fonts& DefaultTypefaces, Style DefaultStyle = Style::Dark());

        Window& AddWindow(std::string Title, Vector2 Position, Vector2 Size, Vector2 ViewportSize);
        void RemoveWindow(const Window& Target);
        void Clear() noexcept { Windows.clear(); }

        void Update(Vector2 ViewportSize);
        void Draw(DrawList& List);

        bool IsAnimating() const noexcept;

    private:
        using Clock = std::chrono::steady_clock;

        void StackWindows();

        Fonts Typefaces;
        Style Theme;
        std::vector<std::unique_ptr<Window>> Windows; // back to front
        Clock::time_point LastUpdate = Clock::now();
    };

    struct FrameStatistics
    {
        std::uint64_t RenderedFrames = 0;
        double SubmitMilliseconds = 0.0; // CPU time of the last frame
        std::size_t MemoryBytes = 0;
    };

    // FPS, frame time and memory in the top right, updated once a second.
    class StatsOverlay
    {
    public:
        StatsOverlay(Font& Typeface, Font& IconFont);

        void Update(const FrameStatistics& Statistics, float ViewportWidth);
        void Draw(DrawList& List);

        // so costly numbers are only gathered when needed
        bool IsRefreshDue() const noexcept;

    private:
        using Clock = std::chrono::steady_clock;

        void Refresh(const FrameStatistics& Statistics, double ElapsedSeconds);
        void Arrange(float ViewportWidth);

        Font& IconTypeface;
        Font& LabelTypeface;
        std::string FrameRate;
        std::string SubmitTime;
        std::string Memory;
        float PanelWidth = 0.f;
        Vector2 PanelPosition;
        Clock::time_point LastRefresh;
        std::uint64_t LastRenderedFrames = 0;
    };
} // namespace Immediate::Gui