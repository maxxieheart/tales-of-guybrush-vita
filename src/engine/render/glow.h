// Glow - the PC release's after-effect for mesh parts with a glow intensity (D3DMesh::TriangleSet
// mGlowIntensity: the voodoo swirl in the sky, LeChuck's beard swirls, the title-card logos).
//
// As the real game draws it (oracle glowpost.txt, hazesnap.txt; RECON.md), after the scene:
//   1. the finished picture is kept aside;
//   2. the colour target is cleared to (0, 0, 0, 0), the depth kept; the glowing parts are drawn
//      again with their own shaders and blending (colour only), then once more writing only alpha
//      = their glow intensity (no blending, no texture);
//   3. that glow picture is blurred: a 5-tap (1 4 6 4 1) / 16 pass across then down at 256 x 256,
//      again at 128, 64 and 32 (each level read from the one before);
//   4. the result = the kept picture + 5 x blur.rgb x blur.a (alpha: the kept picture's).
// The renderer does step 2 (its draw loop, twice more over the glowing parts); this does the rest.
//
// Lite (the Vita's default): no screen copies - on vitaGL each copy of the picture stops the GPU
// until the frame so far is drawn (the full glow took the title card to 6 fps). The glowing parts
// are drawn straight into the first blur level's square target (no depth there: a glowing part
// behind something still glows a little - the blur spreads it over its surroundings anyway), that
// is blurred as above, and the glow is added onto the picture with additive blending: the same
// picture + 5 x blur.rgb x blur.a, the picture's alpha untouched.
#pragma once

namespace tt {

class Glow {
public:
    ~Glow();
    // Keeps the bound framebuffer's viewport picture and clears its colour to (0, 0, 0, 0), the
    // depth kept. False: not available (render targets / shaders) - draw no glow.
    bool begin(bool lite = false);
    // Blurs what was drawn since begin() and draws the kept picture plus the glow back - or, with
    // dim > 0 (the selection dim), the picture darkened but where the glow picture's alpha is.
    void end(float dim = 0);

private:
    bool make_targets(int w, int h);
    void free_targets();
    int state_ = 0;            // 0 untested, 1 works, 2 not available
    int w_ = 0, h_ = 0;        // the viewport
    int vp_[4] = {0, 0, 0, 0};
    int fb_ = 0;               // the framebuffer drawn into
    unsigned scene_ = 0, glow_ = 0;            // the kept picture, the glow picture (viewport size)
    int size_[4] = {0, 0, 0, 0};               // the blur levels' sizes (256, 128, 64, 32 at 1024)
    unsigned fbo_[4][2] = {}, tex_[4][2] = {}; // per level: across, down
    unsigned prog_blur_ = 0, prog_comp_ = 0, quad_ = 0;
    bool lite_ = false;                        // this frame's glow: lite (begin)
    unsigned lite_fbo_ = 0, lite_tex_ = 0;     // lite: the glowing parts drawn here (size_[0] square)
    unsigned prog_add_ = 0;                    // lite: the glow added onto the picture
};

}  // namespace tt
