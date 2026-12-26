// Text layout shared by the renderer (render/text.cpp) and the scripts' text questions
// (script/api_text.cpp): how a text breaks into lines in a font (RenderObject_Text's wrapping,
// GetTextXDimInternal), without any drawing - so both always agree.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace tt {

struct FontData;
struct Agent;
class World;

// [begin, end) of each line of `text`: a line ends at '\n' / '\r' (or "\r\n"), and - when `width`
// > 10 (RenderObject_Text::SetWidth wraps above 10) - before a word that would pass `width` (font
// pixels: "Text Width" x 100 / mFontScale). A character advances its glyph's width x `kern`, a tab
// two of them.
std::vector<std::pair<size_t, size_t>> text_lines(const FontData &font, const std::string &text, float kern, float width);

// The character of a text agent nearest a viewport point (0..1, as the cursor), laid out as the
// renderer draws it (its "Text String", font, scale, kerning, leading, offset, alignment): on the
// line under vy (the nearest line), its byte index, spaces skipped; -1 if there is none or x is more
// than a character's width past the line's ends
int text_char_at(World &w, Agent *a, float vx, float vy);

}  // namespace tt
