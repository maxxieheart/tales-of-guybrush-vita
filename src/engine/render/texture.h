// Textures (.d3dtx = T3Texture, docs/formats.md 2.3): the picture inside, as the GPU takes it.
//
// The iPad stores a PVR v2 file in each texture (PVRTC 2 / 4 bits a pixel, a few RGBA4444).
// T3Texture::MetaOperation_Serialize (0xe8108) uploads PVRTC as it is (glCompressedTexImage2D) and
// the others as 16-bit RGBA; the Vita's GPU reads PVRTC too, the PC's does not, so there the
// levels are decoded to RGBA8 (decode_pvrtc: PVRTC 1, written from the format's description).
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tt {

class ResourceSystem;

struct TextureImage {
    enum Format { RGBA8, PVRTC2, PVRTC4, DXT1, DXT3, DXT5 };   // DXT: the PC build's DDS pictures
    Format format = RGBA8;
    int width = 0, height = 0;
    std::vector<std::vector<uint8_t>> levels;   // level m: max(w >> m, 1) x max(h >> m, 1)
    int exact_alpha_mode = 0;                   // T3Texture mExactAlphaMode (0: no alpha)
    int alpha_mode = 0;                         // mAlphaMode
    // mSamplerState (T3SamplerStateBlock): bits 0-3 the U wrap, 4-7 the V wrap - 1 repeat, 0 clamp
    // (the PC files: 0x11 for 955 pictures, 0x00 for the title cards' "Tales of" banner and its
    // title, the chapter screen's background; 0x01 / 0x10 one each); -1: not given (repeat)
    int sampler_state = -1;
};

// The PC build stores a DDS file instead (DXT1 / 3 / 5, or plain pixels by masks): DXT stays
// compressed with keep_pvrtc (the Vita's GPU reads it), else it is decoded to RGBA8 too.
//
// Reads `name` (a .d3dtx); keep_pvrtc: PVRTC levels stay compressed, else everything is RGBA8.
bool load_texture(ResourceSystem &res, const std::string &name, TextureImage &out, bool keep_pvrtc);
// The same from the file's bytes, already read (render/load_many.h; any thread) - let go of as soon as
// they are parsed. false when they are no picture, or without memory for it (then with nothing logged:
// the caller loads it the plain way later).
bool texture_from_bytes(std::unique_ptr<uint8_t[]> &bytes, size_t size, const std::string &name, TextureImage &out, bool keep_pvrtc);

// A level of a loaded picture as RGBA8 (RGBA8 copied, DXT decoded; PVRTC not): false if not possible.
bool texture_level_rgba(const TextureImage &img, size_t level, std::vector<uint8_t> &rgba);

// The same for a T3Texture already read (a font's texture pages); `name` is for messages.
struct MetaValue;
bool decode_texture(const MetaValue &v, const std::string &name, TextureImage &out, bool keep_pvrtc);

// One PVRTC 1 level (w x h, 2 or 4 bits a pixel) to RGBA8 (w * h * 4 bytes, rows top to bottom).
// The data covers at least 2 x 2 blocks (8 x 4 or 4 x 4 pixels a block), as the iPad's loader
// expects.
void decode_pvrtc(const uint8_t *data, size_t size, int w, int h, int bpp, uint8_t *rgba);

}  // namespace tt
