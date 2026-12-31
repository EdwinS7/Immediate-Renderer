#pragma once

// Small math types shared by the renderer, its backends and the GUI.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace Immediate
{
    inline constexpr float Pi = std::numbers::pi_v<float>;

    struct Vector2
    {
        float X = 0.f;
        float Y = 0.f;

        inline constexpr Vector2 operator-() const noexcept { return {-X, -Y}; }
        inline constexpr Vector2 operator+(const Vector2& Other) const noexcept { return {X + Other.X, Y + Other.Y}; }
        inline constexpr Vector2 operator-(const Vector2& Other) const noexcept { return {X - Other.X, Y - Other.Y}; }
        inline constexpr Vector2 operator*(float Scalar) const noexcept { return {X * Scalar, Y * Scalar}; }
        inline constexpr Vector2 operator/(float Scalar) const noexcept { return {X / Scalar, Y / Scalar}; }
        inline constexpr Vector2 operator*(const Vector2& Other) const noexcept { return {X * Other.X, Y * Other.Y}; }

        inline constexpr Vector2& operator+=(const Vector2& Other) noexcept { return *this = *this + Other; }
        inline constexpr Vector2& operator-=(const Vector2& Other) noexcept { return *this = *this - Other; }
        inline constexpr Vector2& operator*=(float Scalar) noexcept { return *this = *this * Scalar; }

        inline constexpr bool operator==(const Vector2&) const noexcept = default;

        inline constexpr float Dot(const Vector2& Other) const noexcept { return X * Other.X + Y * Other.Y; }
        inline constexpr float Cross(const Vector2& Other) const noexcept { return X * Other.Y - Y * Other.X; }
        inline constexpr float LengthSquared() const noexcept { return Dot(*this); }
        inline float Length() const noexcept { return std::sqrt(LengthSquared()); }

        inline Vector2 Normalized() const noexcept
        {
            const float Magnitude = Length();
            return Magnitude > 0.f ? *this / Magnitude : Vector2{};
        }

        inline constexpr Vector2 Lerp(const Vector2& Goal, float Alpha) const noexcept
        {
            return *this + (Goal - *this) * Alpha;
        }

        inline constexpr Vector2 Min(const Vector2& Other) const noexcept
        {
            return {(std::min)(X, Other.X), (std::min)(Y, Other.Y)};
        }

        inline constexpr Vector2 Max(const Vector2& Other) const noexcept
        {
            return {(std::max)(X, Other.X), (std::max)(Y, Other.Y)};
        }

        inline constexpr Vector2 Clamp(const Vector2& Lower, const Vector2& Upper) const noexcept
        {
            return Min(Upper).Max(Lower);
        }
    };

    inline constexpr Vector2 operator*(float Scalar, const Vector2& Value) noexcept { return Value * Scalar; }

    struct Rect
    {
        float X = 0.f;
        float Y = 0.f;
        float Width = 0.f;
        float Height = 0.f;

        static constexpr Rect FromPositionSize(const Vector2& Position, const Vector2& Size) noexcept
        {
            return {Position.X, Position.Y, Size.X, Size.Y};
        }

        inline constexpr bool operator==(const Rect&) const noexcept = default;

        inline constexpr Vector2 GetPosition() const noexcept { return {X, Y}; }
        inline constexpr Vector2 GetSize() const noexcept { return {Width, Height}; }
        inline constexpr Vector2 GetCenter() const noexcept { return {X + Width * 0.5f, Y + Height * 0.5f}; }

        inline constexpr Rect Offset(const Vector2& Delta) const noexcept
        {
            return {X + Delta.X, Y + Delta.Y, Width, Height};
        }

        inline constexpr Rect Inflate(float Amount) const noexcept
        {
            return {X - Amount, Y - Amount, (std::max)(0.f, Width + Amount * 2.f),
                    (std::max)(0.f, Height + Amount * 2.f)};
        }

        inline constexpr bool Contains(const Vector2& Point) const noexcept
        {
            return Point.X >= X && Point.X <= X + Width && Point.Y >= Y && Point.Y <= Y + Height;
        }

        inline constexpr bool Overlaps(const Rect& Other) const noexcept
        {
            return X < Other.X + Other.Width && X + Width > Other.X && Y < Other.Y + Other.Height &&
                   Y + Height > Other.Y;
        }
    };

    // 8 bits per channel, R in the low byte like DXGI_FORMAT_R8G8B8A8_UNORM.
    struct Color
    {
        std::uint8_t R = 255;
        std::uint8_t G = 255;
        std::uint8_t B = 255;
        std::uint8_t A = 255;

        inline constexpr bool operator==(const Color&) const noexcept = default;

        inline constexpr std::uint32_t ToPacked() const noexcept
        {
            return static_cast<std::uint32_t>(R) | (static_cast<std::uint32_t>(G) << 8) |
                   (static_cast<std::uint32_t>(B) << 16) | (static_cast<std::uint32_t>(A) << 24);
        }

        static constexpr Color FromPacked(std::uint32_t Packed) noexcept
        {
            return {static_cast<std::uint8_t>(Packed), static_cast<std::uint8_t>(Packed >> 8),
                    static_cast<std::uint8_t>(Packed >> 16), static_cast<std::uint8_t>(Packed >> 24)};
        }

        inline constexpr Color Lerp(const Color& Goal, float Alpha) const noexcept
        {
            const float Clamped = std::clamp(Alpha, 0.f, 1.f);
            const auto Blend = [Clamped](std::uint8_t From, std::uint8_t To) {
                return static_cast<std::uint8_t>(From + (To - From) * Clamped);
            };
            return {Blend(R, Goal.R), Blend(G, Goal.G), Blend(B, Goal.B), Blend(A, Goal.A)};
        }
    };
} // namespace Immediate
