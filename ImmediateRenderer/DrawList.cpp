#include "Renderer.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "Font.h"

namespace Immediate
{
    namespace
    {
        constexpr std::uint16_t PackUnorm16(float Value) noexcept
        {
            return static_cast<std::uint16_t>(std::clamp(Value, 0.f, 1.f) * 65535.f + 0.5f);
        }

        ScissorRect ToScissor(const Rect& Clip) noexcept
        {
            return {static_cast<std::int32_t>(std::floor(Clip.X)), static_cast<std::int32_t>(std::floor(Clip.Y)),
                    static_cast<std::int32_t>(std::ceil(Clip.X + Clip.Width)),
                    static_cast<std::int32_t>(std::ceil(Clip.Y + Clip.Height))};
        }

        constexpr int CornerSegments = 8;
        // Perimeter points of a rounded rectangle (screen-space, y down), clockwise.
        // 4 corners x (CornerSegments + 1) points; the fan closes the wrap-around edge.
        constexpr std::size_t MaxRoundedPoints = 4 * (CornerSegments + 1);

        using RoundedPointList = std::array<Vector2, MaxRoundedPoints>;

        std::size_t RoundedRectPoints(const Rect& Rect, float Radius, RoundedPointList& Points)
        {
            const float Left = Rect.X;
            const float Top = Rect.Y;
            const float Right = Rect.X + Rect.Width;
            const float Bottom = Rect.Y + Rect.Height;

            std::size_t Count = 0;
            const auto Arc = [&Points, &Count, Radius](float Cx, float Cy, float StartAngle, float EndAngle) {
                for (int Index = 0; Index <= CornerSegments; ++Index)
                {
                    const float Angle =
                        StartAngle + (EndAngle - StartAngle) * (static_cast<float>(Index) / CornerSegments);
                    Points[Count++] = {Cx + Radius * std::cos(Angle), Cy + Radius * std::sin(Angle)};
                }
            };

            constexpr float PI = 3.14159265358979323846f;
            Arc(Left + Radius, Top + Radius, PI, 1.5f * PI);        // top-left
            Arc(Right - Radius, Top + Radius, 1.5f * PI, 2.0f * PI); // top-right
            Arc(Right - Radius, Bottom - Radius, 0.0f, 0.5f * PI);   // bottom-right
            Arc(Left + Radius, Bottom - Radius, 0.5f * PI, PI);      // bottom-left
            return Count;
        }
    } // namespace

    void DrawList::Clear() noexcept
    {
        Vertices.clear();
        Indices.clear();
        Chunks.clear();
        Batches.clear();
        ClipStack.clear();
        Clip = Rect{};
    }

    void DrawList::PushClip(const Rect& ClipRect) noexcept
    {
        ClipStack.push_back(Clip);
        if (ClipStack.size() == 1 && Clip == Rect{0.f, 0.f, 0.f, 0.f})
        {
            Clip = ClipRect;
        }
        else
        {
            const Vector2 Low = Clip.GetPosition().Max(ClipRect.GetPosition());
            const Vector2 High = (Clip.GetPosition() + Clip.GetSize())
                                     .Min(ClipRect.GetPosition() + ClipRect.GetSize());
            Clip = Rect::FromPositionSize(Low, (High - Low).Max({0.f, 0.f}));
        }
    }

    void DrawList::PopClip() noexcept
    {
        if (ClipStack.empty())
            return;
        Clip = ClipStack.back();
        ClipStack.pop_back();
    }

    void DrawList::AddQuad(Vector2 A, Vector2 B, Vector2 C, Vector2 D, Vector2 TexA, Vector2 TexB, Vector2 TexC,
                           Vector2 TexD, std::uint32_t PackedColor) noexcept
    {
        const std::uint32_t Start = static_cast<std::uint32_t>(Vertices.size());
        const std::uint32_t IndexStart = static_cast<std::uint32_t>(Indices.size());

        Vertices.push_back({A.X, A.Y, PackUnorm16(TexA.X), PackUnorm16(TexA.Y), PackedColor});
        Vertices.push_back({B.X, B.Y, PackUnorm16(TexB.X), PackUnorm16(TexB.Y), PackedColor});
        Vertices.push_back({C.X, C.Y, PackUnorm16(TexC.X), PackUnorm16(TexC.Y), PackedColor});
        Vertices.push_back({D.X, D.Y, PackUnorm16(TexD.X), PackUnorm16(TexD.Y), PackedColor});

        Indices.insert(Indices.end(), {Start, Start + 1, Start + 2, Start, Start + 2, Start + 3});

        Chunk& Current = Chunks.emplace_back();
        Current.Texture = WhiteTexture; // solid
        Current.Topology = PrimitiveTopology::TriangleList;
        Current.StartIndex = IndexStart;
        Current.IndexCount = 6;
        Current.HasScissor = !ClipStack.empty();
        Current.Scissor = Current.HasScissor ? ToScissor(Clip) : ScissorRect{};
    }

    void DrawList::AddSolidQuad(const Rect& Rect, Color Color) noexcept
    {
        if (Rect.Width <= 0.f || Rect.Height <= 0.f)
            return;

        const Vector2 White = GetWhiteTexCoord();
        AddQuad({Rect.X, Rect.Y}, {Rect.X + Rect.Width, Rect.Y}, {Rect.X + Rect.Width, Rect.Y + Rect.Height},
                {Rect.X, Rect.Y + Rect.Height}, White, White, White, White, Color.ToPacked());
    }

    void DrawList::AddTexturedQuad(const Rect& Rect, std::uint32_t Texture, Vector2 Min, Vector2 Max,
                                   Color Tint) noexcept
    {
        if (Rect.Width <= 0.f || Rect.Height <= 0.f)
            return;

        const std::uint32_t Start = static_cast<std::uint32_t>(Vertices.size());
        const std::uint32_t IndexStart = static_cast<std::uint32_t>(Indices.size());

        const std::uint32_t Packed = Tint.ToPacked();
        Vertices.push_back({Rect.X, Rect.Y, PackUnorm16(Min.X), PackUnorm16(Min.Y), Packed});
        Vertices.push_back({Rect.X + Rect.Width, Rect.Y, PackUnorm16(Max.X), PackUnorm16(Min.Y), Packed});
        Vertices.push_back({Rect.X + Rect.Width, Rect.Y + Rect.Height, PackUnorm16(Max.X), PackUnorm16(Max.Y), Packed});
        Vertices.push_back({Rect.X, Rect.Y + Rect.Height, PackUnorm16(Min.X), PackUnorm16(Max.Y), Packed});

        Indices.insert(Indices.end(), {Start, Start + 1, Start + 2, Start, Start + 2, Start + 3});

        Chunk& Current = Chunks.emplace_back();
        Current.Texture = Texture;
        Current.Topology = PrimitiveTopology::TriangleList;
        Current.StartIndex = IndexStart;
        Current.IndexCount = 6;
        Current.HasScissor = !ClipStack.empty();
        Current.Scissor = Current.HasScissor ? ToScissor(Clip) : ScissorRect{};
    }

    void DrawList::AddRoundedRect(const Rect& Rect, float Radius, Color Color) noexcept
    {
        if (Rect.Width <= 0.f || Rect.Height <= 0.f)
            return;

        const float ClampedRadius = (std::min)((std::max)(Radius, 0.f), (std::min)(Rect.Width, Rect.Height) * 0.5f);
        if (ClampedRadius <= 0.f)
        {
            AddSolidQuad(Rect, Color);
            return;
        }

        RoundedPointList Points;
        const std::size_t PointCount = RoundedRectPoints(Rect, ClampedRadius, Points);

        const Vector2 Center{Rect.X + Rect.Width * 0.5f, Rect.Y + Rect.Height * 0.5f};
        const std::uint32_t CenterIndex = static_cast<std::uint32_t>(Vertices.size());
        const std::uint32_t PerimeterStart = CenterIndex + 1;

        const std::uint32_t Packed = Color.ToPacked();
        Vertices.push_back({Center.X, Center.Y, 0, 0, Packed});
        for (std::size_t Index = 0; Index < PointCount; ++Index)
            Vertices.push_back({Points[Index].X, Points[Index].Y, 0, 0, Packed});

        const std::uint32_t IndexStart = static_cast<std::uint32_t>(Indices.size());
        for (std::size_t Index = 0; Index < PointCount; ++Index)
        {
            const std::uint32_t Next = PerimeterStart + static_cast<std::uint32_t>((Index + 1) % PointCount);
            Indices.push_back(CenterIndex);
            Indices.push_back(PerimeterStart + static_cast<std::uint32_t>(Index));
            Indices.push_back(Next);
        }

        Chunk& Current = Chunks.emplace_back();
        Current.Texture = WhiteTexture;
        Current.Topology = PrimitiveTopology::TriangleList;
        Current.StartIndex = IndexStart;
        Current.IndexCount = static_cast<std::uint32_t>(Indices.size()) - IndexStart;
        Current.HasScissor = !ClipStack.empty();
        Current.Scissor = Current.HasScissor ? ToScissor(Clip) : ScissorRect{};
    }

    void DrawList::AddLine(Vector2 A, Vector2 B, float Thickness, Color Color) noexcept
    {
        if (Thickness <= 0.f)
            return;

        const Vector2 Delta = B - A;
        const float Length = Delta.Length();
        if (Length < 0.001f)
        {
            const float Half = Thickness * 0.5f;
            AddSolidQuad(Rect::FromPositionSize({A.X - Half, A.Y - Half}, {Thickness, Thickness}), Color);
            return;
        }

        const Vector2 Direction = Delta / Length;
        const Vector2 Normal{-Direction.Y, Direction.X};
        const float Half = Thickness * 0.5f;

        const Vector2 Corner1 = A + Normal * Half;
        const Vector2 Corner2 = B + Normal * Half;
        const Vector2 Corner3 = B - Normal * Half;
        const Vector2 Corner4 = A - Normal * Half;

        const Vector2 White = GetWhiteTexCoord();
        AddQuad(Corner1, Corner2, Corner3, Corner4, White, White, White, White, Color.ToPacked());
    }

    void DrawList::AddText(Font& Font, Vector2 Position, std::string_view Text, Color Color) noexcept
    {
        // Position is the top-left corner of the line box: the first baseline sits
        // one ascender below it, matching how the GUI layer places text boxes.
        Vector2 Cursor{Position.X, Position.Y + static_cast<float>(Font.GetAscender())};
        std::size_t Offset = 0;

        while (Offset < Text.size())
        {
            char32_t Codepoint = 0xFFFD;
            const unsigned char Lead = static_cast<unsigned char>(Text[Offset]);

            if (Lead < 0x80u)
            {
                Codepoint = Lead;
                Offset += 1;
            }
            else if ((Lead & 0xE0u) == 0xC0u && Lead >= 0xC2u && Offset + 1 < Text.size() &&
                     (static_cast<unsigned char>(Text[Offset + 1]) & 0xC0u) == 0x80u)
            {
                Codepoint = (Lead & 0x1Fu) << 6;
                Codepoint |= static_cast<unsigned char>(Text[Offset + 1]) & 0x3Fu;
                Offset += 2;
            }
            else if ((Lead & 0xF0u) == 0xE0u && Offset + 2 < Text.size())
            {
                const auto B1 = static_cast<unsigned char>(Text[Offset + 1]);
                const auto B2 = static_cast<unsigned char>(Text[Offset + 2]);
                // Reject overlongs and surrogates: E0 needs B1 >= A0, ED needs B1 < A0.
                const bool Valid = (B1 & 0xC0u) == 0x80u && (B2 & 0xC0u) == 0x80u &&
                                   (Lead != 0xE0u || B1 >= 0xA0u) && (Lead != 0xEDu || B1 < 0xA0u);
                if (Valid)
                {
                    Codepoint = (Lead & 0x0Fu) << 12;
                    Codepoint |= (B1 & 0x3Fu) << 6;
                    Codepoint |= B2 & 0x3Fu;
                    Offset += 3;
                }
                else
                {
                    Offset += 1;
                }
            }
            else if ((Lead & 0xF8u) == 0xF0u && Lead <= 0xF4u && Offset + 3 < Text.size())
            {
                const auto B1 = static_cast<unsigned char>(Text[Offset + 1]);
                const auto B2 = static_cast<unsigned char>(Text[Offset + 2]);
                const auto B3 = static_cast<unsigned char>(Text[Offset + 3]);
                // Reject overlongs and codepoints above U+10FFFF: F0 needs B1 >= 90, F4 needs B1 < 90.
                const bool Valid = (B1 & 0xC0u) == 0x80u && (B2 & 0xC0u) == 0x80u && (B3 & 0xC0u) == 0x80u &&
                                   (Lead != 0xF0u || B1 >= 0x90u) && (Lead != 0xF4u || B1 < 0x90u);
                if (Valid)
                {
                    Codepoint = (Lead & 0x07u) << 18;
                    Codepoint |= (B1 & 0x3Fu) << 12;
                    Codepoint |= (B2 & 0x3Fu) << 6;
                    Codepoint |= B3 & 0x3Fu;
                    Offset += 4;
                }
                else
                {
                    Offset += 1;
                }
            }
            else
            {
                Offset += 1;
            }

            if (const Glyph* GlyphInfo = Font.GetGlyph(Codepoint))
            {
                const float X = Cursor.X + GlyphInfo->Bearing.X;
                const float Y = Cursor.Y - GlyphInfo->Bearing.Y;
                AddTexturedQuad(Rect::FromPositionSize({X, Y}, GlyphInfo->Size), GlyphInfo->Texture,
                                GlyphInfo->TexMin, GlyphInfo->TexMax, Color);
                Cursor.X += GlyphInfo->Advance;
            }
            else
            {
                // Blank glyph fallback: advance a fixed amount.
                Cursor.X += Font.GetLineAdvance() * 0.5f;
            }
        }
    }

    void DrawList::AddGeometry(std::span<const Vector2> Positions, std::span<const std::uint32_t> Colors,
                               std::span<const std::uint32_t> ElementIndices, std::uint32_t Texture,
                               PrimitiveTopology Topology) noexcept
    {
        if (Positions.size() < 3 || Colors.size() != Positions.size() || ElementIndices.empty())
            return;

        const std::uint32_t Start = static_cast<std::uint32_t>(Vertices.size());
        const std::uint32_t IndexStart = static_cast<std::uint32_t>(Indices.size());

        const Vector2 White = GetWhiteTexCoord();
        const std::uint16_t PackU = PackUnorm16(White.X);
        const std::uint16_t PackV = PackUnorm16(White.Y);

        Vertices.reserve(Vertices.size() + Positions.size());
        for (std::size_t Index = 0; Index < Positions.size(); ++Index)
            Vertices.push_back({Positions[Index].X, Positions[Index].Y, PackU, PackV, Colors[Index]});

        for (const std::uint32_t ElementIndex : ElementIndices)
            Indices.push_back(Start + ElementIndex);

        Chunk& Current = Chunks.emplace_back();
        Current.Texture = Texture;
        Current.Topology = Topology;
        Current.StartIndex = IndexStart;
        Current.IndexCount = static_cast<std::uint32_t>(ElementIndices.size());
        Current.HasScissor = !ClipStack.empty();
        Current.Scissor = Current.HasScissor ? ToScissor(Clip) : ScissorRect{};
    }

    void DrawList::Finalize()
    {
        Batches.clear();
        Batches.reserve(Chunks.size());

        for (const Chunk& Chunk : Chunks)
        {
            if (Chunk.IndexCount == 0)
                continue;

            if (!Batches.empty())
            {
                DrawBatch& Last = Batches.back();
                if (Last.Texture == Chunk.Texture && Last.Topology == Chunk.Topology &&
                    Last.HasScissor == Chunk.HasScissor && Last.Scissor == Chunk.Scissor)
                {
                    Last.IndexCount += Chunk.IndexCount;
                    continue;
                }
            }

            Batches.push_back({Chunk.Texture, Chunk.Topology, Chunk.StartIndex, Chunk.IndexCount, Chunk.HasScissor, Chunk.Scissor});
        }
    }
} // namespace Immediate
