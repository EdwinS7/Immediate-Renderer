#include "ImmediateRenderer/GUI/Gui.h"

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
        constexpr float TabWidth = 36.f;
        constexpr float TabPadding = 6.f;

        char32_t GetTabIcon(WindowTab Kind) noexcept
        {
            switch (Kind)
            {
            case WindowTab::Demo: return Icons::LayoutGrid;
            case WindowTab::Debug: return Icons::Bug;
            case WindowTab::Settings: return Icons::Settings;
            default: return Icons::Search;
            }
        }
    } // namespace

    TabButton::TabButton(const Style& WindowStyle, WindowTab Kind)
        : Kind(Kind),
          ActiveColor(WindowStyle.Accent),
          HoveredColor(WindowStyle.IconHovered),
          InactiveColor(WindowStyle.IconInactive),
          Height(WindowStyle.HeaderHeight)
    {
    }

    void TabButton::SetState(bool Active, bool Hovered) noexcept
    {
        Selection.Target = Active ? 1.f : 0.f;
        Hover.Target = Hovered ? 1.f : 0.f;
    }

    void TabButton::Animate(float Fraction)
    {
        if (!IsAnimating())
            return;

        Hover.Step(Fraction);
        Selection.Step(Fraction);
    }

    bool TabButton::Contains(Vector2 ScreenPoint) const noexcept
    {
        // Position_ is window-local; the caller converts screen to local.
        return Rect::FromPositionSize(Position_, {TabWidth, Height}).Contains(ScreenPoint);
    }

    namespace
    {
        constexpr float SubtabHeight = 44.f;
        constexpr float SubtabPadding = 12.f;
    } // namespace

    SubtabButton::SubtabButton(const Style& WindowStyle, const Fonts& Typefaces, std::string Name, std::string Summary)
        : ActiveColor(WindowStyle.TextPrimary),
          InactiveColor(WindowStyle.TextSecondary),
          Name(std::move(Name)),
          Summary(std::move(Summary)),
          Size{WindowStyle.SidebarWidth, SubtabHeight}
    {
        NameWidth = MeasureText(Typefaces.Title, Name);
        SummaryWidth = MeasureText(Typefaces.Description, Summary);
    }

    float SubtabButton::GetContentWidth() const noexcept
    {
        return std::max(NameWidth, SummaryWidth) + SubtabPadding * 2.f;
    }

    void SubtabButton::SetState(bool Active, bool Hovered) noexcept
    {
        Selection.Target = Active ? 1.f : 0.f;
        Hover.Target = Hovered ? 1.f : 0.f;
    }

    void SubtabButton::Animate(float Fraction)
    {
        if (!IsAnimating())
            return;

        Hover.Step(Fraction);
        Selection.Step(Fraction);
    }

    bool SubtabButton::Contains(Vector2 ScreenPoint) const noexcept
    {
        // Position_ is window-local; the caller converts screen to local.
        return Rect::FromPositionSize(Position_, Size).Contains(ScreenPoint);
    }

    namespace
    {
        constexpr float MinimumWidth = 360.f;
        constexpr float MinimumHeight = 200.f;
        constexpr float SnapDistanceSquared = 0.25f; // half a pixel

        constexpr float UnderlineWidth = 20.f;
        constexpr float UnderlineHeight = 2.f;
        constexpr float UnderlineGlowSpread = 9.f;
        constexpr float UnderlineGlowOpacity = 0.5f;
        constexpr float TrailSpeed = 0.55f;          // the underline's trailing end is slower
        constexpr float MinimumContentWidth = 200.f; // the sidebar leaves at least this much for content
        constexpr float SidebarGrabMargin = 4.f;
        constexpr float LogoLeft = 12.f; // lines up with the sidebar text
        constexpr float PopupDepth = 50.f;
        constexpr float TooltipDepth = 60.f;
        constexpr float TooltipWidth = 220.f;
        constexpr float TooltipPadding = 7.f;

        std::string WrapText(Font& Typeface, const std::string& Text, float Width)
        {
            std::string Result;
            std::string Line;
            std::size_t Start = 0;
            while (Start < Text.size())
            {
                const std::size_t End = std::min(Text.find(' ', Start), Text.size());
                const std::string Word = Text.substr(Start, End - Start);
                Start = End + 1;

                if (!Line.empty() && MeasureText(Typeface, Line + " " + Word) > Width)
                {
                    Result += Line + "\n";
                    Line.clear();
                }
                Line += (Line.empty() ? "" : " ") + Word;
            }
            return Result + Line;
        }

        Input::CursorShape ToCursorShape(const ResizeEdges& Edges) noexcept
        {
            const bool Horizontal = Edges.Left || Edges.Right;
            const bool Vertical = Edges.Top || Edges.Bottom;

            if (Horizontal && Vertical)
            {
                // top-left and bottom-right share a diagonal
                return Edges.Left == Edges.Top ? Input::CursorShape::ResizeDiagonalDown
                                               : Input::CursorShape::ResizeDiagonalUp;
            }
            if (Horizontal)
                return Input::CursorShape::ResizeHorizontal;
            if (Vertical)
                return Input::CursorShape::ResizeVertical;
            return Input::CursorShape::Arrow;
        }

        Vector2 Approach(Vector2 From, Vector2 To, float Fraction) noexcept
        {
            const Vector2 Next = From.Lerp(To, Fraction);
            return (To - Next).LengthSquared() < SnapDistanceSquared ? To : Next;
        }
    } // namespace

    Vector2 Window::RoundToPixel(Vector2 Point) noexcept
    {
        return {std::round(Point.X), std::round(Point.Y)};
    }

    Window::Window(const Fonts& DefaultTypefaces, const Style& WindowStyle, std::string WindowTitle,
                   Vector2 InitialPosition, Vector2 InitialSize)
        : Theme(WindowStyle),
          Typefaces(DefaultTypefaces),
          Title(std::move(WindowTitle)),
          Tabs{TabButton(Theme, WindowTab::Demo), TabButton(Theme, WindowTab::Debug),
               TabButton(Theme, WindowTab::Settings), TabButton(Theme, WindowTab::Search)}
    {
        CurrentMin = TargetMin = InitialPosition;
        CurrentMax = TargetMax = InitialPosition + InitialSize;
        SidebarSize.Reset(Theme.SidebarWidth);
        TabSlot.Reset(static_cast<float>(ActiveTab));
        TabTrail.Reset(TabSlot.Value);
        Layout(InitialSize);

        // no animation the first time
        UpdateButtons(nullptr, std::nullopt);
        for (TabButton& Tab : Tabs)
            Tab.Animate(1.f);
        ShowActivePage();
    }

    Page& Window::AddPage(WindowTab Tab, std::string Name, std::string Summary)
    {
        std::vector<Section>& Target = Sections[static_cast<std::size_t>(Tab)];
        Section& Added = Target.emplace_back();
        Added.Button = std::make_unique<SubtabButton>(Theme, Typefaces, std::move(Name), std::move(Summary));
        Added.Content = std::make_unique<Page>(*this);

        // The first page decides which tab the window opens on.
        if (GetSections().empty())
        {
            ActiveTab = Tab;
            SubtabSlot.Reset(0.f);
        }
        TabSlot.Reset(static_cast<float>(CountShownTabs(static_cast<std::size_t>(ActiveTab))));
        TabTrail.Reset(TabSlot.Value);

        Layout(GetSize());
        UpdateButtons(nullptr, std::nullopt);
        Added.Button->Animate(1.f);
        ShowActivePage();
        return *Added.Content;
    }

    std::size_t Window::CountShownTabs(std::size_t Before) const noexcept
    {
        std::size_t Count = 0;
        for (std::size_t Tab = 0; Tab < Before; ++Tab)
            Count += Sections[Tab].empty() ? 0 : 1;
        return Count;
    }

    Page* Window::GetActivePage() noexcept
    {
        std::vector<Section>& Active = GetSections();
        const std::size_t Index = GetActiveSubtab();
        return Index < Active.size() ? Active[Index].Content.get() : nullptr;
    }

    void Window::ShowActivePage()
    {
        const Page* const Active = GetActivePage();
        for (std::size_t Tab = 0; Tab < Sections.size(); ++Tab)
        {
            for (const Section& Each : Sections[Tab])
            {
                Each.Button->SetShown(Tab == static_cast<std::size_t>(ActiveTab));
                Each.Content->SetShown(Each.Content.get() == Active);
            }
        }
        for (std::size_t Tab = 0; Tab < Tabs.size(); ++Tab)
            Tabs[Tab].SetShown(!Sections[Tab].empty());

        InvalidateLayout();
    }

    void Window::ArrangeContent()
    {
        if (ArrangedRevision == GetLayoutRevision())
            return;
        ArrangedRevision = GetLayoutRevision();

        const float Left = GetSidebarWidth();
        const float Top = Theme.HeaderHeight + Theme.SeparatorThickness;
        const Vector2 Room =
            Vector2{GetSize().X - Left - Theme.WindowStrokeThickness, GetSize().Y - Theme.FooterHeight - Top}.Max({});
        const Vector2 Origin = GetPosition() + Vector2{Left, Top};
        if (Page* const Active = GetActivePage())
            Active->Arrange(Origin, Room);
    }

    void Window::Layout(Vector2 Size)
    {
        const float HeaderHeight = Theme.HeaderHeight;
        const float Line = Theme.SeparatorThickness;

        const float SidebarWidth = GetSidebarWidth();

        float TabLeft = Size.X - TabPadding - TabWidth * static_cast<float>(CountShownTabs());
        for (std::size_t Tab = 0; Tab < Tabs.size(); ++Tab)
        {
            if (Sections[Tab].empty())
                continue;
            Tabs[Tab].SetPosition({TabLeft, 0.f});
            TabLeft += TabWidth;
        }

        HighlightSize = {SidebarWidth - Line, SubtabHeight};
        float Top = HeaderHeight + Line;
        for (const std::vector<Section>& Listed : Sections)
        {
            float Row = Top;
            for (const Section& Each : Listed)
            {
                Each.Button->SetPosition({0.f, Row});
                Each.Button->SetWidth(SidebarWidth);
                Row += SubtabHeight;
            }
        }

        PlaceIndicators();
        InvalidateLayout();
    }

    void Window::PlaceIndicators()
    {
        const float TabsLeft = GetSize().X - TabPadding - TabWidth * static_cast<float>(CountShownTabs());
        const float Left = std::min(TabSlot.Value, TabTrail.Value);
        const float Right = std::max(TabSlot.Value, TabTrail.Value);
        UnderlineExtent = {UnderlineWidth + std::round((Right - Left) * TabWidth), UnderlineHeight};
        const float Middle = TabsLeft + TabWidth * ((Left + Right) * 0.5f + 0.5f);
        UnderlinePosition = {std::round(Middle - UnderlineExtent.X * 0.5f), Theme.HeaderHeight - UnderlineHeight};

        const float Top = std::round(Theme.HeaderHeight + Theme.SeparatorThickness + SubtabHeight * SubtabSlot.Value);
        HighlightPosition = {0.f, Top};
        MarkerPosition = {Theme.WindowStrokeThickness, Top}; // next to the outline, not under it
        MarkerExtent = {SelectionMarkerWidth, SubtabHeight};
    }

    float Window::ClampSidebarWidth(float Width) const noexcept
    {
        float Minimum = Theme.MinimumSidebarWidth;
        // all tabs count, so switching doesn't change the width
        for (const std::vector<Section>& Listed : Sections)
        {
            for (const Section& Each : Listed)
                Minimum = std::max(Minimum, Each.Button->GetContentWidth());
        }

        const float Room = std::min(Theme.MaximumSidebarWidth, GetSize().X - MinimumContentWidth);
        return std::clamp(Width, Minimum, std::max(Minimum, Room));
    }

    float Window::GetSidebarWidth() const noexcept
    {
        return std::round(ClampSidebarWidth(SidebarSize.Value));
    }

    void Window::SetSidebarWidth(float Width)
    {
        SidebarSize.Value = SidebarSize.Target = ClampSidebarWidth(Width);
        Layout(GetSize());
    }

    bool Window::IsOverSidebarEdge(Vector2 Point) const noexcept
    {
        const Vector2 Position = GetPosition();
        const float Edge = Position.X + GetSidebarWidth();
        return std::abs(Point.X - Edge) <= SidebarGrabMargin && Point.Y >= Position.Y + Theme.HeaderHeight &&
               Point.Y < Position.Y + GetSize().Y - Theme.FooterHeight;
    }

    void Window::SetLogo(std::uint32_t Texture, Vector2 Size)
    {
        LogoTexture = Texture;
        LogoSize = Size;
    }

    void Window::SetActiveTab(WindowTab Tab)
    {
        if (Tab == ActiveTab)
            return;
        ActiveTab = Tab;
        TabSlot.Target = static_cast<float>(CountShownTabs(static_cast<std::size_t>(Tab)));
        TabTrail.Target = TabSlot.Target;
        SubtabSlot.Target = static_cast<float>(GetActiveSubtab());
        CloseAllPopups();
        ShowActivePage();
    }

    std::size_t Window::GetActiveSubtab() const noexcept
    {
        return ActiveSubtabs[static_cast<std::size_t>(ActiveTab)];
    }

    void Window::SetActiveSubtab(std::size_t Index)
    {
        if (Index >= GetSections().size() || Index == GetActiveSubtab())
            return;
        ActiveSubtabs[static_cast<std::size_t>(ActiveTab)] = Index;
        SubtabSlot.Target = static_cast<float>(Index);
        CloseAllPopups();
        ShowActivePage();
    }

    void Window::UpdateButtons(const TabButton* HoveredTab, std::optional<std::size_t> HoveredSubtab) noexcept
    {
        for (std::size_t Index = 0; Index < Tabs.size(); ++Index)
            Tabs[Index].SetState(Index == static_cast<std::size_t>(ActiveTab), HoveredTab == &Tabs[Index]);

        std::vector<Section>& Listed = GetSections();
        for (std::size_t Index = 0; Index < Listed.size(); ++Index)
            Listed[Index].Button->SetState(Index == GetActiveSubtab(), HoveredSubtab == Index);
    }

    Rect Window::GetPopupArea() const noexcept
    {
        return Rect::FromPositionSize(AreaMin, AreaMax - AreaMin);
    }

    void Window::CloseFrom(std::size_t Level)
    {
        while (Popups.size() > Level)
        {
            Popups.back()->Close();
            ClosingPopups.push_back(std::move(Popups.back())); // rolls up while the next one opens
            Popups.pop_back();
        }
    }

    void Window::OpenPopup(std::shared_ptr<Popup> Opened)
    {
        CloseFrom(OpeningLevel);
        std::erase(ClosingPopups, Opened); // might still be closing from last time
        Popups.push_back(std::move(Opened));
    }

    void Window::ClosePopup(const void* Owner)
    {
        for (std::size_t Level = 0; Level < Popups.size(); ++Level)
        {
            if (Popups[Level]->GetOwner() == Owner)
                return CloseFrom(Level);
        }
    }

    void Window::CloseAllPopups()
    {
        CloseFrom(0);
    }

    bool Window::IsPopupOpenFor(const void* Owner) const noexcept
    {
        return std::ranges::any_of(Popups, [Owner](const std::shared_ptr<Popup>& Each) {
            return Each->GetOwner() == Owner && !Each->IsClosing();
        });
    }

    std::optional<std::size_t> Window::FindPopup(Vector2 Point) const noexcept
    {
        for (std::size_t Level = Popups.size(); Level > 0; --Level)
        {
            if (Popups[Level - 1]->GetBounds().Contains(Point))
                return Level - 1;
        }
        return std::nullopt;
    }

    // A click closes the popups above it, and if that closed anything it does nothing else.
    void Window::HandlePopups(Pointer& Mouse, std::optional<std::size_t> Under)
    {
        const std::size_t Keep = Under ? *Under + 1 : 0;
        const bool Clicked = Input::WasKeyPressed(Input::MouseLeft) || Input::WasKeyPressed(Input::MouseRight);
        if (Clicked && Popups.size() > Keep)
        {
            CloseFrom(Keep);
            Mouse.Pressed = false;
            Mouse.SecondaryPressed = false;
        }

        const std::vector<std::shared_ptr<Popup>> Open = Popups; // handling one can open another
        for (std::size_t Level = 0; Level < Open.size(); ++Level)
        {
            Pointer Seen = Mouse;
            if (Under != Level)
            {
                // drags carry on, only the top one gets new input
                Seen.Hovering = false;
                Seen.Pressed = false;
                Seen.SecondaryPressed = false;
                Seen.Scroll = 0.f;
            }
            OpeningLevel = Level + 1;
            Open[Level]->HandleMouse(Seen);
            Mouse.WantsTextCursor |= Seen.WantsTextCursor;
        }
        OpeningLevel = 0;

        // e.g. a list after picking
        for (std::size_t Level = 0; Level < Popups.size(); ++Level)
        {
            if (Popups[Level]->IsClosing())
            {
                CloseFrom(Level);
                break;
            }
        }

        if (Under)
        {
            Mouse.Hovering = false;
            Mouse.Pressed = false;
            Mouse.SecondaryPressed = false;
            Mouse.Scroll = 0.f;
        }
    }

    void Window::ShowTooltip(const std::string& Text, Vector2 ScreenPoint)
    {
        TooltipText = WrapText(Typefaces.Text, Text, TooltipWidth);

        // pad evenly around the capitals
        Font& Typeface = Typefaces.Text;
        const auto Lines = static_cast<float>(std::ranges::count(TooltipText, '\n'));
        float Widest = 0.f;
        {
            std::string Line;
            for (const char Each : TooltipText)
            {
                if (Each == '\n')
                {
                    Widest = std::max(Widest, MeasureText(Typeface, Line));
                    Line.clear();
                }
                else
                    Line += Each;
            }
            Widest = std::max(Widest, MeasureText(Typeface, Line));
        }

        const float Height = Typeface.GetCapHeight() + Lines * Typeface.GetLineAdvance() + TooltipPadding * 2.f + 1.f;
        TooltipSize = {Widest + TooltipPadding * 2.f, std::round(Height)};

        const Vector2 Corner = ScreenPoint.Min(AreaMax - TooltipSize).Max(AreaMin);
        TooltipPosition = Vector2{std::round(Corner.X), std::round(Corner.Y)} - GetPosition();
        TooltipFade.Target = 1.f;
    }

    TabButton* Window::FindTab(Vector2 ScreenPoint) noexcept
    {
        const Vector2 Local = ScreenPoint - GetPosition();
        for (TabButton& Tab : Tabs)
        {
            if (Tab.IsShown() && Tab.Contains(Local))
                return &Tab;
        }
        return nullptr;
    }

    std::optional<std::size_t> Window::FindSubtab(Vector2 ScreenPoint) const noexcept
    {
        const Vector2 Local = ScreenPoint - GetPosition();
        const std::vector<Section>& Listed = GetSections();
        for (std::size_t Index = 0; Index < Listed.size(); ++Index)
        {
            if (Listed[Index].Button->Contains(Local))
                return Index;
        }
        return std::nullopt;
    }

    Vector2 Window::GetMinimumSize() const noexcept
    {
        return {MinimumWidth, MinimumHeight};
    }

    void Window::SetViewport(Vector2 Size)
    {
        const Vector2 Border{Theme.WindowStrokeThickness, Theme.WindowStrokeThickness};
        AreaMin = Border;
        AreaMax = Size - Border;

        // a smaller viewport pushes the window back in right away
        KeepInside(TargetMin, TargetMax);
        KeepInside(CurrentMin, CurrentMax);
        ApplyBounds();
    }

    // shrink if needed, then move inside
    void Window::KeepInside(Vector2& Min, Vector2& Max) const noexcept
    {
        const Vector2 Size = (Max - Min).Min((AreaMax - AreaMin).Max(GetMinimumSize()));
        Min = Min.Min(AreaMax - Size).Max(AreaMin);
        Max = Min + Size;
    }

    void Window::SetPosition(Vector2 NewPosition)
    {
        const Vector2 Size = TargetMax - TargetMin;
        TargetMin = NewPosition;
        TargetMax = NewPosition + Size;
        KeepInside(TargetMin, TargetMax);
        CurrentMin = TargetMin;
        CurrentMax = TargetMax;
        ApplyBounds();
    }

    void Window::SetSize(Vector2 NewSize)
    {
        TargetMax = TargetMin + NewSize;
        KeepInside(TargetMin, TargetMax);
        CurrentMin = TargetMin;
        CurrentMax = TargetMax;
        ApplyBounds();
    }

    ResizeEdges Window::FindResizeEdges(Vector2 Point) const noexcept
    {
        ResizeEdges Edges;
        const Rect Bounds = Rect::FromPositionSize(GetPosition(), GetSize());
        if (!Bounds.Inflate(Theme.ResizeMargin).Contains(Point))
            return Edges;

        const float Right = Bounds.X + Bounds.Width;
        const float Bottom = Bounds.Y + Bounds.Height;
        const float Margin = Theme.ResizeMargin;
        Edges.Left = Point.X <= Bounds.X + Margin;
        Edges.Top = Point.Y <= Bounds.Y + Margin;
        Edges.Right = Point.X >= Right - Margin;
        Edges.Bottom = Point.Y >= Bottom - Margin;

        // near a corner, take both edges
        const bool OnSide = Edges.Left || Edges.Right;
        const bool OnTopOrBottom = Edges.Top || Edges.Bottom;
        const float Corner = Theme.CornerGrabSize;
        if (OnSide)
        {
            Edges.Top |= Point.Y <= Bounds.Y + Corner;
            Edges.Bottom |= Point.Y >= Bottom - Corner;
        }
        if (OnTopOrBottom)
        {
            Edges.Left |= Point.X <= Bounds.X + Corner;
            Edges.Right |= Point.X >= Right - Corner;
        }
        return Edges;
    }

    void Window::BeginInteraction(Vector2 Mouse, const ResizeEdges& Edges)
    {
        const Rect Header = Rect::FromPositionSize(GetPosition(), {GetSize().X, Theme.HeaderHeight});
        if (!Edges.Any() && !Header.Contains(Mouse))
            return;

        Resizing = Edges;
        Dragging = !Edges.Any();

        // start from what's on screen, not an unfinished animation
        GrabPoint = Mouse;
        GrabMin = CurrentMin = TargetMin = GetPosition();
        GrabMax = CurrentMax = TargetMax = GetPosition() + GetSize();
    }

    void Window::ResizeTarget(Vector2 Delta) noexcept
    {
        const Vector2 Minimum = GetMinimumSize();

        // only the grabbed edges move
        if (Resizing.Left)
            TargetMin.X = std::max(std::min(GrabMin.X + Delta.X, GrabMax.X - Minimum.X), AreaMin.X);
        if (Resizing.Top)
            TargetMin.Y = std::max(std::min(GrabMin.Y + Delta.Y, GrabMax.Y - Minimum.Y), AreaMin.Y);
        if (Resizing.Right)
            TargetMax.X = std::min(std::max(GrabMax.X + Delta.X, GrabMin.X + Minimum.X), AreaMax.X);
        if (Resizing.Bottom)
            TargetMax.Y = std::min(std::max(GrabMax.Y + Delta.Y, GrabMin.Y + Minimum.Y), AreaMax.Y);
    }

    bool Window::HandleInput(bool CanStartInteraction)
    {
        ArrangeContent();

        const Vector2 Mouse = Input::GetCursorPosition();
        const std::optional<std::size_t> Under =
            CanStartInteraction && !IsInteracting() ? FindPopup(Mouse) : std::nullopt;
        const bool OverPopup = Under.has_value();
        const ResizeEdges Hovered = CanStartInteraction && !OverPopup ? FindResizeEdges(Mouse) : ResizeEdges{};
        const bool OverWindow = CanStartInteraction && (OverPopup || Hovered.Any() ||
                                                        Rect::FromPositionSize(GetPosition(), GetSize()).Contains(Mouse));

        if (!Input::IsKeyDown(Input::MouseLeft))
        {
            Dragging = false;
            Resizing = {};
            ResizingSidebar = false;
        }

        Pointer Pointed;
        Pointed.Position = Mouse;
        Pointed.Hovering = OverWindow && !IsInteracting();
        Pointed.Pressed = OverWindow && Input::WasKeyPressed(Input::MouseLeft);
        Pointed.Held = Input::IsKeyDown(Input::MouseLeft);
        Pointed.SecondaryPressed = OverWindow && Input::WasKeyPressed(Input::MouseRight);
        Pointed.Scroll = OverWindow ? Input::GetScroll() : 0.f;

        // any click drops keyboard focus; the clicked element takes it back below
        if (Input::WasKeyPressed(Input::MouseLeft))
            SetKeyboardOwner(nullptr);
        TooltipFade.Target = 0.f;

        HandlePopups(Pointed, Under);

        const bool Free = OverWindow && !OverPopup && !Hovered.Any() && !IsInteracting();
        const bool OverSidebarEdge = Free && IsOverSidebarEdge(Mouse);
        const bool ButtonsUsable = Free && !OverSidebarEdge;
        TabButton* const HoveredTab = ButtonsUsable ? FindTab(Mouse) : nullptr;
        const std::optional<std::size_t> HoveredSubtab = ButtonsUsable ? FindSubtab(Mouse) : std::nullopt;

        if (Page* const Active = GetActivePage())
        {
            const bool Hovering = Pointed.Hovering;
            Pointed.Hovering = Hovering && !Hovered.Any() && !OverSidebarEdge;
            Active->HandleMouse(Pointed);
            Pointed.Hovering = Hovering;
        }

        if (Pointed.Pressed)
        {
            if (HoveredTab)
                SetActiveTab(static_cast<WindowTab>(HoveredTab - Tabs.data()));
            else if (HoveredSubtab)
                SetActiveSubtab(*HoveredSubtab);
            else if (OverSidebarEdge)
            {
                ResizingSidebar = true;
                GrabPoint = Mouse;
                GrabSidebarWidth = GetSidebarWidth();
                SidebarSize.Reset(GrabSidebarWidth);
                CloseAllPopups();
            }
            else
            {
                BeginInteraction(Mouse, Hovered);
                if (Resizing.Any())
                    CloseAllPopups();
            }
        }

        if (Dragging)
        {
            const Vector2 Moved = Mouse - GrabPoint;
            TargetMin = GrabMin + Moved;
            TargetMax = GrabMax + Moved;
            KeepInside(TargetMin, TargetMax);
        }
        else if (Resizing.Any())
        {
            ResizeTarget(Mouse - GrabPoint);
        }
        else if (ResizingSidebar)
        {
            SidebarSize.Target = ClampSidebarWidth(GrabSidebarWidth + Mouse.X - GrabPoint.X);
        }

        Cursor = ToCursorShape(Resizing.Any() ? Resizing : Hovered);
        if (Dragging)
            Cursor = Input::CursorShape::Arrow;
        else if (OverSidebarEdge || ResizingSidebar)
            Cursor = Input::CursorShape::ResizeHorizontal;
        else if (Pointed.WantsTextCursor && !IsInteracting())
            Cursor = Input::CursorShape::Text;

        UpdateButtons(HoveredTab, HoveredSubtab);

        // keybinds work on hidden pages too
        for (const std::vector<Section>& Listed : Sections)
        {
            for (const Section& Each : Listed)
                Each.Content->Update();
        }

        return IsInteracting() || OverWindow;
    }

    void Window::Animate(float DeltaSeconds)
    {
        // same speed at any frame rate
        const auto Ease = [DeltaSeconds](float Speed) {
            return Speed > 0.f ? 1.f - std::exp(-Speed * DeltaSeconds) : 1.f;
        };
        const float Fraction = Ease(Theme.SelectionSpeed);
        bool Changed = false;

        for (TabButton& Tab : Tabs)
        {
            Changed |= Tab.IsAnimating();
            Tab.Animate(Fraction);
        }
        for (const Section& Each : GetSections())
        {
            Changed |= Each.Button->IsAnimating();
            Each.Button->Animate(Fraction);
        }

        if (!TabSlot.IsSettled() || !TabTrail.IsSettled() || !SubtabSlot.IsSettled())
        {
            TabSlot.Step(Fraction);
            TabTrail.Step(1.f - std::pow(1.f - Fraction, TrailSpeed));
            SubtabSlot.Step(Fraction);
            PlaceIndicators();
            Changed = true;
        }

        const float Follow = Ease(Theme.AnimationSpeed);
        if (SidebarSize.Step(Follow))
        {
            Layout(GetSize());
            Changed = true;
        }

        if (IsMoving())
        {
            CurrentMin = Approach(CurrentMin, TargetMin, Follow);
            CurrentMax = Approach(CurrentMax, TargetMax, Follow);
            ApplyBounds();
            Changed = true;
        }

        ArrangeContent();
        if (Page* const Active = GetActivePage())
            Changed |= Active->Animate(Fraction);

        for (const std::shared_ptr<Popup>& Each : Popups)
            Changed |= Each->Animate(Fraction);
        for (const std::shared_ptr<Popup>& Closing : ClosingPopups)
            Changed |= Closing->Animate(Fraction);
        std::erase_if(ClosingPopups, [](const std::shared_ptr<Popup>& Closing) { return Closing->IsFinished(); });

        if (TooltipFade.Step(Fraction))
            Changed = true;

        ArrangeContent();
        Moving = Changed || IsMoving();
    }

    // round edges, not size, so a still edge doesn't jitter
    void Window::ApplyBounds()
    {
        const Vector2 Position = RoundToPixel(CurrentMin);
        Layout(RoundToPixel(CurrentMax) - Position);
    }

    Vector2 Window::GetSize() const noexcept
    {
        return RoundToPixel(CurrentMax) - RoundToPixel(CurrentMin);
    }

    void Window::Draw(DrawList& List)
    {
        const Vector2 Position = GetPosition();
        const Vector2 Size = GetSize();
        const float HeaderHeight = Theme.HeaderHeight;
        const float FooterTop = Size.Y - Theme.FooterHeight;
        const float Line = Theme.SeparatorThickness;
        const float SidebarWidth = GetSidebarWidth();

        // frame
        DrawRectangle(List, Rect::FromPositionSize(Position, Size), Theme.WindowBackground, Theme.WindowRounding);

        // logo, in the header
        if (LogoTexture != 0)
        {
            const Vector2 Spot{LogoLeft, std::round((HeaderHeight - LogoSize.Y) * 0.5f)};
            List.AddTexturedQuad(Rect::FromPositionSize(Position + Spot, LogoSize), LogoTexture, {0.f, 0.f},
                                 {1.f, 1.f}, Theme.Accent);
        }

        // header and footer
        DrawGradient(List, Rect::FromPositionSize(Position, {Size.X, HeaderHeight}), Theme.HeaderTop,
                     Theme.ChromeBackground, GradientDirection::Vertical, Theme.WindowRounding, CornerFlags::Top);
        DrawRectangle(List, Rect::FromPositionSize(Position + Vector2{0.f, HeaderHeight},
                                                   {SidebarWidth, FooterTop - HeaderHeight}),
                      Theme.ChromeBackground);
        DrawGradient(List, Rect::FromPositionSize(Position + Vector2{0.f, FooterTop}, {Size.X, Theme.FooterHeight}),
                     Theme.ChromeBackground, Theme.FooterBottom, GradientDirection::Vertical, Theme.WindowRounding,
                     CornerFlags::Bottom);

        // separators
        DrawRectangle(List, Rect::FromPositionSize(Position + Vector2{0.f, HeaderHeight}, {Size.X, Line}),
                      Theme.Separator);
        DrawRectangle(List, Rect::FromPositionSize(Position + Vector2{SidebarWidth - Line, HeaderHeight},
                                                   {Line, FooterTop - HeaderHeight}),
                      Theme.Separator);
        DrawRectangle(List, Rect::FromPositionSize(Position + Vector2{0.f, FooterTop}, {Size.X, Line}),
                      Theme.Separator);

        // accent line and its glow
        DrawGlow(List, Position + Vector2{AccentGlowSpread, HeaderHeight},
                 {Size.X - AccentGlowSpread * 2.f, Line}, WithAlpha(Theme.Accent, 0.f),
                 WithAlpha(Theme.Accent, AccentGlowOpacity), AccentGlowSpread);
        DrawGradient(List, Rect::FromPositionSize(Position + Vector2{0.f, HeaderHeight}, {Size.X, Line}),
                     WithAlpha(Theme.Accent, 0.f), WithAlpha(Theme.Accent, AccentLineOpacity),
                     GradientDirection::Horizontal);

        // tab underline
        const bool Any = !GetSections().empty();
        if (Any)
        {
            const Rect Underline = Rect::FromPositionSize(Position + UnderlinePosition, UnderlineExtent);
            DrawGlow(List, Position + UnderlinePosition, UnderlineExtent,
                     WithAlpha(Theme.Accent, UnderlineGlowOpacity), WithAlpha(Theme.Accent, UnderlineGlowOpacity),
                     UnderlineGlowSpread);
            DrawRectangle(List, Underline, Theme.Accent, 1.f);

            // tab icons
            for (const TabButton& Tab : Tabs)
            {
                if (!Tab.IsShown())
                    continue;
                const char32_t Icon = GetTabIcon(Tab.GetKind());
                const Color Tint =
                    Tab.GetInactive().Lerp(Tab.GetHovered(), Tab.GetHover().Value).Lerp(Tab.GetActive(),
                                                                                         Tab.GetSelection().Value);
                List.AddText(Typefaces.Icons,
                             Position + Tab.GetPosition() +
                                 PlaceIcon(Typefaces.Icons, Icon, {TabWidth * 0.5f, HeaderHeight * 0.5f}),
                             Strings::EncodeUtf8(Icon), Tint);
            }

            // subtab highlight and marker
            DrawGradient(List, Rect::FromPositionSize(Position + HighlightPosition, HighlightSize),
                         WithAlpha(Theme.Accent, SelectionOpacity), WithAlpha(Theme.Accent, 0.f),
                         GradientDirection::Horizontal);
            DrawRectangle(List, Rect::FromPositionSize(Position + MarkerPosition, MarkerExtent), Theme.Accent);
        }

        // subtab buttons
        for (std::size_t Tab = 0; Tab < Sections.size(); ++Tab)
        {
            if (Tab != static_cast<std::size_t>(ActiveTab))
                continue;
            for (const Section& Each : Sections[Tab])
            {
                if (!Each.Button->IsShown())
                    continue;
                const SubtabButton& Button = *Each.Button;
                const Vector2 Corner = Position + Button.GetPosition();

                // center the two lines, from the title's cap height to the description's baseline
                Font& Large = Typefaces.Title;
                Font& Small = Typefaces.Description;
                const float Step = std::round(Small.GetLineAdvance());
                const float Baseline =
                    std::floor((SubtabHeight - Large.GetCapHeight() - Step) * 0.5f) + Large.GetCapHeight();
                const float TitleColorMix = std::max(Button.GetHover().Value, Button.GetSelection().Value);

                List.AddText(Large, Corner + Vector2{SubtabPadding, Baseline - Large.GetAscender()}, Button.GetName(),
                             Button.GetInactive().Lerp(Button.GetActive(), TitleColorMix));
                List.AddText(Small, Corner + Vector2{SubtabPadding, Baseline + Step - Small.GetAscender()},
                             Button.GetSummary(), Theme.TextDisabled);
            }
        }

        // outlines
        const Rect Bounds = Rect::FromPositionSize(Position, Size);
        DrawStroke(List, Bounds, Theme.Border, StrokePosition::Outer, 0.f, Theme.WindowStrokeThickness,
                   Theme.WindowRounding);
        DrawStroke(List, Bounds, Theme.InnerBorder, StrokePosition::Inner, 0.f, Theme.WindowStrokeThickness,
                   Theme.WindowRounding);

        // content, clipped to the content area
        const float Left = SidebarWidth;
        const float Top = HeaderHeight + Line;
        const Vector2 Room =
            Vector2{Size.X - Left - Theme.WindowStrokeThickness, Size.Y - Theme.FooterHeight - Top}.Max({});
        if (Page* const Active = GetActivePage())
        {
            List.PushClip(Rect::FromPositionSize(Position + Vector2{Left, Top}, Room));
            Active->Draw(List);
            List.PopClip();
        }

        // popups, then the tooltip
        for (const std::shared_ptr<Popup>& Each : Popups)
            Each->Draw(List, Position);
        for (const std::shared_ptr<Popup>& Each : ClosingPopups)
            Each->Draw(List, Position);

        const float Alpha = TooltipFade.Value;
        if (Alpha > 0.f && !TooltipText.empty())
        {
            const Vector2 Corner = Position + TooltipPosition;
            const Rect Box = Rect::FromPositionSize(Corner, TooltipSize);
            DrawRectangle(List, Box, WithAlpha(Theme.PopupBackground, Alpha), 4.f);
            DrawStroke(List, Box, WithAlpha(Theme.InnerBorder, Alpha), StrokePosition::Inner, 0.f, 1.f, 4.f);

            Font& Typeface = Typefaces.Text;
            const Vector2 TextSpot{Corner.X + TooltipPadding,
                                   Corner.Y + TooltipPadding - (Typeface.GetAscender() - Typeface.GetCapHeight())};
            // multi-line text: split and advance
            std::string LineText;
            Vector2 TextCursor = TextSpot;
            for (const char Each : TooltipText)
            {
                if (Each == '\n')
                {
                    List.AddText(Typeface, TextCursor, LineText, WithAlpha(Theme.TextSecondary, Alpha));
                    TextCursor = {TextCursor.X, TextCursor.Y + Typeface.GetLineAdvance()};
                    LineText.clear();
                }
                else
                    LineText += Each;
            }
            List.AddText(Typeface, TextCursor, LineText, WithAlpha(Theme.TextSecondary, Alpha));
        }
    }

    namespace
    {
        constexpr Vector2 SmallestViewport{150.f, 60.f};
        constexpr Vector2 PreferredMinimumSize{MinimumWidth, 300.f};
        constexpr float LongestAnimationStep = 1.f / 30.f;
    } // namespace

    Context::Context(const Fonts& DefaultTypefaces, Style DefaultStyle)
        : Typefaces(DefaultTypefaces),
          Theme(std::move(DefaultStyle))
    {
    }

    Window& Context::AddWindow(std::string Title, Vector2 Position, Vector2 Size, Vector2 ViewportSize)
    {
        const Vector2 MaximumSize = ViewportSize.Max(SmallestViewport);
        const Vector2 MinimumSize = PreferredMinimumSize.Min(MaximumSize);

        Window& Added = *Windows.emplace_back(std::make_unique<Window>(Typefaces, Theme, std::move(Title), Position,
                                                                       Size.Clamp(MinimumSize, MaximumSize)));
        Added.SetViewport(ViewportSize);
        StackWindows();
        return Added;
    }

    void Context::RemoveWindow(const Window& Target)
    {
        std::erase_if(Windows, [&Target](const std::unique_ptr<Window>& Owned) { return Owned.get() == &Target; });
        StackWindows();
    }

    // each window gets its own depth range
    void Context::StackWindows()
    {
    }

    void Context::Update(Vector2 ViewportSize)
    {
        // don't skip the animation after an idle pause
        const Clock::time_point Now = Clock::now();
        const float DeltaSeconds =
            std::min(std::chrono::duration<float>(Now - LastUpdate).count(), LongestAnimationStep);
        LastUpdate = Now;

        // topmost first
        Input::CursorShape Cursor = Input::CursorShape::Arrow;
        bool Claimed = false;
        for (const std::unique_ptr<Window>& Current : Windows | std::views::reverse)
        {
            Current->SetViewport(ViewportSize);
            const bool Owns = Current->HandleInput(!Claimed);
            if (Current->IsInteracting() || (Owns && !Claimed))
                Cursor = Current->GetCursorShape();

            Claimed |= Owns;
            Current->Animate(DeltaSeconds);
        }
        Input::SetCursorShape(Cursor);
    }

    void Context::Draw(DrawList& List)
    {
        for (const std::unique_ptr<Window>& Current : Windows)
            Current->Draw(List);
    }

    bool Context::IsAnimating() const noexcept
    {
        return std::ranges::any_of(Windows,
                                   [](const std::unique_ptr<Window>& Current) { return Current->IsAnimating(); });
    }

    namespace
    {
        constexpr double RefreshSeconds = 1.0;

        constexpr float PanelHeight = 28.f;
        constexpr float PanelMargin = 10.f;
        constexpr float PanelPadding = 12.f;
        constexpr float PanelRounding = 8.f;
        constexpr float IconSize = 14.f;
        constexpr float IconSpacing = 7.f;
        constexpr float DividerWidth = 1.f;
        constexpr float DividerHeight = 14.f;
        constexpr float DividerSpacing = 11.f;
        constexpr float DividerTop = (PanelHeight - DividerHeight) * 0.5f;

        constexpr Color PanelColor{30, 34, 41, 235};
        constexpr Color DividerColor{58, 63, 72};
        constexpr Color LabelColor{190, 194, 202};
        constexpr Color Green{78, 178, 104};
        constexpr Color Blue{72, 146, 208};
    } // namespace

    StatsOverlay::StatsOverlay(Font& Typeface, Font& IconFont)
        : IconTypeface(IconFont),
          LabelTypeface(Typeface),
          LastRefresh(Clock::now())
    {
    }

    bool StatsOverlay::IsRefreshDue() const noexcept
    {
        return std::chrono::duration<double>(Clock::now() - LastRefresh).count() >= RefreshSeconds;
    }

    void StatsOverlay::Update(const FrameStatistics& Statistics, float ViewportWidth)
    {
        const Clock::time_point Now = Clock::now();
        const double Elapsed = std::chrono::duration<double>(Now - LastRefresh).count();
        if (Elapsed >= RefreshSeconds)
        {
            Refresh(Statistics, Elapsed);
            LastRefresh = Now;
        }

        Arrange(ViewportWidth);
    }

    void StatsOverlay::Refresh(const FrameStatistics& Statistics, double ElapsedSeconds)
    {
        const auto NewFrames = static_cast<double>(Statistics.RenderedFrames - LastRenderedFrames);
        const double Megabytes = static_cast<double>(Statistics.MemoryBytes) / (1024.0 * 1024.0);
        LastRenderedFrames = Statistics.RenderedFrames;

        FrameRate = std::format("{:.0f} FPS", NewFrames / ElapsedSeconds);
        const double Milliseconds = ElapsedSeconds > 0.0 ? ElapsedSeconds * 1000.0 / std::max(NewFrames, 1.0) : 0.0;
        SubmitTime = std::format("{:.2f} ms", Milliseconds);
        Memory = std::format("{:.0f} MB", Megabytes);
    }

    void StatsOverlay::Arrange(float ViewportWidth)
    {
        const auto SegmentWidth = [this](const std::string& Text) {
            return IconSize + IconSpacing + std::ceil(MeasureText(LabelTypeface, Text));
        };
        const float Width = PanelPadding + SegmentWidth(FrameRate) + DividerSpacing * 2 + DividerWidth * 2 +
                            SegmentWidth(SubmitTime) + SegmentWidth(Memory) + PanelPadding;
        PanelPosition = {std::floor(ViewportWidth - Width - PanelMargin), PanelMargin};
        PanelWidth = Width;
    }

    void StatsOverlay::Draw(DrawList& List)
    {
        const Rect Panel = Rect::FromPositionSize(PanelPosition, {PanelWidth, PanelHeight});
        DrawRectangle(List, Panel, PanelColor, PanelRounding);

        float Cursor = PanelPosition.X + PanelPadding;

        const auto PlaceSegment = [&Cursor, &List, this](char32_t Code, Color Tint, const std::string& Text) {
            List.AddText(IconTypeface,
                         PlaceIcon(IconTypeface, Code, {Cursor + IconSize * 0.5f, PanelPosition.Y + PanelHeight * 0.5f}),
                         Strings::EncodeUtf8(Code), Tint);
            Cursor += IconSize + IconSpacing;

            List.AddText(LabelTypeface,
                         {Cursor, PanelPosition.Y + CenterText(LabelTypeface, PanelHeight)}, Text, LabelColor);
            Cursor += std::ceil(MeasureText(LabelTypeface, Text));
        };
        const auto PlaceDivider = [&Cursor, &List, this]() {
            Cursor += DividerSpacing;
            DrawRectangle(List, Rect::FromPositionSize({Cursor, PanelPosition.Y + DividerTop},
                                                       {DividerWidth, DividerHeight}),
                          DividerColor);
            Cursor += DividerWidth + DividerSpacing;
        };

        PlaceSegment(Icons::Zap, Green, FrameRate);
        PlaceDivider();
        PlaceSegment(Icons::Clock, Green, SubmitTime);
        PlaceDivider();
        PlaceSegment(Icons::Cpu, Blue, Memory);
    }
} // namespace Immediate::Gui