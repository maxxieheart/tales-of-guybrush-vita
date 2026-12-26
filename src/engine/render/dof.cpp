#include <cstdlib>
#include "render/dof.h"

#include <cmath>

extern "C" {
#include "gfx_gl.h"
#include "gl_api.h"
}
#include "platform.h"

#ifndef GL_DEPTH_ATTACHMENT
#define GL_DEPTH_ATTACHMENT 0x8D00
#endif
#ifndef GL_COLOR_ATTACHMENT0
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif
#ifndef GL_DEPTH_COMPONENT
#define GL_DEPTH_COMPONENT 0x1902
#endif

namespace tt {

namespace {

// a full-screen triangle pair: position = uv * 2 - 1
const char *kQuadVS =
    "attribute vec2 a_uv;\n"
    "varying vec2 v_uv;\n"
    "void main()\n"
    "{\n"
    "  v_uv = a_uv;\n"
    "  gl_Position = vec4(a_uv * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

// one direction of a 5-tap binomial blur (1 4 6 4 1) / 16 - the PC build's Gaussian pass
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

// As the PC composite (fx_depthoffield): the blur amount per pixel from its eye distance - a
// linear ramp to 1 over the fall-off before "near" / after "far" (scenedepthoffield) - taken as
// the largest of the pixel and four neighbours 1.25 % of the screen away (no sharp halos round
// blurred edges); the blurred colour is the twice-blurred picture softened by the same four taps
// (centre 1, taps 0.05 each, / 1.2); sharp and blurred mixed linearly.
// The PC composite (fx_depthoffield ps_3_0, 79 slots), on the port's depth texture:
// scenedepthoffield gives each pixel a = 0.5 in the sharp range, 0.5 + 0.5 x min((z - far) / far
// fall-off, 1) beyond "far", 0.5 - 0.5 x min((near - z) / near fall-off, 1) before "near" (z the
// eye distance along the view axis). The composite's amount is the pixel's own |2a - 1|; four
// taps 1.25 % away flag neighbours as far (a > 0.51) or near (a < 0.49): with near neighbours and
// no far one, the largest neighbour's |2a - 1| is used (near blur spreads over sharp edges; far
// blur does not), and with both kinds the pixel's own amount plus the largest neighbour's.
// Blurred colour: GaussX2 plus 0.05 x the four taps, / 1.2; linear mix. (The PC reads the
// neighbours' a from the blurred buffer's alpha; here from the depth: approximate.)
const char *kCompFS =
    "uniform sampler2D u_sharp;\n"
    "uniform sampler2D u_blur;\n"
    "uniform sampler2D u_depth;\n"
    "uniform vec4 u_dof;\n"      // near, far, near fall-off, far fall-off
    "uniform vec2 u_clip;\n"     // camera near / far clip
    "uniform float u_debug;\n"
    "varying vec2 v_uv;\n"
    "float amt(vec2 uv)\n"       // the blur amount the scene pass wrote as alpha (0.5 sharp)
    "{\n"
    "  return texture2D(u_sharp, uv).a;\n"
    "}\n"
    "float amt_blurred(vec2 uv)\n"  // the neighbours: from the blurred buffer's alpha, as the PC does
    "{\n"
    "  return texture2D(u_blur, uv).a;\n"
    "}\n"
    "void main()\n"
    "{\n"
    "  vec2 a = vec2(-0.0125, 0.0125), b = vec2(0.0125, 0.0125);\n"
    "  vec2 p0 = v_uv - b, p1 = v_uv + b, p2 = v_uv - a, p3 = v_uv + a;\n"
    "  float c = amt(v_uv), n0 = amt_blurred(p0), n1 = amt_blurred(p1), n2 = amt_blurred(p2), n3 = amt_blurred(p3);\n"
    "  float far_any = (n0 > 0.51 || n1 > 0.51 || n2 > 0.51 || n3 > 0.51) ? 1.0 : 0.0;\n"
    "  float near_any = (n0 < 0.49 || n1 < 0.49 || n2 < 0.49 || n3 < 0.49) ? 1.0 : 0.0;\n"
    "  float m = max(max(abs(2.0 * n0 - 1.0), abs(2.0 * n1 - 1.0)), max(abs(2.0 * n2 - 1.0), abs(2.0 * n3 - 1.0)));\n"
    "  float own = abs(2.0 * c - 1.0);\n"
    "  float k = own * (1.0 - near_any * (1.0 - far_any)) + (1.0 - far_any) * near_any * m + m * far_any * near_any;\n"
    "  k = min(k, 1.0);\n"
    "  vec3 bl = texture2D(u_blur, v_uv).rgb + 0.05 * (texture2D(u_blur, p0).rgb + texture2D(u_blur, p1).rgb\n"
    "          + texture2D(u_blur, p2).rgb + texture2D(u_blur, p3).rgb);\n"
    "  gl_FragColor = vec4(mix(texture2D(u_sharp, v_uv).rgb, bl * 0.8333333, k), 1.0);\n"
    "  if (u_debug > 0.5) {\n"   // TOMI_DOF_DEBUG=1: red = raw depth, green = distance / 20, blue = amount
    "    gl_FragColor = vec4(c, own, k, 1.0);\n"
    "  }\n"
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

DepthOfField::~DepthOfField() {
    free_targets();
    if (prog_blur_) glDeleteProgram(prog_blur_);
    if (prog_comp_) glDeleteProgram(prog_comp_);
    if (quad_) glDeleteBuffers(1, &quad_);
}

void DepthOfField::free_targets() {
    if (fbo_) glDeleteFramebuffers(1, &fbo_);
    if (half_fbo_[0]) glDeleteFramebuffers(2, half_fbo_);
    unsigned tex[4] = {color_, depth_, half_tex_[0], half_tex_[1]};
    for (unsigned t : tex) if (t) glDeleteTextures(1, &t);
    fbo_ = color_ = depth_ = 0;
    half_fbo_[0] = half_fbo_[1] = half_tex_[0] = half_tex_[1] = 0;
    w_ = h_ = 0;
}

bool DepthOfField::make_targets(int w, int h) {
    free_targets();
    color_ = color_texture(w, h);
    glGenTextures(1, &depth_);
    glBindTexture(GL_TEXTURE_2D, depth_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    // a sized 24-bit depth format: the unsized one read back as a dotted mix of 0 and the true
    // depth on this PC's driver (every pixel near some 0 = "nearer than near": all blurred)
    while (glGetError() != GL_NO_ERROR) {}
    glTexImage2D(GL_TEXTURE_2D, 0, 0x81A6 /* GL_DEPTH_COMPONENT24 */, w, h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    const GLenum sized_err = glGetError();
    if (sized_err != GL_NO_ERROR || getenv("TOMI_DOF_UNSIZED")) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, w, h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        // (an error left here was reported by the next texture upload as its own: the Vita's "DXT5
        // upload 512x1024 level 0: GL error 0x500" with depth of field on, r53d)
        const GLenum err = glGetError();
        plat_log(PLAT_LOG_INFO, "depth of field: depth target %dx%d unsized (sized: GL error 0x%x, unsized: 0x%x)",
                 w, h, sized_err, err);
        while (glGetError() != GL_NO_ERROR) {}
    }
    glGenFramebuffers(1, &fbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth_, 0);
    bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glGenFramebuffers(2, half_fbo_);
    // T3AfterEffectBufferManager::GetGaussBufferSize: square, a quarter of the long side rounded
    // up to 128 / 256 / 512
    int q = (w > h ? w : h) / 4;
    gauss_ = q <= 128 ? 128 : q <= 256 ? 256 : 512;
    for (int i = 0; i < 2 && ok; i++) {
        half_tex_[i] = color_texture(gauss_, gauss_);
        glBindFramebuffer(GL_FRAMEBUFFER, half_fbo_[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, half_tex_[i], 0);
        ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    if (!ok) { free_targets(); return false; }
    w_ = w;
    h_ = h;
    return true;
}

bool DepthOfField::begin(int w, int h) {
    if (state_ == 2 || w < 4 || h < 4) return false;
    if (!prog_blur_) {
        static const char *const attribs[] = {"a_uv", nullptr};
        prog_blur_ = gl_api_program(kQuadVS, kBlurFS, attribs, "depth of field blur");
        prog_comp_ = gl_api_program(kQuadVS, kCompFS, attribs, "depth of field composite");
        static const float q[12] = {0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1};
        glGenBuffers(1, &quad_);
        glBindBuffer(GL_ARRAY_BUFFER, quad_);
        glBufferData(GL_ARRAY_BUFFER, sizeof q, q, GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    if (!prog_blur_ || !prog_comp_ || ((w != w_ || h != h_) && !make_targets(w, h))) {
        if (state_ != 2) plat_log(PLAT_LOG_WARN, "depth of field not available (render targets / shaders): off");
        state_ = 2;
        return false;
    }
    state_ = 1;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glViewport(0, 0, w_, h_);
    return true;
}

void DepthOfField::end(int x, int y, int w, int h, const DofParams &p) {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glBindBuffer(GL_ARRAY_BUFFER, quad_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

    // blur (the PC's GaussX1 then GaussX2): into the square buffer horizontally, then vertically,
    // twice; one texel of the buffer per tap
    glUseProgram(prog_blur_);
    glUniform1i(glGetUniformLocation(prog_blur_, "u_src"), 0);
    GLint step = glGetUniformLocation(prog_blur_, "u_step");
    glActiveTexture(GL_TEXTURE0);
    glViewport(0, 0, gauss_, gauss_);
    float t = 1.0f / (float)gauss_;
    for (int pass = 0; pass < 2; pass++) {
        glBindFramebuffer(GL_FRAMEBUFFER, half_fbo_[0]);
        glBindTexture(GL_TEXTURE_2D, pass == 0 ? color_ : half_tex_[1]);
        glUniform2f(step, t, 0);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glBindFramebuffer(GL_FRAMEBUFFER, half_fbo_[1]);
        glBindTexture(GL_TEXTURE_2D, half_tex_[0]);
        glUniform2f(step, 0, t);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }

    // composite into the screen's viewport
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(x, y, w, h);
    glUseProgram(prog_comp_);
    glUniform1i(glGetUniformLocation(prog_comp_, "u_sharp"), 0);
    glUniform1i(glGetUniformLocation(prog_comp_, "u_blur"), 1);
    glUniform1i(glGetUniformLocation(prog_comp_, "u_depth"), 2);
    glUniform4f(glGetUniformLocation(prog_comp_, "u_dof"), p.near_dist, p.far_dist,
                p.near_falloff > 0.001f ? p.near_falloff : 0.001f, p.far_falloff > 0.001f ? p.far_falloff : 0.001f);
    glUniform2f(glGetUniformLocation(prog_comp_, "u_clip"), p.clip_near, p.clip_far);
    glUniform1f(glGetUniformLocation(prog_comp_, "u_debug"), getenv("TOMI_DOF_DEBUG") ? 1.0f : 0.0f);
    if (getenv("TOMI_DOF_DEBUG")) plat_log(PLAT_LOG_INFO, "dof: near %.2f far %.2f falloff %.2f / %.2f clip %.4f .. %.1f", p.near_dist, p.far_dist, p.near_falloff, p.far_falloff, p.clip_near, p.clip_far);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, depth_);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, half_tex_[1]);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, color_);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glDisableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    for (int i = 2; i >= 0; i--) { glActiveTexture(GL_TEXTURE0 + i); glBindTexture(GL_TEXTURE_2D, 0); }
    glUseProgram(0);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

}  // namespace tt
