#pragma once

// A FreeType text atlas. Glyphs are rasterized on demand and packed into
// 1024x1024 RGBA8 atlas pages that are owned by a TextureDevice.

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "Renderer.h"

struct FT_FaceRec_;
struct FT_LibraryRec_;

namespace Immediate
{
    enum class FontStyle
    {
        Normal,
        Bold
    };

    struct FontDescription
    {
        std::string FilePath;
        int PixelSize = 16;
        FontStyle Style = FontStyle::Normal;
    };

    // One rasterized glyph. Texture is 0 for blank glyphs.
    struct Glyph
    {
        std::uint32_t Texture = 0; // atlas page slot
        Vector2 TexMin;            // normalized
        Vector2 TexMax;            // normalized
        Vector2 Bearing;           // offset from the origin (baseline)
        Vector2 Size;              // size of the rasterized bitmap
        float Advance = 0.f;       // horizontal advance
    };

    class Font
    {
    public:
        // nullptr on failure. Owns its pages; must outlive any Text using it.
        static std::unique_ptr<Font> Load(TextureDevice& Device, FontDescription Description);

        ~Font();
        Font(const Font&) = delete;
        Font& operator=(const Font&) = delete;

        // Rasterizes on first use; nullptr if the glyph cannot be rendered.
        const Glyph* GetGlyph(char32_t Codepoint);

        float GetAscender() const noexcept { return Ascender; }
        float GetLineAdvance() const noexcept { return LineAdvance; }
        float GetCapHeight() const noexcept { return CapHeight; }

        // Texture slots used by the glyphs. Solid shapes use the renderer's fallback.
        std::uint32_t GetAtlasTexture() const noexcept;
        Vector2 GetWhiteTexCoord() const noexcept { return {0.5f, 0.5f}; }

    private:
        struct AtlasPage
        {
            TextureHandle Handle;
            std::uint32_t Slot = 0;
            std::uint32_t Size = 0;
            std::uint32_t CursorX = 0;
            std::uint32_t CursorY = 0;
            std::uint32_t ShelfHeight = 0;
        };

        Font(TextureDevice& OwningDevice, FontDescription FontSettings);

        bool Initialize();
        bool RasterizeGlyph(char32_t Codepoint, Glyph& Result);
        bool PackIntoAtlasPage(std::uint32_t Width, std::uint32_t Height, const std::uint8_t* Pixels,
                               Glyph& Result);
        bool AddAtlasPage();

        TextureDevice& Device;
        FontDescription Description;
        std::vector<std::uint8_t> FileData;
        FT_FaceRec_* Face = nullptr;
        FT_LibraryRec_* Library = nullptr;
        float LineAdvance = 0.f;
        float Ascender = 0.f;
        float CapHeight = 0.f;

        // Scratch buffers reused across glyphs; never grow beyond one glyph/page.
        std::vector<std::uint8_t> GlyphPixels;
        std::vector<std::uint8_t> PageScratch;

        std::vector<AtlasPage> Pages;
        std::unordered_map<char32_t, Glyph> Glyphs;
    };
} // namespace Immediate
