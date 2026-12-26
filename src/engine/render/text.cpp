// Text agents (iPad RenderObject_Text: CreateText 0x233af0, RenderFX 0x2352d4, the GetText*Dim /
// GetX/YOffset helpers 0x2321a0..0x2327cc), drawn over the picture.
//
// An agent shows text when it has "Text String" and "Text Font" and is not hidden. RenderFX places
// it as a 2D overlay: the agent's position (plus "Text Offset") through its scene's view camera to
// a viewport point (Camera::WorldPosToViewportPos), then an orthographic space of the "Text
// Reference Screen Size"'s height (default 800 x 600; the UI uses 1920 x 1080) and the viewport's
// shape - x = point.x * width, y = (1 - point.y) * height, y up.
// Layout in font pixels: a character advances its glyph's mWidth x "Text Kerning" (+0x4f0), a line
// is the font's mHeight x "Text Leading" (+0x4f4); everything times "Text Scale" (+0x4e0) and
// "Non-Proportional Text Scale". Words wrap at "Text Width" x 100 / mFontScale
// (RenderObject_Text::SetWidth 0x231cf4 stores width x 100 and wraps above 10; GetWidth 0x2321a0
// divides by mFontScale). "Text Max Lines To Display" (0: all) makes pages of that many lines
// (ComputePages 0x232914); the one shown (ComputeCurPage 0x232cd4) is the last whose first
// character, over the text's length, is not past the share of the bound subtitle played
// (GetPercentToDisplay: its time over its length less 0.75 s) - without a subtitle the first.
// Alignment (+0x4d4, SetHorizontal / VerticalAlignment 0x231cd0 / 0x231d74, the TextAlignmentType's
// value as the flags): horizontal 1 left, 2 centre, otherwise right (GetXOffset); vertical 8 the
// first line under the point, 0x20 the last line on it, otherwise centred (GetYOffset).
// "Text Shadow Height" > 0: the text in "Text Shadow Color" first, that many pixels down-right.
// "Text Background": a box in "Text Background Color" behind the text, at least "Text Min Width" x "Text Min Height" (in the
// units of "Text Width") around the same point. The game uses it as a sheet over the whole picture, with no text or a
// blank: the fade to black between places and the white flash of the explosions (ui_overlay, ui_overlay_fadeIn / Out.chore),
// the dark behind the open inventory and menu (ui_inventory_fadeOutBlocker, ui_menu_blocker), the dark behind Guybrush
// when the pox flares up (fx_textBackground, at its own depth), the end card. For a box round a text (only the debug
// buttons have one) the original may leave a margin that is not known here.
// Not here: extrude, skew, confine, a page advanced by a button (TextAdvancePage), text from dialog
// resources ("Text Dialog File"), the percentage / playback speed, render layers.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include "gfx_gl.h"
#include "gl_api.h"
}
#include "platform.h"
#include "props/property_set.h"
#include "render/font.h"
#include "render/text_layout.h"
#include "render/renderer.h"
#include "resource.h"
#include "scene/world.h"

namespace tt {

namespace {

const char *kTextVS =
    "attribute vec2 a_pos;\n"
    "attribute vec2 a_uv;\n"
    "attribute vec4 a_col;\n"
    "uniform mat4 u_mvp;\n"
    "varying vec2 v_uv;\n"
    "varying vec4 v_col;\n"
    "void main()\n"
    "{\n"
    "  v_uv = a_uv;\n"
    "  v_col = a_col;\n"
    "  gl_Position = u_mvp * vec4(a_pos, 0.0, 1.0);\n"
    "}\n";

const char *kTextFS =
    "uniform sampler2D u_tex;\n"
    "varying vec2 v_uv;\n"
    "varying vec4 v_col;\n"
    "void main()\n"
    "{\n"
    "  vec4 c = texture2D(u_tex, v_uv);\n"
    "  gl_FragColor = vec4(c.rgb * v_col.rgb, c.a * v_col.a);\n"
    "}\n";

const PropertySetKey *tkey(World &w, Agent *a, const char *name) {
    return a->props ? a->props->find(crc64(name), w.props()) : nullptr;
}
float tfloat(World &w, Agent *a, const char *name, float dflt) {
    const PropertySetKey *k = tkey(w, a, name);
    return k ? (float)k->value.f : dflt;
}
int tint(World &w, Agent *a, const char *name, int dflt) {
    const PropertySetKey *k = tkey(w, a, name);
    return k ? (int)k->value.i : dflt;
}
void tcolor(World &w, Agent *a, const char *name, float c[4], float r, float g, float b, float al) {
    c[0] = r; c[1] = g; c[2] = b; c[3] = al;
    const PropertySetKey *k = tkey(w, a, name);
    if (!k) return;
    const char *n[4] = {"r", "g", "b", "a"};
    for (int i = 0; i < 4; i++)
        if (const MetaValue *m = k->value.member(n[i])) c[i] = (float)m->f;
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

struct Vert { float x, y, u, v, r, g, b, a; };

// TOMI_NO_TEXT_BOXES=1, or no-text-boxes.txt in the data folder: no "Text Background", as before 2026-12-23
bool no_text_boxes() {
    static const bool off = [] {
        if (getenv("TOMI_NO_TEXT_BOXES")) return true;
        PlatFile *f = plat_file_open("no-text-boxes.txt");
        if (f) plat_file_close(f);
        if (f) plat_log(PLAT_LOG_INFO, "no-text-boxes.txt: no fades and dark sheets");
        return f != nullptr;
    }();
    return off;
}

}  // namespace

bool Renderer::init_text() {
    static const char *const attribs[] = {"a_pos", "a_uv", "a_col", nullptr};
    text_prog_ = gl_api_program(kTextVS, kTextFS, attribs, "text");
    if (!text_prog_) return false;
    tu_mvp_ = glGetUniformLocation(text_prog_, "u_mvp");
    tu_tex_ = glGetUniformLocation(text_prog_, "u_tex");
    glGenBuffers(1, &text_vbo_);
    return true;
}

const std::vector<Agent *> &Renderer::text_agents(Scene &s) {
    AgentPick &t = text_agents_[&s];
    static const bool every = getenv("TOMI_TEXT_AGENTS_EVERY_FRAME") != nullptr;   // (as before, to compare)
    t.update(w_, w_.props(), s, every, [&](Agent *a) { return tkey(w_, a, "Text Font") ? 1 : 0; });
    return t.of[1];
}

void Renderer::text_queries(std::vector<std::pair<std::string, std::string>> &items, std::vector<std::string> &agents) {
    items.clear();
    agents.clear();
    World &w = w_;
    for (const auto &sp : w.scenes()) {
        if (!sp->drawable()) continue;   // (draw_texts runs for the drawn scenes)
        for (Agent *a : text_agents(*sp)) {   // (as draw_texts: shown text agents with a font)
            if (a->hidden) continue;
            const PropertySetKey *ks = tkey(w, a, "Text String"), *kf = tkey(w, a, "Text Font");
            if (!kf || kf->value.s.empty()) continue;
            agents.push_back(a->name);
            if (ks && !ks->value.s.empty()) continue;
            const PropertySetKey *kd = tkey(w, a, "Text Dialog File"), *ki = tkey(w, a, "Text Dialog Text Resource");
            if (kd && !kd->value.s.empty() && ki && !ki->value.s.empty()) items.push_back({kd->value.s, ki->value.s});
        }
    }
}

void Renderer::draw_texts(Scene &s, Camera &cam, int vw, int vh, const std::vector<Agent *> *only) {
    if (!text_prog_) return;
    World &w = w_;
    // every text of the scene goes into one vertex list, uploaded once and drawn in runs per font
    // page (one upload per box dropped Vita3K from 56 to 46 fps)
    std::vector<Vert> all;
    struct Run { unsigned tex; size_t first, count; float z; bool depth; };
    std::vector<Run> runs;
    for (Agent *a : only ? *only : text_agents(s)) {
        if (a->hidden) continue;
        if (!only && !texts_done_.empty() && std::find(texts_done_.begin(), texts_done_.end(), a) != texts_done_.end()) continue;
        const PropertySetKey *ks = tkey(w, a, "Text String"), *kf = tkey(w, a, "Text Font");
        if (!kf || kf->value.s.empty()) continue;
        std::string text = ks ? ks->value.s : "";
        if (text.empty() && text_lookup) {   // CreateText: the dialog resource's item
            const PropertySetKey *kd = tkey(w, a, "Text Dialog File"), *ki = tkey(w, a, "Text Dialog Text Resource");
            if (kd && !kd->value.s.empty() && ki && !ki->value.s.empty()) text = text_lookup(kd->value.s, ki->value.s);
        }
        // the box behind it: its colour's alpha is what the fades key. One with a depth of its own is left out where the
        // scene's depth is not at hand (depth of field on): it would lie over what stands in front of it
        const PropertySetKey *kb = tkey(w, a, "Text Background"), *kbz = tkey(w, a, "Text World Space Z");
        float bc[4] = {0, 0, 0, 0};
        if (kb && kb->value.i && !no_text_boxes() && (text_depth_ok_ || !kbz || !kbz->value.i)) tcolor(w, a, "Text Background Color", bc, 0, 0, 0, 1);
        const bool box = bc[3] > 0.001f;
        if (text.empty() && !box) continue;
        const FontData *font = load_font(w.resources(), kf->value.s);
        if (!font || font->pages.empty()) continue;
        std::vector<unsigned> &pages = font_pages_[font];
        if (pages.empty())
            for (const auto &p : font->pages)
                pages.push_back(p.levels.empty() ? white_ : gfx_gl_texture_rgba(p.width, p.height, p.levels[0].data()));

        // the reference space and the anchor
        Vec3 ref = tvec(w, a, "Text Reference Screen Size", {800, 600, 0});
        float H = ref.y > 0 ? ref.y : 600, W = H * (float)vw / (float)vh;
        Vec3 off = tvec(w, a, "Text Offset", {0, 0, 0});
        Vec3 p = world_to_viewport(cam, world_transform(a).trans + off, w.viewport_w, w.viewport_h);
        float ax = p.x * W, ay = (1 - p.y) * H;
        // "Text World Space Z" (RenderObject_Text::SetWorldSpaceZ, +0x580): the text at its point's
        // depth through the camera's projection, depth-tested (no depth writes) against the scene -
        // its own meshes in front hide it (the save menu's "story so far": the frame round its box
        // covers the lines scrolled out). Other texts: depth 0 of an orthographic camera, before
        // everything (the same as no test). p.z: the distance along the view.
        float tz = 0;
        bool tdepth = false;
        {
            const PropertySetKey *kz = tkey(w, a, "Text World Space Z");
            if (kz && kz->value.i && text_depth_ok_ && p.z > 0) {
                const float n = text_near_, f = text_far_;
                tz = ((f + n) * p.z - 2 * f * n) / ((f - n) * p.z);
                tdepth = true;
            }
        }

        float scale = tfloat(w, a, "Text Scale", 1);
        Vec3 np = tvec(w, a, "Non-Proportional Text Scale", {1, 1, 1});
        float sx = scale * np.x, sy = scale * np.y;
        float kern = tfloat(w, a, "Text Kerning", 1), lead = tfloat(w, a, "Text Leading", 1);
        float width = tfloat(w, a, "Text Width", 0) * 100.0f / font->font_scale;
        int max_lines = tint(w, a, "Text Max Lines To Display", 0);
        int ha = talign(w, a, "Text Alignment Horizontal", 2), va = talign(w, a, "Text Alignment Vertical", 0);
        float col[4], shc[4];
        tcolor(w, a, "Text Color", col, 1, 1, 1, 1);
        tcolor(w, a, "Text Shadow Color", shc, 0, 0, 0, 1);
        float shadow = tfloat(w, a, "Text Shadow Height", 0);

        // lines (GetTextXDimInternal: words wrap when the next word would pass the width;
        // render/text_layout.h, shared with the scripts' TextGetNumLines)
        auto adv = [&](unsigned char c) { return font->glyph(c).width * kern * (c == 9 ? 2 : 1); };
        std::vector<std::pair<size_t, size_t>> lines = text_lines(*font, text, kern, width);   // [begin, end) of each line
        if (max_lines > 0 && (int)lines.size() > max_lines) {
            const size_t npages = (lines.size() + (size_t)max_lines - 1) / (size_t)max_lines;
            size_t page = 0;
            const float p = text_progress ? text_progress(a->name) : -1.0f;
            if (p > 0 && !text.empty())
                for (size_t k = 1; k < npages; k++)
                    if ((float)lines[k * (size_t)max_lines].first / (float)text.size() <= p) page = k;
            const size_t from = page * (size_t)max_lines, to = std::min(lines.size(), from + (size_t)max_lines);
            lines = std::vector<std::pair<size_t, size_t>>(lines.begin() + (long)from, lines.begin() + (long)to);
        }
        if (lines.empty() && !box) continue;

        float line_h = font->height * lead * sy;
        float block_h = line_h * (float)lines.size();
        float top = va == 8 ? ay : va == 0x20 ? ay + block_h : ay + block_h * 0.5f;

        if (box) {
            float bw = tfloat(w, a, "Text Min Width", 0) * 100.0f / font->font_scale * sx, bh = tfloat(w, a, "Text Min Height", 0) * 100.0f / font->font_scale * sy;
            for (const auto &l : lines) {
                float lw = 0;
                for (size_t i = l.first; i < l.second; i++) lw += adv((unsigned char)text[i]);
                bw = std::max(bw, lw * sx);
            }
            bh = std::max(bh, block_h);
            const float x0 = ax + (ha == 1 ? 0 : ha == 2 ? -bw * 0.5f : -bw), x1 = x0 + bw;
            const float y1 = va == 8 ? ay : va == 0x20 ? ay + bh : ay + bh * 0.5f, y0 = y1 - bh;
            for (float &c : bc) c = std::min(1.0f, std::max(0.0f, c));   // (keyed a little over 1 at the explosions)
            const float X0 = x0 * 2 / W - 1, X1 = x1 * 2 / W - 1, Y0 = y0 * 2 / H - 1, Y1 = y1 * 2 / H - 1;
            runs.push_back({white_, all.size(), 6, tz, tdepth});
            for (const auto &q : {std::pair<float, float>{X0, Y1}, {X1, Y1}, {X1, Y0}, {X0, Y1}, {X1, Y0}, {X0, Y0}})
                all.push_back({q.first, q.second, 0.5f, 0.5f, bc[0], bc[1], bc[2], bc[3]});
        }

        // quads per texture page
        std::vector<std::vector<Vert>> verts(pages.size());
        for (int pass = shadow > 0 ? 0 : 1; pass < 2; pass++) {
            const float *c = pass == 0 ? shc : col;
            float dx = pass == 0 ? shadow : 0, dy = pass == 0 ? -shadow : 0;
            for (size_t li = 0; li < lines.size(); li++) {
                float lw = 0;
                for (size_t i = lines[li].first; i < lines[li].second; i++) lw += adv((unsigned char)text[i]);
                lw *= sx;
                float pen = ax + (ha == 1 ? 0 : ha == 2 ? -lw * 0.5f : -lw) + dx;
                float y_top = top - line_h * (float)li + dy;
                for (size_t i = lines[li].first; i < lines[li].second; i++) {
                    unsigned char ch = (unsigned char)text[i];
                    const FontData::Glyph &g = font->glyph(ch);
                    float gw = g.width * sx, gh = g.height * sy;
                    if (ch != ' ' && g.page >= 0 && (size_t)g.page < verts.size() && !(g.image && pass == 0)) {
                        auto &v = verts[(size_t)g.page];
                        float x0 = pen, x1 = pen + gw, y0 = y_top - gh, y1 = y_top;
                        Vert q[6] = {{x0, y1, g.left, g.top}, {x1, y1, g.right, g.top}, {x1, y0, g.right, g.bottom},
                                     {x0, y1, g.left, g.top}, {x1, y0, g.right, g.bottom}, {x0, y0, g.left, g.bottom}};
                        for (auto &qq : q) {
                            if (g.image) { qq.r = qq.g = qq.b = 1; qq.a = col[3] * g.alpha; }   // (a picture: its own colours)
                            else { qq.r = c[0]; qq.g = c[1]; qq.b = c[2]; qq.a = c[3]; }
                            v.push_back(qq);
                        }
                    }
                    pen += adv(ch) * sx;
                }
            }
        }

        // queued: drawn below with the scene's other texts, in the same order
        for (size_t pg = 0; pg < verts.size(); pg++) {
            if (verts[pg].empty()) continue;
            if (!runs.empty() && runs.back().tex == pages[pg] && runs.back().first + runs.back().count == all.size() &&
                runs.back().depth == tdepth && runs.back().z == tz)
                runs.back().count += verts[pg].size();
            else
                runs.push_back({pages[pg], all.size(), verts[pg].size(), tz, tdepth});
            // (each text has its own reference size W x H: to -1..1 here, one projection for all)
            for (Vert v : verts[pg]) { v.x = v.x * 2 / W - 1; v.y = v.y * 2 / H - 1; all.push_back(v); }
        }
        stats_.texts++;
    }
    if (runs.empty()) return;
    // draw: the queued vertices are already -1..1 over the viewport (set by draw_scene)
    const float mvp[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    glUseProgram(text_prog_);
    glUniformMatrix4fv(tu_mvp_, 1, GL_FALSE, mvp);
    glUniform1i(tu_tex_, 0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glActiveTexture(GL_TEXTURE0);
    glBindBuffer(GL_ARRAY_BUFFER, text_vbo_);
    for (int k = 0; k < 3; k++) glEnableVertexAttribArray((GLuint)k);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(all.size() * sizeof(Vert)), all.data(), GL_DYNAMIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vert), (const void *)0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vert), (const void *)(2 * sizeof(float)));
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vert), (const void *)(4 * sizeof(float)));
    bool depth_on = false;
    for (const Run &r : runs) {
        if (r.depth != depth_on || r.depth) {   // (a world-space-Z text: its depth as the matrix's z)
            float m[16];
            memcpy(m, mvp, sizeof m);
            m[14] = r.depth ? r.z : 0.0f;
            glUniformMatrix4fv(tu_mvp_, 1, GL_FALSE, m);
            if (r.depth) {
                glEnable(GL_DEPTH_TEST);
                glDepthFunc(GL_LEQUAL);
                glDepthMask(GL_FALSE);
            } else {
                glDisable(GL_DEPTH_TEST);
            }
            depth_on = r.depth;
        }
        glBindTexture(GL_TEXTURE_2D, r.tex);
        glDrawArrays(GL_TRIANGLES, (GLint)r.first, (GLsizei)r.count);
    }
    glDepthMask(GL_TRUE);
    for (int k = 0; k < 3; k++) glDisableVertexAttribArray((GLuint)k);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glUseProgram(0);
}

}  // namespace tt
