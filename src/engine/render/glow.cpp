#include "render/glow.h"

#include <cstdlib>

extern "C" {
#include "gfx_gl.h"
#include "gl_api.h"
}
#include "platform.h"

#ifndef GL_COLOR_ATTACHMENT0
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif
#ifndef GL_FRAMEBUFFER_BINDING
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#endif

namespace tt {

namespace {

const char *kQuadVS =
    "attribute vec2 a_uv;\n"
    "varying vec2 v_uv;\n"
    "void main()\n"
    "{\n"
    "  v_uv = a_uv;\n"
    "  gl_Position = vec4(a_uv * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

// one direction of the PC's 5-tap blur (fx_gaussianblur passes: 1/16, 1/4, 3/8, 1/4, 1/16; taps
// one texel of the target apart)
const char *kBlurFS =
    "uniform sampler2D u_src;\n"
    "uniform vec2 u_step;\n"
    "varying vec2 v_uv;\n"
    "void main()\n"
    "{\n"
    "  vec4 c = texture2D(u_src, v_uv) * 0.375;\n"
    "  c += (texture2D(u_src, v_uv + u_step) + texture2D(u_src, v_uv - u_step)) * 0.25;\n"
    "  c += (texture2D(u_src, v_uv + u_step * 2.0) + texture2D(u_src, v_uv - u_step * 2.0)) * 0.0625;\n"
    "  gl_FragColor = c;\n"
    "}\n";

// the PC's glow composite (ps 3bccb470): the picture + 5 x glow.rgb x glow.a, the picture's alpha
const char *kCompFS =
    "uniform sampler2D u_scene;\n"
    "uniform sampler2D u_glow;\n"
    "uniform float u_scale;\n"
    "uniform float u_dim;\n"
    "varying vec2 v_uv;\n"
    "void main()\n"
    "{\n"
    "  vec4 g = texture2D(u_glow, v_uv);\n"
    "  vec4 s = texture2D(u_scene, v_uv);\n"
    // fx_dimselection (ps at 0x204 of its .t3fxb; RenderSetSelectDimAmountAE > 0, in place of the
    // glow's): the picture at 0.2 but where the glow picture's alpha is, mixed in by the amount
    "  if (u_dim > 0.0) gl_FragColor = mix(s, mix(s * 0.2, s, g.a), u_dim);\n"
    "  else gl_FragColor = vec4(s.rgb + g.rgb * g.a * u_scale, s.a);\n"
    "}\n";

// lite: the blurred glow, added onto the picture (blending ONE, ONE; RGB only)
const char *kAddFS =
    "uniform sampler2D u_glow;\n"
    "uniform float u_scale;\n"
    "varying vec2 v_uv;\n"
    "void main()\n"
    "{\n"
    "  vec4 g = texture2D(u_glow, v_uv);\n"
    "  gl_FragColor = vec4(g.rgb * g.a * u_scale, 0.0);\n"
    "}\n";

unsigned color_texture(int w, int h) {
    unsigned t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    return t;
}

}  // namespace

Glow::~Glow() {
    free_targets();
    if (prog_blur_) glDeleteProgram(prog_blur_);
    if (prog_comp_) glDeleteProgram(prog_comp_);
    if (prog_add_) glDeleteProgram(prog_add_);
    if (quad_) glDeleteBuffers(1, &quad_);
}

void Glow::free_targets() {
    for (int l = 0; l < 4; l++)
        for (int k = 0; k < 2; k++) {
            if (fbo_[l][k]) glDeleteFramebuffers(1, &fbo_[l][k]);
            if (tex_[l][k]) glDeleteTextures(1, &tex_[l][k]);
            fbo_[l][k] = tex_[l][k] = 0;
        }
    if (scene_) glDeleteTextures(1, &scene_);
    if (glow_) glDeleteTextures(1, &glow_);
    if (lite_fbo_) glDeleteFramebuffers(1, &lite_fbo_);
    if (lite_tex_) glDeleteTextures(1, &lite_tex_);
    scene_ = glow_ = lite_fbo_ = lite_tex_ = 0;
    w_ = h_ = 0;
}

bool Glow::make_targets(int w, int h) {
    free_targets();
    (void)w; (void)h;   // (the full glow's two viewport-size pictures: made at its first use, begin)
    // the first level: T3AfterEffectBufferManager's square Gauss buffer, a quarter of the long side
    // rounded up to 128 / 256 / 512 (256 at 1024 x 768, as traced); then halved three times
    int q = (w > h ? w : h) / 4;
    size_[0] = q <= 128 ? 128 : q <= 256 ? 256 : 512;
    for (int l = 1; l < 4; l++) size_[l] = size_[l - 1] / 2;
    bool ok = true;
    for (int l = 0; l < 4 && ok; l++)
        for (int k = 0; k < 2 && ok; k++) {
            tex_[l][k] = color_texture(size_[l], size_[l]);
            glGenFramebuffers(1, &fbo_[l][k]);
            glBindFramebuffer(GL_FRAMEBUFFER, fbo_[l][k]);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex_[l][k], 0);
            ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        }
    if (ok) {   // lite's target
        lite_tex_ = color_texture(size_[0], size_[0]);
        glGenFramebuffers(1, &lite_fbo_);
        glBindFramebuffer(GL_FRAMEBUFFER, lite_fbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, lite_tex_, 0);
        ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, (unsigned)fb_);
    glBindTexture(GL_TEXTURE_2D, 0);
    if (!ok) { free_targets(); return false; }
    w_ = w;
    h_ = h;
    return true;
}

bool Glow::begin(bool lite) {
    if (state_ == 2) return false;
    glGetIntegerv(GL_VIEWPORT, vp_);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fb_);
    if (vp_[2] < 8 || vp_[3] < 8) return false;
    if (!prog_blur_) {
        static const char *const attribs[] = {"a_uv", nullptr};
        prog_blur_ = gl_api_program(kQuadVS, kBlurFS, attribs, "glow blur");
        prog_comp_ = gl_api_program(kQuadVS, kCompFS, attribs, "glow composite");
        prog_add_ = gl_api_program(kQuadVS, kAddFS, attribs, "glow add");
        static const float q[12] = {0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1};
        glGenBuffers(1, &quad_);
        glBindBuffer(GL_ARRAY_BUFFER, quad_);
        glBufferData(GL_ARRAY_BUFFER, sizeof q, q, GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    if (!prog_blur_ || !prog_comp_ || ((vp_[2] != w_ || vp_[3] != h_) && !make_targets(vp_[2], vp_[3]))) {
        plat_log(PLAT_LOG_WARN, "glow not available (render targets / shaders): off");
        state_ = 2;
        return false;
    }
    state_ = 1;
    lite_ = lite && prog_add_;
    if (lite_) {   // the glowing parts into the small square target, cleared
        glBindFramebuffer(GL_FRAMEBUFFER, lite_fbo_);
        glViewport(0, 0, size_[0], size_[0]);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        return true;
    }
    if (!scene_) {
        scene_ = color_texture(w_, h_);
        glow_ = color_texture(w_, h_);
    }
    // keep the picture, then clear the colour (and alpha) for the glow, the depth kept
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, scene_);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, vp_[0], vp_[1], vp_[2], vp_[3]);
    glBindTexture(GL_TEXTURE_2D, 0);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_SCISSOR_TEST);
    glScissor(vp_[0], vp_[1], vp_[2], vp_[3]);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    return true;
}

void Glow::end(float dim) {
    // the glow picture (lite: drawn into lite_tex_ already)
    glActiveTexture(GL_TEXTURE0);
    if (!lite_) {
        glBindTexture(GL_TEXTURE_2D, glow_);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, vp_[0], vp_[1], vp_[2], vp_[3]);
    }

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindBuffer(GL_ARRAY_BUFFER, quad_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

    // blur: per level across (from the level before, or the glow picture), then down
    glUseProgram(prog_blur_);
    glUniform1i(glGetUniformLocation(prog_blur_, "u_src"), 0);
    const int step = glGetUniformLocation(prog_blur_, "u_step");
    for (int l = 0; l < 4; l++) {
        const float t = 1.0f / (float)size_[l];
        glViewport(0, 0, size_[l], size_[l]);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo_[l][0]);
        glBindTexture(GL_TEXTURE_2D, l == 0 ? (lite_ ? lite_tex_ : glow_) : tex_[l - 1][1]);
        glUniform2f(step, t, 0);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo_[l][1]);
        glBindTexture(GL_TEXTURE_2D, tex_[l][0]);
        glUniform2f(step, 0, t);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }

    // the picture plus the glow, back into the viewport drawn into
    glBindFramebuffer(GL_FRAMEBUFFER, (unsigned)fb_);
    glViewport(vp_[0], vp_[1], vp_[2], vp_[3]);
    static const float scale = getenv("TOMI_GLOW_SCALE") ? (float)atof(getenv("TOMI_GLOW_SCALE")) : 5.0f;
    if (lite_) {   // added onto the picture: RGB + 5 x blur.rgb x blur.a, its alpha kept
        glUseProgram(prog_add_);
        glUniform1i(glGetUniformLocation(prog_add_, "u_glow"), 0);
        glUniform1f(glGetUniformLocation(prog_add_, "u_scale"), scale);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
        glBindTexture(GL_TEXTURE_2D, tex_[3][1]);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDisable(GL_BLEND);
        glDisableVertexAttribArray(0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
        glUseProgram(0);
        glDepthMask(GL_TRUE);
        glEnable(GL_DEPTH_TEST);
        return;
    }
    glUseProgram(prog_comp_);
    glUniform1i(glGetUniformLocation(prog_comp_, "u_scene"), 0);
    glUniform1i(glGetUniformLocation(prog_comp_, "u_glow"), 1);
    glUniform1f(glGetUniformLocation(prog_comp_, "u_scale"), scale);
    glUniform1f(glGetUniformLocation(prog_comp_, "u_dim"), dim);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, tex_[3][1]);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, scene_);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glDisableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

}  // namespace tt
