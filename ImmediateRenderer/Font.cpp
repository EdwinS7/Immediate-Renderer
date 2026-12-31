#include "Font.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

#include <ft2build.h>
#include FT_FREETYPE_H

namespace Immediate
{
    namespace
    {
        constexpr std::uint32_t AtlasSize = 1024;
        constexpr std::uint32_t AtlasPadding = 2;

        std::vector<std::uint8_t> LoadFile(const std::string& Path)
        {
            std::ifstream Stream(Path, std::ios::in | std::ios::binary | std::ios::ate);
            if (!Stream)
                return {};
            const std::size_t Size = static_cast<std::size_t>(Stream.tellg());
            Stream.seekg(0, std::ios::beg);
            std::vector<std::uint8_t> Data(Size);
            if (Size > 0)
                Stream.read(reinterpret_cast<char*>(Data.data()), static_cast<std::streamsize>(Size));
            return Data;
        }

        // Convert any supported bitmap into RGBA8 pixels (white with coverage alpha).
        void ConvertBitmap(const FT_Bitmap& Bitmap, std::vector<std::uint8_t>& Pixels)
        {
            const std::size_t PixelCount = static_cast<std::size_t>(Bitmap.width) * Bitmap.rows;
            Pixels.resize(PixelCount * 4);
            for (unsigned Y = 0; Y < Bitmap.rows; ++Y)
            {
                const unsigned char* Row = Bitmap.buffer + static_cast<std::ptrdiff_t>(Y) * Bitmap.pitch;
                std::uint8_t* Out = Pixels.data() + static_cast<std::size_t>(Y) * Bitmap.width * 4;
                for (unsigned X = 0; X < Bitmap.width; ++X)
                {
                    unsigned int Coverage = 0;
                    switch (Bitmap.pixel_mode)
                    {
                    case FT_PIXEL_MODE_GRAY:
                        Coverage = Row[X];
                        break;
                    case FT_PIXEL_MODE_MONO:
                        Coverage = (Row[X / 8] & (0x80u >> (X % 8))) != 0 ? 255u : 0u;
                        break;
                    default:
                        Coverage = 0;
                        break;
                    }

                    Out[X * 4 + 0] = 255;
                    Out[X * 4 + 1] = 255;
                    Out[X * 4 + 2] = 255;
                    Out[X * 4 + 3] = static_cast<std::uint8_t>(Coverage);
                }
            }
        }
    } // namespace

    Font::Font(TextureDevice& OwningDevice, FontDescription FontSettings)
        : Device(OwningDevice), Description(std::move(FontSettings))
    {
    }

    Font::~Font()
    {
        for (const auto& Page : Pages)
        {
            if (Page.Handle.IsValid())
                Device.DestroyTexture(Page.Handle);
        }
        if (Face)
            FT_Done_Face(Face);
        if (Library)
            FT_Done_FreeType(Library);
    }

    std::unique_ptr<Font> Font::Load(TextureDevice& Device, FontDescription Description)
    {
        auto LoadedFont = std::unique_ptr<Font>(new Font(Device, std::move(Description)));
        if (!LoadedFont->Initialize())
            return nullptr;
        return LoadedFont;
    }

    bool Font::Initialize()
    {
        FileData = LoadFile(Description.FilePath);
        if (FileData.empty())
            return false;

        if (FT_Init_FreeType(&Library) != 0)
            return false;

        if (FT_New_Memory_Face(Library, FileData.data(), static_cast<FT_Long>(FileData.size()), 0, &Face) != 0)
        {
            FT_Done_FreeType(Library);
            Library = nullptr;
            return false;
        }

        if (FT_Set_Pixel_Sizes(Face, 0, static_cast<FT_UInt>(Description.PixelSize)) != 0)
        {
            FT_Done_Face(Face);
            Face = nullptr;
            FT_Done_FreeType(Library);
            Library = nullptr;
            return false;
        }

        LineAdvance = static_cast<float>(Face->size->metrics.height) / 64.f;
        Ascender = static_cast<float>(Face->size->metrics.ascender) / 64.f;

        // Cap height for optical centering; same rule as the retained renderer:
        // the rasterized 'H', falling back to 70% of the ascender.
        if (const Glyph* Capital = GetGlyph(U'H'))
            CapHeight = Capital->Bearing.Y;
        else
            CapHeight = std::round(Ascender * 0.7f);
        return true;
    }

    bool Font::AddAtlasPage()
    {
        if (Pages.size() >= 256)
            return false;

        AtlasPage Page;
        Page.Size = AtlasSize;

        // Zero the page once through a scratch buffer (not retained per page)
        // so the GPU texture starts fully transparent.
        const std::size_t PageBytes = static_cast<std::size_t>(AtlasSize) * AtlasSize * 4;
        if (PageScratch.size() != PageBytes)
            PageScratch.assign(PageBytes, 0);
        else
            std::fill(PageScratch.begin(), PageScratch.end(), static_cast<std::uint8_t>(0));

        Page.Handle = Device.CreateTexture(AtlasSize, AtlasSize, PageScratch.data());
        if (!Page.Handle.IsValid())
            return false;

        Page.Slot = Device.GetTextureSlot(Page.Handle);
        if (Page.Slot == TextureDevice::NoTextureSlot)
        {
            Device.DestroyTexture(Page.Handle);
            return false;
        }

        Pages.push_back(std::move(Page));
        return true;
    }

    bool Font::RasterizeGlyph(char32_t Codepoint, Glyph& Result)
    {
        FT_Error Error = FT_Load_Char(Face, Codepoint, FT_LOAD_RENDER | FT_LOAD_TARGET_LIGHT);
        if (Error != 0)
            return false;

        const FT_Bitmap& Bitmap = Face->glyph->bitmap;

        Result.Texture = 0;
        Result.Bearing = {static_cast<float>(Face->glyph->bitmap_left), static_cast<float>(Face->glyph->bitmap_top)};
        Result.Size = {static_cast<float>(Bitmap.width), static_cast<float>(Bitmap.rows)};
        Result.Advance = static_cast<float>(Face->glyph->advance.x) / 64.f;
        Result.TexMin = {0.f, 0.f};
        Result.TexMax = {0.f, 0.f};

        if (Bitmap.width == 0 || Bitmap.rows == 0 || !Bitmap.buffer)
            return true; // blank glyph (e.g. space): advance without pixels

        ConvertBitmap(Bitmap, GlyphPixels);

        if (!PackIntoAtlasPage(Bitmap.width, Bitmap.rows, GlyphPixels.data(), Result))
            return false;

        return true;
    }

    bool Font::PackIntoAtlasPage(std::uint32_t Width, std::uint32_t Height, const std::uint8_t* Pixels,
                                 Glyph& Result)
    {
        // Shelf allocator. Placement is computed without mutating the page, so
        // a page that cannot hold the glyph is left completely untouched (the
        // old version advanced the cursor before checking, which leaked space
        // and could desynchronise shelves).
        const auto TryPlace = [](AtlasPage& Page, std::uint32_t GlyphWidth, std::uint32_t GlyphHeight,
                                 std::uint32_t& OutX, std::uint32_t& OutY) -> bool {
            std::uint32_t X = Page.CursorX;
            std::uint32_t Y = Page.CursorY;
            std::uint32_t Shelf = Page.ShelfHeight;

            if (Shelf > 0 && GlyphHeight > Shelf)
            {
                // Taller than the current shelf: start a new row.
                Y += Shelf + AtlasPadding;
                X = 0;
                Shelf = 0;
            }
            if (Shelf == 0)
            {
                if (X > 0)
                    Y += Page.ShelfHeight + AtlasPadding;
                Shelf = GlyphHeight;
            }
            if (X > 0 && X + GlyphWidth + AtlasPadding > Page.Size)
            {
                // Row full: next row.
                Y += Shelf + AtlasPadding;
                X = 0;
                Shelf = GlyphHeight;
            }
            if (Y + GlyphHeight > Page.Size)
                return false;

            OutX = X;
            OutY = Y;
            return true;
        };

        const auto Commit = [this](AtlasPage& Page, std::uint32_t GlyphWidth, std::uint32_t GlyphHeight,
                                   std::uint32_t DestX, std::uint32_t DestY, const std::uint8_t* GlyphPixels,
                                   Glyph& Result) {
            Result.Texture = Page.Slot;
            Result.TexMin = {static_cast<float>(DestX) / Page.Size, static_cast<float>(DestY) / Page.Size};
            Result.TexMax = {static_cast<float>(DestX + GlyphWidth) / Page.Size,
                             static_cast<float>(DestY + GlyphHeight) / Page.Size};

            Page.CursorX = DestX + GlyphWidth + AtlasPadding;
            Page.CursorY = DestY;
            Page.ShelfHeight = (std::max)(Page.ShelfHeight, GlyphHeight);

            // Upload only the new glyph's region.
            Device.UpdateTexture(Page.Handle, DestX, DestY, GlyphWidth, GlyphHeight, GlyphPixels);
        };

        if (Width > AtlasSize || Height > AtlasSize)
            return false;

        for (AtlasPage& Page : Pages)
        {
            std::uint32_t X = 0;
            std::uint32_t Y = 0;
            if (!TryPlace(Page, Width, Height, X, Y))
                continue;
            Commit(Page, Width, Height, X, Y, Pixels, Result);
            return true;
        }

        // A new page.
        if (!AddAtlasPage())
            return false;

        auto& Page = Pages.back();
        Commit(Page, Width, Height, 0, 0, Pixels, Result);
        return true;
    }

    std::uint32_t Font::GetAtlasTexture() const noexcept
    {
        return Pages.empty() ? 0 : Pages.front().Slot;
    }

    const Glyph* Font::GetGlyph(char32_t Codepoint)
    {
        auto Iter = Glyphs.find(Codepoint);
        if (Iter != Glyphs.end())
            return &Iter->second;

        Glyph Result;
        if (!RasterizeGlyph(Codepoint, Result))
            return nullptr;

        auto [InsertIter, _] = Glyphs.emplace(Codepoint, Result);
        return &InsertIter->second;
    }
} // namespace Immediate