// Depth of field - the port's own (the iPad build has the code path, T3AfterEffectManager effect 0x1e,
// but ships no blur / depth-of-field shaders, so the iPad never draws it; the PC release did).
//
// The cut-scene cameras key "Depth Of Field Enabled", "Depth Of Field - Near" / "- Far" (eye
// distances: sharp between them) and "Depth Of Field Fall Off - Near" / "- Far" (the distance
// over which it goes fully blurred). With it on, the 3D scene is drawn into an off-screen colour +
// depth target; a square copy is blurred (two separable 5-tap stages); the composite mixes sharp
// and blurred per pixel by its eye distance. The math follows the PC release's shaders
// (scenedepthoffield, fx_gaussianblurx1/x2, fx_depthoffield; RECON.md). Without depth-texture support (checked once)
// the effect is skipped.
#pragma once

namespace tt {

struct DofParams {
    float near_dist = 0, far_dist = 0, near_falloff = 1, far_falloff = 1;
    float clip_near = 0.01f, clip_far = 1000;   // the camera's, to linearise depth
};

class DepthOfField {
public:
    ~DepthOfField();
    // Redirects drawing into the off-screen target (w x h). False: not available (draw normally).
    bool begin(int w, int h);
    // Draws the result into the viewport (x, y, w, h) of the default framebuffer.
    void end(int x, int y, int w, int h, const DofParams &p);
    bool available() const { return state_ != 2; }

private:
    bool make_targets(int w, int h);
    void free_targets();
    int state_ = 0;            // 0 untested, 1 works, 2 not available
    int w_ = 0, h_ = 0;
    unsigned fbo_ = 0, color_ = 0, depth_ = 0;
    unsigned half_fbo_[2] = {0, 0}, half_tex_[2] = {0, 0};   // the square blur buffers
    int gauss_ = 256;
    unsigned prog_blur_ = 0, prog_comp_ = 0, quad_ = 0;
};

}  // namespace tt
