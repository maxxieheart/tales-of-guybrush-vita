// Meshes (.d3dmesh = D3DMesh, docs/formats.md 2.3) unpacked into flat vertex arrays for drawing.
//
// The iPad's vertex buffers are interleaved, with components described by mComponents (slot =
// T3VertexStream: 0 position, 1 UV, 2 normal, 3 weights, 5 colour, 9 lightmap UV; type 1 float,
// 2 byte, 4 short ...). UVs stored as shorts are fractions of mDiffuseScale (lightmap UVs of
// mLightMapScale); normals are bytes / 127; the colour is one float, the vertex alpha.
// Skinned meshes (mSkin buffer): positions, normals and two weights in the second buffer, the
// bones by runs of vertices (mSkinningData: mNumVerts, mBoneCount, up to 3 mBoneIndex into
// mBoneData, whose mBoneName is the skeleton joint's name Symbol); the third weight = 1 - both.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "math/vec.h"

namespace tt {

class ResourceSystem;

struct MeshData {
    std::string name;
    int nverts = 0;
    std::vector<float> pos, normal, uv, uv2, alpha;   // 3, 3, 2, 2, 1 floats a vertex (uv2 / alpha may be empty)
    std::vector<float> tangent;        // 3 a vertex (PC meshes with mTangents; else empty)
    std::vector<uint32_t> indices;                    // triangles
    struct Set {
        int start = 0, count = 0;      // into indices (count = 3 x mNumPrimitives)
        int min_vert = 0, max_vert = 0;
        int alike = 0;                 // the first of the model's parts that only its triangles tell from this one (renderer.cpp, group_parts)
        std::string diffuse, lightmap; // texture names ("" = none)
        std::string diffuse_lower;     // (the texture-transform table's key, made once)
        std::string bump;              // mhBumpMap (PC: the lightmap shader then has a bump variant)
        std::string env;               // mhEnvMap: a reflection picture (PC normalmap3lights_env), "" none
        float reflectivity = 0;        // mfReflectivity: how much of it is added
        // specular (PC normalmap3lights_spc / _scm_spc): mSpecularColor, mfEccentricity (exponent
        // 1 / ecc^2), mhSpecularColorMap (the colour per texel instead), mSpecularOnAlpha
        float spec_color[4] = {0, 0, 0, 0};
        float eccentricity = 0;
        std::string spec_map;
        float spec_on_alpha = 0;
        float spec_strength = 1;       // mfReflectivity again: sMaterialSpecularParams0.z (traced)
        float bump_height = 0;         // mfBumpHeight
        float glow = 0;                // mGlowIntensity (render/glow.h)
        int alpha_mode = 0;            // mAlphaMode (T3RenderStateBlock::SetBlendMode)
        bool double_sided = false, vertex_alpha = false, self_lit = false;
    float screen_uv = 0;           // mUVGenMode 1: the picture lies on the screen, not on the model (Stan's coat) - its scaling; 0: not so
    bool screen_zoom = false;      // ... and grows with the distance
        // mAmbientColor: the ambient light of a part whose light group has no ambient light (renderer.cpp
        // set_lights_pc); own_ambient_key: a number for it (0: black, most parts)
        Vec3 own_ambient{0, 0, 0};
        uint64_t own_ambient_key = 0;
        Vec3 ball_c{0, 0, 0};          // mBoundingSphere: what its lights are picked for (renderer.cpp, light_rank)
        float ball_r = 0;
        uint64_t lighting_group = 0;
        uint64_t diffuse_crc = 0;      // CRC64 of the diffuse texture's name (Render Lighting Groups' keys)   // mLightingGroup (Symbol): picks its lights via "Render Lighting Groups"
        Transform local;               // mLocalTransform
        // a part that follows one bone whole, without per-vertex weights (mBonePalettes entry
        // mBoneMatrixIndex of palette mBonePaletteIndex; the monkey's clouded eyes: one set per
        // eye): that bone's name, 0 for none (only for meshes without vertex skinning)
        uint64_t rigid_bone = 0;
    };
    std::vector<Set> sets;
    Vec3 box_min, box_max;
    // skinning
    bool skinned = false;
    std::vector<uint64_t> bones;       // mBoneData names
    std::vector<int16_t> vbones;       // 3 a vertex: index into bones, -1 = none
    std::vector<float> vweights;       // 3 a vertex
};

// Reads `name` (a .d3dmesh). false (with a log line) if missing or not readable.
bool load_mesh(ResourceSystem &res, const std::string &name, MeshData &out);
// The same from the file's bytes, already read (render/load_many.h; any thread).
bool mesh_from_bytes(const uint8_t *bytes, size_t size, const std::string &name, MeshData &out);

}  // namespace tt
