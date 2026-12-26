// The smaller levels of a DXT picture (render/texture.cpp build_dxt_mips), made fast.
//
// The PC's pictures come with their top level only; the port makes the rest when it loads one. That
// was: decode the whole picture, average, compress each level again - ~90 instructions a pixel, 60 -
// 80 ms a picture on the Vita, 16 s in one frame for the dock's 252 pictures (play5 log), with a
// 1 - 4 MB buffer for each (where the Vita ran out of memory). Here the first average comes
// straight from the compressed blocks' own four colours, only that quarter-size level is ever held
// unpacked. With NEON eight blocks are averaged at once and a block is compressed as a whole. The levels
// are the same, byte for byte (tests/dxt_mips_check.cpp; TOMI_SLOW_MIPS=1: the old way).
#pragma once

#include <cstdint>
#include <vector>

namespace tt {

// `top`: level 0 (w x h, fourcc 1, 3 or 5 for DXT1 / DXT3 / DXT5); appends levels 1 .. want - 1 to
// `levels` (which holds level 0 already), down to 1 x 1 at most.
void dxt_mips_fast(int w, int h, int fourcc, int want, std::vector<std::vector<uint8_t>> &levels);

}  // namespace tt
