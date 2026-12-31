#pragma once

// Panels: cards with collapsible, draggable headers, tabbed groups and a line
// chart, stacked into scrollable pages. Immediate-mode port of the retained
// renderer's panels: identical metrics and behavior, drawn into the DrawList
// each frame.

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ImmediateRenderer/GUI/Widgets.h"

namespace Immediate::Gui
{
    // A card with a header. Click the header to collapse it, drag it to move it.
    class Panel
    {
    public:
        virtual ~Panel() = default;
        Panel(const Panel&) = delete;
        Panel& operator=(const Panel&) = delete;

        const std::string& GetTitle() const noexcept { return Title; }

        ElementList& AddSettings();

        bool IsCollapsed() const noexcept { return Unfolded.Target == 0.f; }
        void SetCollapsed(bool Collapsed);

        float Resize(float Width);
        void Place(Vector2 NewPosition) noexcept { ScreenPosition = NewPosition; }

        Rect GetBounds() const noexcept;
        Rect GetHeaderArea() const noexcept;

        void HandleSettings(Pointer& Mouse);
        void UpdateSettings();

        void SetHeaderHovered(bool Hovered) noexcept { HeaderHover.Target = Hovered ? 1.f : 0.f; }
        void SetLifted(bool Lifted) noexcept { Lifted_ = Lifted; }
        bool IsLifted() const noexcept { return Lifted_; }

        bool AnimateHeader(float Fraction);

        virtual void HandleMouse(Pointer& Mouse) = 0;
        virtual void Update() {} // runs even while hidden
        virtual bool Animate(float Fraction) = 0;
        virtual void OnShown() {}

        void Draw(DrawList& List);

    protected:
        Panel(Surface& Host, std::string Title);

        // returns the body height
        virtual float LayoutBody(float Width) = 0;
        virtual void DrawBody(DrawList& List, Vector2 BodyOrigin) = 0;

        Rect GetBodyArea(const Rect& Local) const noexcept;
        Vector2 GetBodyOrigin() const noexcept;

        Surface& Host;
        std::string Title;
        Vector2 ScreenPosition;
        Vector2 Extent;
        Eased Unfolded{1.f, 1.f};
        Eased HeaderHover;
        std::unique_ptr<SettingsCog> Cog;
        bool Lifted_ = false;
    };

    class Group final : public Panel, public ElementList
    {
    public:
        Group(Surface& Host, std::string Title);

        // tabs go under the group's own elements
        ElementList& AddTab(std::string Name);

        std::size_t GetActiveTab() const noexcept { return ActiveTab; }
        void SetActiveTab(std::size_t Index);

        void HandleMouse(Pointer& Mouse) override;
        void Update() override;
        bool Animate(float Fraction) override;

    private:
        struct Tab
        {
            std::string Name;
            std::unique_ptr<ElementList> Content;
            Eased Hover;
            Eased Chosen;
        };

        float LayoutBody(float Width) override;
        void DrawBody(DrawList& List, Vector2 BodyOrigin) override;

        std::vector<Tab> Tabs;
        std::size_t ActiveTab = 0;
        float StripTop = 0.f;
        float StripWidth = 0.f;
        Eased Slot;
        Eased Entrance;
        Eased Height;
    };

    struct ChartSeries
    {
        std::string Name;
        std::vector<float> Values; // one per category
    };

    // Click a legend entry to hide its line.
    class LineChart final : public Panel
    {
    public:
        LineChart(Surface& Host, std::string Title, std::vector<std::string> Categories,
                  std::vector<ChartSeries> Series, float PlotHeight);

        void SetAxisTitles(std::string Horizontal, std::string Vertical);

        // pass Animated = false for streaming data
        void SetValues(const std::vector<std::vector<float>>& Values, bool Animated = true);
        void SetSeriesShown(std::size_t Index, bool Shown);
        bool IsSeriesShown(std::size_t Index) const noexcept
        {
            return Index < Lines.size() && Lines[Index].Opacity.Target > 0.f;
        }

        void HandleMouse(Pointer& Mouse) override;
        bool Animate(float Fraction) override;
        void OnShown() override;

    private:
        struct Line
        {
            ChartSeries Data;
            std::vector<float> Shown; // eases towards Data
            Eased Opacity;
            float LegendLeft = 0.f;
            float LegendTop = 0.f;
            float LegendWidth = 0.f;
            float NameWidth = 0.f;
        };

        float LayoutBody(float Width) override;
        void DrawBody(DrawList& List, Vector2 BodyOrigin) override;
        void UpdateRange(bool Animated);
        void ShowReadout();
        float GetColumn(std::size_t Index) const noexcept;

        std::vector<std::string> Categories;
        std::vector<Line> Lines;
        std::string HorizontalTitle;
        std::string VerticalTitle;
        float PlotHeight = 160.f;
        float Width = 0.f;
        Rect Area; // in body coordinates
        float GridInterval = 1.f;
        std::optional<std::size_t> Hovered;
        Eased Ceiling; // top of the y axis
        Eased Growth;
        Eased Readout;
        Vector2 ReadoutSize;
        Vector2 ReadoutAt;
        Vector2 ReadoutGoal;
    };

    // Panels in columns. Scrolls when they don't fit.
    class Page
    {
    public:
        static constexpr std::size_t FullWidth = static_cast<std::size_t>(-1);

        explicit Page(Surface& Host);
        Page(const Page&) = delete;
        Page& operator=(const Page&) = delete;

        // a maximum; narrow windows use fewer
        void SetColumns(std::size_t Count);

        Group& AddGroup(std::string Title, std::size_t Column = 0);
        LineChart& AddLineChart(std::string Title, std::vector<std::string> Categories, std::vector<ChartSeries> Series,
                                std::size_t Column = FullWidth, float PlotHeight = 160.f);

        void SetShown(bool Show);
        bool IsShown() const noexcept { return Shown; }
        void Arrange(Vector2 Position, Vector2 Size);
        void HandleMouse(Pointer& Mouse);
        void Update();
        bool Animate(float Fraction);
        void Draw(DrawList& List);

    private:
        struct Entry
        {
            std::unique_ptr<Panel> Content;
            std::size_t Column = 0;
            Vector2 Slot; // where it goes
            float Width = 0.f;
            float Height = 0.f;
            Eased ShiftX; // what's left to animate after a move
            Eased ShiftY;
        };

        template <typename Kind, typename... Arguments> Kind& Place(std::unique_ptr<Kind> Added, std::size_t Column)
        {
            Kind& Result = *Added;
            Entry& Placed = Panels.emplace_back();
            Placed.Content = std::move(Added);
            Placed.Column = Column;
            Host.InvalidateLayout();
            return Result;
        }

        void ComputeSlots();
        void PlacePanels();
        void DragPanel(Vector2 Mouse);
        void Release(Vector2 Mouse);
        Vector2 GetSheetOrigin() const noexcept;
        void ApplyScroll();
        float GetLongestScroll() const noexcept;
        Rect GetScreenArea() const noexcept;

        Surface& Host;
        std::size_t Columns = 2;
        Vector2 RootPosition;
        Vector2 SheetPosition;
        Vector2 Size;
        float ContentHeight = 0.f;
        bool Shown = false;
        bool DraggingThumb = false;
        float ThumbGrab = 0.f;
        std::size_t Fitting = 1; // columns that fit right now
        float ColumnWidth = 0.f;
        std::optional<std::size_t> Grabbed;
        bool Carried = false; // dragged, not just pressed
        Vector2 GrabbedAt;
        Vector2 GrabOffset;
        Vector2 CarriedPosition;
        Eased Scroll;
        Eased Entrance;
        Eased ThumbHover;
        struct ThumbStateInfo
        {
            bool Visible = false;
            Vector2 Position;
            Vector2 Size;
        };
        ThumbStateInfo ThumbState;
        std::vector<Entry> Panels;
    };
} // namespace Immediate::Gui