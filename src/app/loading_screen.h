// The loading screen (the original's _system.lua: System_Loading cycles ui_loading_1..3 - a skull
// in a dashed ring, a little turned in each - through RenderFullscreenTexture, and
// ResourceSetLoadingCall has the engine run it while resources load).
// Drawn with the plain 2D path (gfx_gl), so it can show before the scene renderer's shaders exist:
// right after the window opens, between those shaders' compiles, and while the scripts load.
#ifndef TOMI_LOADING_SCREEN_H
#define TOMI_LOADING_SCREEN_H

#include <map>
#include <string>

namespace tt {

class ResourceSystem;

class LoadingScreen {
public:
    explicit LoadingScreen(ResourceSystem &res) : res_(res) {}
    // RenderFullscreenTexture: the picture over the whole screen, shown at once
    void show(const std::string &texture);
    // the ring a step on (ui_loading_1..3), at most every 0.1 s
    void spin();
    // the ring as it was, once more
    void again();
    // the pictures' GPU memory back (once the game draws its own frames) - but for the ring's when they are small
    // (compressed, on the Vita): they come with every change of place
    void release();
    // a first start's work before the game (plat_first_start_step, the shaders' compiles): a bar
    // on black, `done` of it filled (0..1) - so it does not look frozen (2026-12-18)
    void show_progress(float done);

private:
    ResourceSystem &res_;
    struct Picture { unsigned id = 0; bool small = false; };   // id: GL texture (0: could not load)
    std::map<std::string, Picture> tex_;
    int next_ = 0;
    unsigned long long last_us_ = 0;
    unsigned white_ = 0;   // (show_progress's bar)
};

}  // namespace tt

#endif
