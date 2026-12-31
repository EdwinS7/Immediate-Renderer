#include "ImmediateRenderer/GUI/Shapes.h"

#include <algorithm>
#include <cmath>

namespace Immediate::Gui
{
    namespace
    {
        // closed, convex, clockwise
        using Path = std::vector<Vector2>;

        // Scratch geometry flushed to the DrawList in one call.
        struct Mesh
        {
            std::vector<Vector2> Positions;
            std::vector<std::uint32_t> Colors;
            std::vector<std::uint32_t> Indices;

            void Clear() noexcept
            {
                Positions.clear();
                Colors.clear();
                Indices.clear();
            }

            std::uint32_t GetNextIndex() const noexcept { return static_cast<std::uint32_t>(Positions.size()); }

            void AddVertex(Vector2 Position, std::uint32_t PackedColor)
            {
                Positions.push_back(Position);
                Colors.push_back(PackedColor);
            }

            void AddTriangle(std::uint32_t A, std::uint32_t B, std::uint32_t C)
            {
                Indices.push_back(A);
                Indices.push_back(B);
                Indices.push_back(C);
            }

            void AddQuadIndices()
            {
                const std::uint32_t Start = GetNextIndex() - 4;
                AddTriangle(Start, Start + 1, Start + 2);
                AddTriangle(Start, Start + 2, Start + 3);
            }
        };

        Mesh& GetScratch() noexcept
        {
            static thread_local Mesh Scratch;
            return Scratch;
        }

        Path& GetOuterScratchPath() noexcept
        {
            static thread_local Path Scratch;
            return Scratch;
        }

        Path& GetInnerScratchPath() noexcept
        {
            static thread_local Path Scratch;
            return Scratch;
        }

        void Flush(DrawList& List, Mesh& Geometry)
        {
            List.AddGeometry(Geometry.Positions, Geometry.Colors, Geometry.Indices, List.GetWhiteTexture());
        }

        constexpr int MinimumSegments = 2;
        constexpr int MaximumSegments = 16;

        void AppendQuadraticBezier(Path& Out, Vector2 Start, Vector2 Control, Vector2 End, int Segments)
        {
            for (int Step = 0; Step <= Segments; ++Step)
            {
                const float Time = static_cast<float>(Step) / static_cast<float>(Segments);
                const float Inverse = 1.f - Time;
                Out.push_back(Start * (Inverse * Inverse) + Control * (2.f * Inverse * Time) + End * (Time * Time));
            }
        }

        Vector2 IntersectLines(Vector2 FirstPoint, Vector2 FirstDirection, Vector2 SecondPoint,
                               Vector2 SecondDirection) noexcept
        {
            const float Denominator = FirstDirection.Cross(SecondDirection);
            if (std::abs(Denominator) < 1e-6f)
                return FirstPoint;

            const float Time = (SecondPoint - FirstPoint).Cross(SecondDirection) / Denominator;
            return FirstPoint + FirstDirection * Time;
        }

        // negative: pick from the radius
        int ResolveCornerSegments(int Requested, float Radius) noexcept
        {
            if (Requested >= 0)
                return std::max(1, Requested);

            const int FromRadius = static_cast<int>(std::ceil(Radius * 0.5f));
            return std::clamp(FromRadius, MinimumSegments, MaximumSegments);
        }

        // each rounded corner always adds Segments + 1 points, so matching paths can be
        // stitched into a ring
        void BuildRectanglePath(Path& Out, const Rect& Bounds, float Radius, CornerFlags Corners, int Segments)
        {
            Out.clear();

            const float Limit = std::floor(std::min(Bounds.Width, Bounds.Height) * 0.5f);
            const float Size = std::clamp(Radius, 0.f, std::max(0.f, Limit));

            const float Left = Bounds.X;
            const float Top = Bounds.Y;
            const float Right = Bounds.X + Bounds.Width;
            const float Bottom = Bounds.Y + Bounds.Height;

            const auto AddCorner = [&](CornerFlags Flag, Vector2 Sharp, Vector2 Entry, Vector2 Exit) {
                if (Radius > 0.f && HasFlag(Corners, Flag))
                    AppendQuadraticBezier(Out, Entry, Sharp, Exit, Segments);
                else
                    Out.push_back(Sharp);
            };

            AddCorner(CornerFlags::TopLeft, {Left, Top}, {Left, Top + Size}, {Left + Size, Top});
            AddCorner(CornerFlags::TopRight, {Right, Top}, {Right - Size, Top}, {Right, Top + Size});
            AddCorner(CornerFlags::BottomRight, {Right, Bottom}, {Right, Bottom - Size}, {Right - Size, Bottom});
            AddCorner(CornerFlags::BottomLeft, {Left, Bottom}, {Left + Size, Bottom}, {Left, Bottom - Size});
        }

        void BuildTrianglePath(Path& Out, const std::array<Vector2, 3>& Points, float Radius, TriangleCorners Corners,
                               int Segments)
        {
            constexpr TriangleCorners Flags[3] = {TriangleCorners::First, TriangleCorners::Second,
                                                  TriangleCorners::Third};
            Out.clear();

            for (int Index = 0; Index < 3; ++Index)
            {
                const Vector2 Previous = Points[(Index + 2) % 3];
                const Vector2 Current = Points[Index];
                const Vector2 Next = Points[(Index + 1) % 3];

                if (Radius <= 0.f || !HasFlag(Corners, Flags[Index]))
                {
                    Out.push_back(Current);
                    continue;
                }

                const float Shortest = std::min((Current - Previous).Length(), (Next - Current).Length());
                const float Size = std::min(Radius, std::floor(Shortest * 0.5f));

                const Vector2 Entry = Current - (Current - Previous).Normalized() * Size;
                const Vector2 Exit = Current + (Next - Current).Normalized() * Size;
                AppendQuadraticBezier(Out, Entry, Current, Exit, Segments);
            }
        }

        void BuildCirclePath(Path& Out, Vector2 Center, float Radius, int Segments)
        {
            Out.clear();
            Out.reserve(static_cast<std::size_t>(Segments));

            // rotate step by step instead of calling sin/cos every time
            const float Step = 2.f * Pi / static_cast<float>(Segments);
            const float CosStep = std::cos(Step);
            const float SinStep = std::sin(Step);
            Vector2 Direction{1.f, 0.f};

            for (int Index = 0; Index < Segments; ++Index)
            {
                Out.push_back(Center + Direction * Radius);
                Direction = {Direction.X * CosStep - Direction.Y * SinStep,
                             Direction.X * SinStep + Direction.Y * CosStep};
            }
        }

        std::array<Vector2, 3> InsetTriangle(const std::array<Vector2, 3>& Points, float Distance) noexcept
        {
            // the left normal only points inward when clockwise
            const float Winding = (Points[1] - Points[0]).Cross(Points[2] - Points[0]);
            const float Offset = Winding >= 0.f ? Distance : -Distance;

            std::array<Vector2, 3> Origins;
            std::array<Vector2, 3> Directions;
            for (int Index = 0; Index < 3; ++Index)
            {
                Directions[Index] = (Points[(Index + 1) % 3] - Points[Index]).Normalized();
                Origins[Index] = Points[Index] + Vector2{-Directions[Index].Y, Directions[Index].X} * Offset;
            }

            std::array<Vector2, 3> Result;
            for (int Index = 0; Index < 3; ++Index)
            {
                const int Previous = (Index + 2) % 3;
                Result[Index] =
                    IntersectLines(Origins[Previous], Directions[Previous], Origins[Index], Directions[Index]);
            }
            return Result;
        }

        Rect ComputeBounds(const Vector2* Points, std::size_t Count) noexcept
        {
            if (Count == 0)
                return {};

            Vector2 Lower = Points[0];
            Vector2 Upper = Points[0];
            for (std::size_t Index = 1; Index < Count; ++Index)
            {
                Lower = Lower.Min(Points[Index]);
                Upper = Upper.Max(Points[Index]);
            }
            return Rect::FromPositionSize(Lower, Upper - Lower);
        }

        void AddSegment(Mesh& Geometry, Vector2 Start, Vector2 End, float Thickness, std::uint32_t PackedColor)
        {
            const Vector2 Direction = End - Start;
            const float Length = Direction.Length();
            if (Length <= 0.f)
                return;

            const Vector2 Normal = Vector2{-Direction.Y, Direction.X} * (Thickness * 0.5f / Length);
            Geometry.AddVertex(Start + Normal, PackedColor);
            Geometry.AddVertex(Start - Normal, PackedColor);
            Geometry.AddVertex(End - Normal, PackedColor);
            Geometry.AddVertex(End + Normal, PackedColor);
            Geometry.AddQuadIndices();
        }

        inline Vector2 ComputeTexCoord(Vector2 Point, const Rect& Bounds) noexcept
        {
            return {Bounds.Width != 0.f ? (Point.X - Bounds.X) / Bounds.Width : 0.f,
                    Bounds.Height != 0.f ? (Point.Y - Bounds.Y) / Bounds.Height : 0.f};
        }

        template <typename ColorFunction>
        void AddConvexFill(Mesh& Geometry, const Path& Outline, const Rect& Bounds, ColorFunction&& ColorAt)
        {
            if (Outline.size() < 3)
                return;

            const std::uint32_t Base = Geometry.GetNextIndex();
            for (const Vector2& Point : Outline)
            {
                const Vector2 TexCoord = ComputeTexCoord(Point, Bounds);
                Geometry.AddVertex(Point, ColorAt(TexCoord));
            }

            for (std::uint32_t Index = 1; Index + 1 < Outline.size(); ++Index)
                Geometry.AddTriangle(Base, Base + Index, Base + Index + 1);
        }

        template <typename ColorFunction>
        void AddRing(Mesh& Geometry, const Path& Outer, const Path& Inner, const Rect& Bounds, ColorFunction&& ColorAt)
        {
            const auto Count = static_cast<std::uint32_t>(std::min(Outer.size(), Inner.size()));
            const std::uint32_t Base = Geometry.GetNextIndex();

            for (std::uint32_t Index = 0; Index < Count; ++Index)
            {
                for (const Vector2& Point : {Outer[Index], Inner[Index]})
                {
                    const Vector2 TexCoord = ComputeTexCoord(Point, Bounds);
                    Geometry.AddVertex(Point, ColorAt(TexCoord));
                }
            }

            for (std::uint32_t Index = 0; Index < Count; ++Index)
            {
                const std::uint32_t Current = Base + Index * 2;
                const std::uint32_t Next = Base + ((Index + 1) % Count) * 2;
                Geometry.AddTriangle(Current, Next, Next + 1);
                Geometry.AddTriangle(Current, Next + 1, Current + 1);
            }
        }

        template <typename ColorFunction>
        void AddBox(Mesh& Geometry, const Rect& Bounds, float Radius, CornerFlags Corners, int Segments, bool Filled,
                    float Thickness, ColorFunction&& ColorAt)
        {
            const int Resolved = ResolveCornerSegments(Segments, Radius);
            Path& Outer = GetOuterScratchPath();
            BuildRectanglePath(Outer, Bounds, Radius, Corners, Resolved);

            if (Filled)
            {
                AddConvexFill(Geometry, Outer, Bounds, ColorAt);
                return;
            }

            const float Width = std::min(Thickness, std::min(Bounds.Width, Bounds.Height) * 0.5f);
            const float InnerRadius = Radius > 0.f ? std::max(1.f, Radius - Width) : 0.f;

            Path& Inner = GetInnerScratchPath();
            BuildRectanglePath(Inner, Bounds.Inflate(-Width), InnerRadius, Corners, Resolved);
            AddRing(Geometry, Outer, Inner, Bounds, ColorAt);
        }

        float ComputeInradius(const std::array<Vector2, 3>& Points) noexcept
        {
            const float Perimeter =
                (Points[1] - Points[0]).Length() + (Points[2] - Points[1]).Length() + (Points[0] - Points[2]).Length();
            const float DoubleArea = std::abs((Points[1] - Points[0]).Cross(Points[2] - Points[0]));
            return Perimeter > 0.f ? DoubleArea / Perimeter : 0.f;
        }
    } // namespace

    void DrawRectangle(DrawList& List, const Rect& Box, Color Tint, float Radius, CornerFlags Corners, int Segments,
                       bool Filled, float Thickness)
    {
        const std::uint32_t Packed = Tint.ToPacked();
        Mesh& Geometry = GetScratch();
        Geometry.Clear();
        AddBox(Geometry, Box, Radius, Corners, Segments, Filled, Thickness,
               [Packed](Vector2) { return Packed; });
        Flush(List, Geometry);
    }

    void DrawGradient(DrawList& List, const Rect& Box, Color StartColor, Color EndColor, GradientDirection Direction,
                      float Radius, CornerFlags Corners, int Segments, bool Filled, float Thickness)
    {
        const bool Vertical = Direction == GradientDirection::Vertical;
        Mesh& Geometry = GetScratch();
        Geometry.Clear();
        AddBox(Geometry, Box, Radius, Corners, Segments, Filled, Thickness, [StartColor, EndColor, Vertical](Vector2 TexCoord) {
            const float Alpha = Vertical ? TexCoord.Y : TexCoord.X;
            return StartColor.Lerp(EndColor, Alpha).ToPacked();
        });
        Flush(List, Geometry);
    }

    void DrawGlow(DrawList& List, Vector2 Position, Vector2 Size, Color StartColor, Color EndColor, float Spread)
    {
        constexpr int Rings = 6;
        constexpr int Segments = 6;

        const Rect Core = Rect::FromPositionSize(Position, Size);
        const Rect Reach = Core.Inflate(Spread);
        const auto ColorAt = [Reach, StartColor, EndColor](Vector2 Point, float Strength) {
            const float Across = Reach.Width > 0.f ? (Point.X - Reach.X) / Reach.Width : 0.f;
            Color Tint = StartColor.Lerp(EndColor, Across);
            Tint.A = static_cast<std::uint8_t>(Tint.A * Strength);
            return Tint.ToPacked();
        };

        // rings of rounded outlines, each fainter; never fully sharp so point counts match
        Mesh& Geometry = GetScratch();
        Geometry.Clear();
        Path& Outline = GetOuterScratchPath();
        std::uint32_t Previous = 0;
        for (int Ring = 0; Ring <= Rings; ++Ring)
        {
            const float Distance = Spread * static_cast<float>(Ring) / Rings;
            const float Remaining = 1.f - static_cast<float>(Ring) / Rings;
            BuildRectanglePath(Outline, Core.Inflate(Distance), 1.f + Distance, CornerFlags::All, Segments);

            const std::uint32_t Current = Geometry.GetNextIndex();
            for (const Vector2& Point : Outline)
                Geometry.AddVertex(Point, ColorAt(Point, Remaining * Remaining));

            const auto Count = static_cast<std::uint32_t>(Outline.size());
            for (std::uint32_t Index = 0; Index < Count; ++Index)
            {
                const std::uint32_t Next = (Index + 1) % Count;
                if (Ring == 0)
                {
                    if (Index > 1)
                        Geometry.AddTriangle(Current, Current + Index - 1, Current + Index);
                    continue;
                }
                Geometry.AddTriangle(Previous + Index, Previous + Next, Current + Next);
                Geometry.AddTriangle(Previous + Index, Current + Next, Current + Index);
            }
            Previous = Current;
        }
        Flush(List, Geometry);
    }

    void DrawCircle(DrawList& List, Vector2 Center, float Radius, Color Tint, int Segments, bool Filled,
                    float Thickness)
    {
        const int Resolved = std::max(3, Segments);
        const Rect Bounds = Rect::FromPositionSize(Center - Vector2{Radius, Radius}, Vector2{Radius, Radius} * 2.f);
        const std::uint32_t Packed = Tint.ToPacked();
        const auto Solid = [Packed](Vector2) { return Packed; };

        Mesh& Geometry = GetScratch();
        Geometry.Clear();

        Path& Outer = GetOuterScratchPath();
        BuildCirclePath(Outer, Center, Radius, Resolved);

        if (Filled)
        {
            AddConvexFill(Geometry, Outer, Bounds, Solid);
            Flush(List, Geometry);
            return;
        }

        Path& Inner = GetInnerScratchPath();
        BuildCirclePath(Inner, Center, std::max(0.f, Radius - Thickness), Resolved);
        AddRing(Geometry, Outer, Inner, Bounds, Solid);
        Flush(List, Geometry);
    }

    void DrawPolyline(DrawList& List, std::span<const Vector2> Points, Color Tint, float Thickness, bool Closed)
    {
        if (Points.size() < 2)
            return;

        const std::uint32_t Packed = Tint.ToPacked();
        Mesh& Geometry = GetScratch();
        Geometry.Clear();

        const std::size_t Segments = Closed ? Points.size() : Points.size() - 1;
        for (std::size_t Index = 0; Index < Segments; ++Index)
            AddSegment(Geometry, Points[Index], Points[(Index + 1) % Points.size()], Thickness, Packed);

        Flush(List, Geometry);
    }

    void DrawPolygon(DrawList& List, std::span<const Vector2> Points, Color Tint)
    {
        const Rect Bounds = ComputeBounds(Points.data(), Points.size());
        const std::uint32_t Packed = Tint.ToPacked();

        Mesh& Geometry = GetScratch();
        Geometry.Clear();

        Path Outline(Points.begin(), Points.end());
        AddConvexFill(Geometry, Outline, Bounds, [Packed](Vector2) { return Packed; });
        Flush(List, Geometry);
    }

    void DrawTriangle(DrawList& List, const std::array<Vector2, 3>& Points, Color Tint, float Radius,
                      TriangleCorners Corners, int Segments, bool Filled, float Thickness)
    {
        const int Resolved = ResolveCornerSegments(Segments, Radius);
        const Rect Bounds = ComputeBounds(Points.data(), Points.size());
        const std::uint32_t Packed = Tint.ToPacked();
        const auto Solid = [Packed](Vector2) { return Packed; };

        Mesh& Geometry = GetScratch();
        Geometry.Clear();

        Path& Outer = GetOuterScratchPath();
        BuildTrianglePath(Outer, Points, Radius, Corners, Resolved);

        if (Filled)
        {
            AddConvexFill(Geometry, Outer, Bounds, Solid);
            Flush(List, Geometry);
            return;
        }

        const float Width = std::min(Thickness, ComputeInradius(Points));
        const float InnerRadius = Radius > 0.f ? std::max(1.f, Radius - Width) : 0.f;

        Path& Inner = GetInnerScratchPath();
        BuildTrianglePath(Inner, InsetTriangle(Points, Width), InnerRadius, Corners, Resolved);
        AddRing(Geometry, Outer, Inner, Bounds, Solid);
        Flush(List, Geometry);
    }

    void DrawStroke(DrawList& List, const Rect& Box, Color Tint, StrokePosition Placement, float BorderOffset,
                    float Thickness, float Radius, CornerFlags Corners, int Segments)
    {
        // how far the edges sit outside the box
        float Outward = BorderOffset;
        if (Placement == StrokePosition::Outer)
            Outward += Thickness;
        else if (Placement == StrokePosition::Center)
            Outward += Thickness * 0.5f;
        const float Inward = Outward - Thickness;

        const float MinimumInflate = -std::min(Box.Width, Box.Height) * 0.5f;
        const auto RadiusAt = [Radius](float Delta) {
            return Radius > 0.f ? std::max(1.f, std::round(Radius + Delta)) : 0.f;
        };

        const Rect OuterBounds = Box.Inflate(std::max(Outward, MinimumInflate));
        const int Resolved = ResolveCornerSegments(Segments, Radius);

        Mesh& Geometry = GetScratch();
        Geometry.Clear();

        Path& Outer = GetOuterScratchPath();
        Path& Inner = GetInnerScratchPath();
        BuildRectanglePath(Outer, OuterBounds, RadiusAt(Outward), Corners, Resolved);
        BuildRectanglePath(Inner, Box.Inflate(std::max(Inward, MinimumInflate)), RadiusAt(Inward), Corners, Resolved);

        const std::uint32_t Packed = Tint.ToPacked();
        AddRing(Geometry, Outer, Inner, OuterBounds, [Packed](Vector2) { return Packed; });
        Flush(List, Geometry);
    }
} // namespace Immediate::Gui