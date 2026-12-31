// Text-atlas fallback for builds without FreeType (currently the Emscripten /
// WebGL target). FreeType is not linked there, so Font::Load returns nullptr
// and GetGlyph returns nullptr; DrawList::AddText therefore emits no geometry.
// This keeps the renderer linkable on web without pulling in FreeType.
// CMakeLists.txt compiles this file instead of Font.cpp under Emscripten.

#include "Font.h"

namespace Immediate
{
    std::unique_ptr<Font> Font::Load(TextureDevice&, FontDescription) { return nullptr; }

    Font::~Font() = default;

    const Glyph* Font::GetGlyph(char32_t) { return nullptr; }

    std::uint32_t Font::GetAtlasTexture() const noexcept { return 0; }
} // namespace Immediate