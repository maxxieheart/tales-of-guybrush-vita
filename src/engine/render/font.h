// Fonts (.font = Font: mName, mbFiltered, mHeight, mWiiScale, mFontScale, mGlyphInfo, mTexturePages).
// Font::GetGlyphInfo 0x21a6b0: the glyph of a character code (0..255), or glyph 0 when the code's
// rectangle is empty. A glyph: its texture page, its rectangle on the page (texture coordinates
// 0..1: left, right, top, bottom) and its size in pixels (mWidth, mHeight). The pages are
// T3Textures stored in the font file.
#pragma once

#include <string>
#include <vector>

#include "render/texture.h"

namespace tt {

class ResourceSystem;

// Russian (the PC data's russian.langdb: Windows-1251): the game's fonts have Latin letters at
// 0xC0 - 0xFF. With the port's Cyrillic atlas compiled in (render/cyrillic_glyphs.inc, made by
// tools/fonts/make_cyrillic.py from a free font), each font gets those letters too - fitted to its
// own baseline and capital height - and glyph() gives them while the game language is Russian.
void fonts_use_cyrillic(bool on);   // (DialogStore, when the game language database changes)
bool fonts_have_cyrillic();         // the atlas is compiled in
extern bool g_fonts_cyrillic;

// The title screen's language flags (the port's own: drawn here, not from the game's data - the
// PC data has none, the iPad's are English and German only): character codes kFlagFirst + 0..3 are
// the flags of English (the Union Jack), French, German and Russian; + 4..7 the same faded (the
// languages not chosen, as the iPad's menu - there at alpha 0.25). Each is about the
// size of its capitals.
constexpr unsigned char kFlagFirst = 0x10;
constexpr int kFlagCount = 4;

struct FontData {
    std::string name;
    float height = 0;       // mHeight: a line, in pixels
    float font_scale = 1;   // mFontScale (Text Width / mFontScale: RenderObject_Text::GetWidth)
    bool filtered = true;
    // (image: a coloured picture - drawn in white, no shadow; alpha: its opacity)
    struct Glyph { int page = 0; float left = 0, right = 0, top = 0, bottom = 0, width = 0, height = 0; bool image = false; float alpha = 1; };
    std::vector<Glyph> glyphs;
    std::vector<TextureImage> pages;   // RGBA8
    std::vector<Glyph> cyr;   // 256 or none: the Cyrillic letters (width 0: none at that code)
    std::vector<Glyph> flags; // kFlagFirst..: the port's language flags (see below), or none
    const Glyph &glyph(unsigned char c) const {
        static const Glyph none;
        if (c >= kFlagFirst && c < kFlagFirst + 2 * kFlagCount && !flags.empty()) return flags[c - kFlagFirst];
        if (g_fonts_cyrillic && !cyr.empty() && cyr[c].width > 0) return cyr[c];
        if (c >= glyphs.size()) return glyphs.empty() ? none : glyphs[0];
        const Glyph &g = glyphs[c];
        return g.right - g.left != 0 ? g : glyphs[0];
    }
};

// by name, kept once read; nullptr if missing or unreadable
const FontData *load_font(ResourceSystem &res, const std::string &name);

}  // namespace tt
