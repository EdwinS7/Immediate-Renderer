#pragma once

// UTF-8 helpers shared by the GUI layer. A port of the retained renderer's
// Strings namespace: the same decode/encode semantics.

#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace Immediate::Strings
{
    inline constexpr char32_t InvalidCodepoint = static_cast<char32_t>(-1);

    // Skips bad bytes. Returns InvalidCodepoint at the end.
    inline char32_t DecodeNextUtf8(std::string_view Text, std::size_t& Offset) noexcept
    {
        while (Offset < Text.size())
        {
            const auto Lead = static_cast<unsigned char>(Text[Offset]);
            std::size_t Length = 0;
            char32_t Codepoint = 0;

            if (Lead < 0x80u)
            {
                ++Offset;
                return Lead;
            }
            if ((Lead & 0xE0u) == 0xC0u)
            {
                Length = 2;
                Codepoint = Lead & 0x1Fu;
            }
            else if ((Lead & 0xF0u) == 0xE0u)
            {
                Length = 3;
                Codepoint = Lead & 0x0Fu;
            }
            else if ((Lead & 0xF8u) == 0xF0u)
            {
                Length = 4;
                Codepoint = Lead & 0x07u;
            }

            bool Valid = Length != 0 && Offset + Length <= Text.size();
            for (std::size_t Index = 1; Valid && Index < Length; ++Index)
            {
                const auto Byte = static_cast<unsigned char>(Text[Offset + Index]);
                Valid = (Byte & 0xC0u) == 0x80u;
                Codepoint = (Codepoint << 6) | (Byte & 0x3Fu);
            }

            if (Valid)
            {
                Offset += Length;
                return Codepoint;
            }
            ++Offset;
        }
        return InvalidCodepoint;
    }

    inline std::string EncodeUtf8(char32_t Codepoint)
    {
        const auto Byte = [](char32_t Value) { return static_cast<char>(Value); };
        const auto Tail = [Byte](char32_t Value) { return Byte(0x80u | (Value & 0x3Fu)); };

        if (Codepoint < 0x80u)
            return {Byte(Codepoint)};
        if (Codepoint < 0x800u)
            return {Byte(0xC0u | (Codepoint >> 6)), Tail(Codepoint)};
        if (Codepoint < 0x10000u)
            return {Byte(0xE0u | (Codepoint >> 12)), Tail(Codepoint >> 6), Tail(Codepoint)};
        return {Byte(0xF0u | (Codepoint >> 18)), Tail(Codepoint >> 12), Tail(Codepoint >> 6), Tail(Codepoint)};
    }

    inline std::vector<char32_t> Utf8ToUtf32(std::string_view Text)
    {
        std::vector<char32_t> Result;
        Result.reserve(Text.size());

        std::size_t Offset = 0;
        for (char32_t Codepoint = DecodeNextUtf8(Text, Offset); Codepoint != InvalidCodepoint;
             Codepoint = DecodeNextUtf8(Text, Offset))
        {
            Result.push_back(Codepoint);
        }
        return Result;
    }

    inline std::string FormatByteSize(std::size_t Bytes)
    {
        constexpr double Kilobyte = 1024.0;
        constexpr double Megabyte = Kilobyte * Kilobyte;
        const auto Value = static_cast<double>(Bytes);

        if (Value >= Megabyte)
            return std::format("{:.2f} MB", Value / Megabyte);
        if (Value >= Kilobyte)
            return std::format("{:.2f} KB", Value / Kilobyte);
        return std::format("{} bytes", Bytes);
    }
} // namespace Immediate::Strings