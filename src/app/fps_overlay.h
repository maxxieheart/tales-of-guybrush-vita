// A small on-screen frame-rate counter for the game program (src/app/game_main.cpp): frames per
// second, and the milliseconds a frame spends updating (scripts, animation, sound) and drawing
// (scenes + present), as three lines of digits in the top-left corner (green, yellow, cyan),
// averaged over the last second. Drawn with its own 3 x 5 pixel digits (gfx_gl 2D quads).
// The same numbers go to the log once a second.
#pragma once

#include <cstdint>

class FpsOverlay {
public:
    // one frame's timings in microseconds; returns true once a second (new averages)
    bool frame(uint64_t now_us, uint64_t update_us, uint64_t draw_us);
    void draw(int fb_w, int fb_h) const;
    int fps() const { return fps_; }
    float update_ms() const { return upd_ms_; }
    float draw_ms() const { return draw_ms_; }

private:
    uint64_t start_ = 0, upd_sum_ = 0, draw_sum_ = 0;
    int frames_ = 0, fps_ = 0;
    float upd_ms_ = 0, draw_ms_ = 0;
};
