// HalfLayer - additive draws (the rain) made at half the viewport's size and added back.
//
// The Vita's graphics chip spent ~4 ms a frame of the deck on the six rain spheres, each covering
// the whole view (r64 GPU test, RECON.md). Drawn into a target of half the width and height they
// cost a quarter of the pixels; the result is added to the picture (it was additive anyway). The
// half-size target has no depth: what stands in front of the rain does not hide it there.
// The rain is drawn there before the scene's other draws and added at its place among them: on the
// Vita a switch of the drawing target in the middle of the scene lost the scene's depth (r65: the
// mist and cloud layers then covered everything).
// On by default on the Vita (rain-full.txt / TOMI_RAIN_FULL: off); elsewhere with rain-half.txt /
// TOMI_RAIN_HALF (renderer.cpp).
#pragma once

namespace tt {

class HalfLayer {
public:
    ~HalfLayer();
    // Binds the half-size target (cleared to black) with its viewport; the caller's framebuffer and
    // viewport are kept. False: not available - draw as usual. Changes the program, blending,
    // depth test and the vertex attribute 0 pointer.
    bool begin();
    // Binds the kept framebuffer and viewport again.
    void finish();
    // Adds the target to the bound framebuffer's viewport (colour only). Changes what begin does.
    void add();

private:
    bool make_target(int w, int h);
    void free_target();
    int state_ = 0;            // 0 untested, 1 works, 2 not available
    int w_ = 0, h_ = 0;        // the target's size
    int vp_[4] = {0, 0, 0, 0};
    int fb_ = 0;               // the framebuffer drawn into before begin()
    unsigned fbo_ = 0, tex_ = 0, prog_ = 0, clear_prog_ = 0, quad_ = 0;
};

}  // namespace tt
