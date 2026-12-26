#include "render/half_layer.h"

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

const char *kClearFS =
    "void main()\n"
    "{\n"
    "  gl_FragColor = vec4(0.0);\n"
    "}\n";

const char *kAddFS =
    "uniform sampler2D u_src;\n"
    "varying vec2 v_uv;\n"
    "void main()\n"
    "{\n"
    "  gl_FragColor = vec4(texture2D(u_src, v_uv).rgb, 0.0);\n"
    "}\n";

}  // namespace

HalfLayer::~HalfLayer() {
    free_target();
    if (prog_) glDeleteProgram(prog_);
    if (clear_prog_) glDeleteProgram(clear_prog_);
    if (quad_) glDeleteBuffers(1, &quad_);
}

void HalfLayer::free_target() {
    if (fbo_) glDeleteFramebuffers(1, &fbo_);
    if (tex_) glDeleteTextures(1, &tex_);
    fbo_ = tex_ = 0;
    w_ = h_ = 0;
}

bool HalfLayer::make_target(int w, int h) {
    free_target();
    glGenTextures(1, &tex_);
    glBindTexture(GL_TEXTURE_2D, tex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex_, 0);
    const bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, (unsigned)fb_);
    glBindTexture(GL_TEXTURE_2D, 0);
    if (!ok) { free_target(); return false; }
    w_ = w;
    h_ = h;
    return true;
}

bool HalfLayer::begin() {
    if (state_ == 2) return false;
    glGetIntegerv(GL_VIEWPORT, vp_);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fb_);
    const int w = vp_[2] / 2, h = vp_[3] / 2;
    if (w < 4 || h < 4) return false;
    if (!prog_) {
        static const char *const attribs[] = {"a_uv", nullptr};
        prog_ = gl_api_program(kQuadVS, kAddFS, attribs, "half layer add");
        clear_prog_ = gl_api_program(kQuadVS, kClearFS, attribs, "half layer clear");
        static const float q[12] = {0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1};
        glGenBuffers(1, &quad_);
        glBindBuffer(GL_ARRAY_BUFFER, quad_);
        glBufferData(GL_ARRAY_BUFFER, sizeof q, q, GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    if (!prog_ || !clear_prog_ || ((w != w_ || h != h_) && !make_target(w, h))) {
        plat_log(PLAT_LOG_WARN, "half-size layer not available (render target / shader): drawn as usual");
        state_ = 2;
        return false;
    }
    state_ = 1;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glViewport(0, 0, w_, h_);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    // cleared by a quad of black (not glClear: kept to plain draws on the Vita)
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glUseProgram(clear_prog_);
    glBindBuffer(GL_ARRAY_BUFFER, quad_);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    return true;
}

void HalfLayer::finish() {
    glBindFramebuffer(GL_FRAMEBUFFER, (unsigned)fb_);
    glViewport(vp_[0], vp_[1], vp_[2], vp_[3]);
}

void HalfLayer::add() {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    glUseProgram(prog_);
    glUniform1i(glGetUniformLocation(prog_, "u_src"), 0);
    glBindBuffer(GL_ARRAY_BUFFER, quad_);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindTexture(GL_TEXTURE_2D, 0);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

}  // namespace tt
