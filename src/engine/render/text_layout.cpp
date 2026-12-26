#include "render/text_layout.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "props/property_set.h"
#include "render/font.h"
#include "resource.h"
#include "scene/world.h"

namespace tt {

std::vector<std::pair<size_t, size_t>> text_lines(const FontData &font, const std::string &text, float kern, float width) {
    const bool wrap = width > 10;
    auto adv = [&](unsigned char c) { return font.glyph(c).width * kern * (c == 9 ? 2 : 1); };
    std::vector<std::pair<size_t, size_t>> lines;
    size_t begin = 0;
    float x = 0;
    for (size_t i = 0; i <= text.size(); i++) {
        if (i == text.size()) { lines.push_back({begin, i}); break; }
        unsigned char c = (unsigned char)text[i];
        if (c == '\n' || c == '\r') {
            lines.push_back({begin, i});
            // RenderObject_Text::GetLines 0x232d5c: CR and LF are each a line break - a CRLF file makes
            // two (credits.txt: its Text Leading 0.5 makes up for it; the port's one break put the
            // credits' lines half on top of each other). TOMI_CRLF_ONE_BREAK=1: one break, as before
            static const bool one = getenv("TOMI_CRLF_ONE_BREAK") != nullptr;
            if (one && c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') i++;
            begin = i + 1;
            x = 0;
            continue;
        }
        if (wrap && c == ' ' && i > begin) {
            float word = 0;
            for (size_t j = i + 1; j < text.size() && text[j] != ' ' && text[j] != '\n' && text[j] != '\r'; j++) word += adv((unsigned char)text[j]);
            if (x + adv(' ') + word > width) {
                lines.push_back({begin, i});
                begin = i + 1;
                x = 0;
                continue;
            }
        }
        x += adv(c);
    }
    return lines;
}

namespace {

// (the text properties, read as render/text.cpp reads them)
const PropertySetKey *tkey(World &w, Agent *a, const char *name) {
    return a->props ? a->props->find(crc64(name), w.props()) : nullptr;
}
float tfloat(World &w, Agent *a, const char *name, float dflt) {
    const PropertySetKey *k = tkey(w, a, name);
    return k ? (float)k->value.f : dflt;
}
Vec3 tvec(World &w, Agent *a, const char *name, Vec3 dflt) {
    const PropertySetKey *k = tkey(w, a, name);
    if (!k || k->value.items.size() < 2) return dflt;
    Vec3 v{(float)k->value.items[0].f, (float)k->value.items[1].f, 0};
    if (k->value.items.size() >= 3) v.z = (float)k->value.items[2].f;
    return v;
}
int talign(World &w, Agent *a, const char *name, int dflt) {
    const PropertySetKey *k = tkey(w, a, name);
    if (!k) return dflt;
    if (const MetaValue *m = k->value.member("mAlignmentType")) return (int)m->i;
    return dflt;
}

}  // namespace

int text_char_at(World &w, Agent *a, float vx, float vy) {
    if (!a || !a->scene) return -1;
    Camera *cam = a->scene->view_camera();
    const PropertySetKey *ks = tkey(w, a, "Text String"), *kf = tkey(w, a, "Text Font");
    if (!cam || !ks || !kf || ks->value.s.empty() || kf->value.s.empty() || w.viewport_h <= 0) return -1;
    const std::string &text = ks->value.s;
    const FontData *font = load_font(w.resources(), kf->value.s);
    if (!font) return -1;
    // (as draw_texts)
    const Vec3 ref = tvec(w, a, "Text Reference Screen Size", {800, 600, 0});
    const float H = ref.y > 0 ? ref.y : 600, W = H * (float)w.viewport_w / (float)w.viewport_h;
    const Vec3 off = tvec(w, a, "Text Offset", {0, 0, 0});
    const Vec3 p = world_to_viewport(*cam, world_transform(a).trans + off, w.viewport_w, w.viewport_h);
    const Vec3 np = tvec(w, a, "Non-Proportional Text Scale", {1, 1, 1});
    const float scale = tfloat(w, a, "Text Scale", 1), sx = scale * np.x, sy = scale * np.y;
    const float kern = tfloat(w, a, "Text Kerning", 1);
    const float width = tfloat(w, a, "Text Width", 0) * 100.0f / font->font_scale;
    const int ha = talign(w, a, "Text Alignment Horizontal", 2);
    auto adv = [&](unsigned char c) { return font->glyph(c).width * kern * (c == 9 ? 2 : 1) * sx; };
    const auto lines = text_lines(*font, text, kern, width);
    if (lines.empty()) return -1;
    // the line under vy (as draw_texts: the block's top by the vertical alignment, lines down from it)
    const int va = talign(w, a, "Text Alignment Vertical", 0);
    const float line_h = font->height * tfloat(w, a, "Text Leading", 1) * sy, block_h = line_h * (float)lines.size();
    const float ay = (1 - p.y) * H, top = va == 8 ? ay : va == 0x20 ? ay + block_h : ay + block_h * 0.5f;
    const float yb = (1 - vy) * H;
    size_t li = line_h > 0 ? (size_t)std::max(0.0f, std::floor((top - yb) / line_h)) : 0;
    li = std::min(li, lines.size() - 1);
    float lw = 0;
    for (size_t i = lines[li].first; i < lines[li].second; i++) lw += adv((unsigned char)text[i]);
    float pen = p.x * W + (ha == 1 ? 0 : ha == 2 ? -lw * 0.5f : -lw);
    const float x = vx * W;
    int best = -1;
    float best_d = 0;
    for (size_t i = lines[li].first; i < lines[li].second; i++) {
        const float a_ = adv((unsigned char)text[i]);
        if (text[i] != ' ') {
            const float d = std::fabs(x - (pen + a_ * 0.5f));
            if (d <= a_ * 1.5f && (best < 0 || d < best_d)) { best = (int)i; best_d = d; }
        }
        pen += a_;
    }
    return best;
}

}  // namespace tt
