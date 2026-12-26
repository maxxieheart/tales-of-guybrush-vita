// The scene renderer's direct sceGxm path, beside vitaGL (the Vita only; tools/vita/vitagl_tomi.patch
// gives vitaGL's side). vitaGL's own draw costs ~8.5 us of the main core a call, and the renderer's
// ~25 glUniform calls a draw add ~7 us more (the beach: ~5.5 of its ~21 ms drawing, 2026-12-21).
//
// Step 1 (this file so far): what vitaGL compiled for one of the renderer's programs - where each named
// value sits in the vertex and fragment programs' default uniform buffers, the vertex register of each
// attribute location, the texture unit of each sampler - read once, and logged to check the names and
// the hooks on the Vita. The draws come next.
#pragma once

#include <string>
#include <vector>

namespace tt {
namespace gxd {

struct ProgInfo {
    bool ok = false;
    const void *vgxp = nullptr, *fgxp = nullptr;   // SceGxmProgram
    void *vid = nullptr, *fid = nullptr;           // SceGxmShaderPatcherId
    unsigned vbuf_bytes = 0, fbuf_bytes = 0;       // the default uniform buffers' sizes
    struct Param {
        std::string name;
        const void *v = nullptr, *f = nullptr;     // SceGxmProgramParameter in each program (null: not used there)
        int v_index = -1, f_index = -1;            // their resource indices (32-bit words into the buffer)
        int components = 0, array = 0;
    };
    std::vector<Param> params;                     // in the order of the names given
    std::vector<int> attr_reg;                     // per attribute location: the vertex register (-1: unused)
    std::vector<std::pair<std::string, int>> samplers;   // fragment sampler name -> texture unit
};

// false on the PC, or when vitaGL is not our build with the hooks
bool available();
// the program's information (prog: a GL program of vitaGL)
bool read_program(unsigned prog, const std::vector<std::string> &uniforms, int attributes, ProgInfo &out);
// one line for the log
std::string describe(const ProgInfo &p);

// timers inside vitaGL's draws (our vitaGL), around one stretch of draws: their time per stage goes to
// the per-frame report ("vgl ..."), and every 300 stretches a line with draws and uniform bytes per stretch
void profile_begin();
void profile_end();

}  // namespace gxd
}  // namespace tt
