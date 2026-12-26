#include "render/renderer.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <cctype>
#include <cstring>
// fine-timers.txt: how the texture picks went (logged every 60 drawn scenes): picks, slow ones (an
// override or swap: names compared, textures looked up by name), texture-table lookups, agent-key
// rebuilds
static unsigned g_pick_n, g_pick_slow, g_pick_xf, g_akey_rebuild;
#include <cstdlib>
#include <set>
#include <unordered_map>

extern "C" {
#include "gfx_gl.h"
#include "gl_api.h"
}
#include "anim/lookat.h"
#include "anim/mixer.h"
#include "anim/pose.h"
#include "anim/read_ahead.h"
#include "dialog/lipsync.h"
#include "render/dof.h"
#include "render/glow.h"
#include "render/half_layer.h"
#include "render/gxm_direct.h"
#include "render/later_loads.h"
#include "render/load_many.h"
extern "C" {
#include "jobs.h"
}
#include "profile.h"
#include "meta/meta.h"
#include "platform.h"
#include "props/property_set.h"
#include "render/mesh.h"
#include "render/texture.h"
#include "resource.h"
#include "scene/chore_ready.h"
#include "scene/draw_keys.h"
#include "scene/world.h"

// GPU skinning: up to this many mesh bones per draw (two vec4 uniforms each); meshes with more
// are skinned on the CPU
// (the opening's skinned meshes have up to 108 bones - LeChuck; 160 before: the whole palette goes
// to the GPU with each skinned draw on the Vita. A mesh with more is skinned on the processor.)
#define TT_SKIN_BONES 112
#define TT_SKIN_BONES_STR "112"

namespace tt {

namespace {

const char *kVS =
    "attribute vec3 a_pos;\n"
    "attribute vec3 a_nrm;\n"
    "attribute vec2 a_uv;\n"
    "attribute vec2 a_uv2;\n"
    "attribute float a_alpha;\n"
    "attribute vec3 a_bi;\n"      // skinned: up to three mesh bone indices
    "attribute vec3 a_bw;\n"      // and their weights
    "attribute vec3 a_tan;\n"     // the tangent (PC meshes; else (1, 0, 0))
    "uniform mat4 u_mvp;\n"
    "uniform mat4 u_model;\n"
    "uniform vec3 u_light;\n"
    "uniform float u_ambient;\n"
    "uniform float u_lit;\n"       // 1: the scene's lights (per pixel, fragment shader); 0: the fixed light
    "uniform vec3 u_cam_pos;\n"   // depth of field: the camera and its view axis
    "uniform vec3 u_cam_fwd;\n"
    "uniform vec4 u_lpos[4];\n"    // world position (w 1) or direction to the light (w 0); w -1 off
    "uniform vec4 u_latt[4];\n"    // min distance, 1 / (max - min) (0: none), wrap scale, wrap bias
    "#ifdef TT_LITE\n"            // (the Vita: the lights per vertex - see kFS)
    "uniform vec3 u_lamb;\n"
    "uniform vec3 u_shx;\n"
    "uniform vec3 u_shy;\n"
    "uniform vec3 u_shz;\n"
    "uniform vec3 u_lcol[4];\n"
    "uniform float u_light_clamp;\n"
    "#endif\n"
    "uniform float u_flip_u;\n"   // 1: the texture's u mirrored (alpha mode 9, see draw)
    "uniform vec4 u_tex_m;\n"     // the texture's transform (TexXform): 2 x 2, column major
    "uniform vec2 u_tex_o;\n"
    "uniform vec4 u_scr;\n"       // x != 0: the texture lies on the screen (scale, then the place of the model's centre)
    "#ifndef TT_NO_SKIN\n"        // (draws not skinned: no palette - its 2 x TT_BONES vectors
    "uniform float u_skin;\n"     // went to the GPU with every draw's values on the Vita)
    "uniform vec4 u_bq[TT_BONES];\n"   // per mesh bone: rotation (rest -> now); TT_BONES: skin_bones_
    "uniform vec4 u_bt[TT_BONES];\n"   // translation; w 1 = the skeleton has the bone
    "#endif\n"
    "varying vec4 v_uv;\n"        // diffuse uv, lightmap uv
    "varying vec4 v_nrm;\n"       // world normal, vertex alpha
    "varying vec4 v_tan;\n"       // world tangent, distance along the view axis (depth of field)
    "uniform float u_refl;\n"     // > 0: a reflection map (mhEnvMap) at this strength - v_env its place
    "varying vec2 v_env;\n"
    "uniform vec4 u_spec;\n"      // specular: x a, y 1 - a ((a x + 1 - a)^2 ~ x^n), z strength, w > 0 on
    "uniform float u_vnd;\n"      // 1: the lights only for the specular (a lightmapped part, ..._lgt_*_vnd)
    "varying vec3 v_view;\n"      // the vector to the camera (world)
    "#ifdef TT_LITE\n"
    "varying vec3 v_spec;\n"      // (the Vita: the specular light summed per vertex)
    "#endif\n"
    "varying vec4 v_l0;\n"        // per light: the vector to it (point) or its direction, w its fade;
    "#ifndef TT_LITE\n"           // unlit (and TT_LITE): v_l0.xyz the light's result
    "varying vec4 v_l1;\n"
    "varying vec4 v_l2;\n"
    "varying vec4 v_l3;\n"
    "#endif\n"
    "vec3 qrot(vec4 q, vec3 v)\n"
    "{\n"
    "  return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v);\n"
    "}\n"
    "vec4 light_vec(int i, vec3 wp)\n"   // the PC vertex program: the fade (1 - max(d - min, 0) x inv)^2
    "{\n"
    "  vec4 lp = u_lpos[i];\n"
    "  if (lp.w < 0.5) return vec4(lp.xyz, 1.0);\n"
    "  vec3 l = lp.xyz - wp;\n"
    "  float att = 1.0;\n"
    "  if (u_latt[i].y > 0.0) { att = max(1.0 - max(length(l) - u_latt[i].x, 0.0) * u_latt[i].y, 0.0); att *= att; }\n"
    "  return vec4(l, att);\n"
    "}\n"
    "void main()\n"
    "{\n"
    "  vec3 p = a_pos, nr = a_nrm, tg = a_tan;\n"
    "#ifndef TT_NO_SKIN\n"
    "  if (u_skin > 0.5) {\n"
    "    vec3 sp = vec3(0.0), sn = vec3(0.0), st = vec3(0.0);\n"
    "    float ws = 0.0;\n"
    "    for (int j = 0; j < 3; j++) {\n"
    "      float fi = j == 0 ? a_bi.x : j == 1 ? a_bi.y : a_bi.z;\n"
    "      float w = j == 0 ? a_bw.x : j == 1 ? a_bw.y : a_bw.z;\n"
    // floor first: the Vita's GPU converts float -> int rounding to the nearest even (5.5 -> 6),
    // a PC truncates (5.5 -> 5) - int(fi + 0.5) gave every odd bone the next one's data, and the
    // characters tore into spikes on the real Vita (Vita3K and the PC truncate). Found in the
    // earlier port (2026-12-01).
    "      int i = int(floor(fi + 0.5));\n"
    "      vec4 q = u_bq[i], t = u_bt[i];\n"
    "      w *= t.w;\n"
    "      sp += (qrot(q, a_pos) + t.xyz) * w;\n"
    "      sn += qrot(q, a_nrm) * w;\n"
    "      st += qrot(q, a_tan) * w;\n"
    "      ws += w;\n"
    "    }\n"
    "    if (ws > 0.0) { p = sp / ws; nr = sn; tg = st; }\n"
    "  }\n"
    "#endif\n"
    "  vec3 n = normalize((u_model * vec4(nr, 0.0)).xyz);\n"
    "  vec3 wp = (u_model * vec4(p, 1.0)).xyz;\n"
    "  if (u_lit > 0.5) {\n"
    "#ifdef TT_LITE\n"            // the lights summed here, once per vertex
    "    vec3 c = max(u_lamb + u_shx * n.x + u_shy * n.y + u_shz * n.z, vec3(0.0));\n"
    "    for (int i = 0; i < 4; i++) {\n"
    "      if (u_lpos[i].w < -0.5) continue;\n"
    "      vec4 l = light_vec(i, wp);\n"
    "      c += u_lcol[i] * (max(dot(n, normalize(l.xyz)) * u_latt[i].z + u_latt[i].w, 0.0) * l.w * (1.0 - u_vnd));\n"
    "    }\n"
    "    v_l0 = vec4(u_light_clamp > 0.5 ? max(c, vec3(0.0)) : c, 1.0);\n"
    "    vec3 sp = vec3(0.0);\n"
    "    if (u_spec.w > 0.0) {\n"
    "      vec3 vv = normalize(u_cam_pos - wp);\n"
    "      for (int i = 0; i < 4; i++) {\n"
    "        if (u_lpos[i].w < 0.5) continue;\n"   // (point lights only, as the PC's)
    "        vec4 l = light_vec(i, wp);\n"
    "        float s = max(u_spec.x * max(dot(normalize(vv + normalize(l.xyz)), n), 0.0) + u_spec.y, 0.0);\n"
    "        sp += u_lcol[i] * (s * s * l.w);\n"
    "      }\n"
    "    }\n"
    "    v_spec = sp * u_spec.z;\n"
    "#else\n"
    "    v_l0 = light_vec(0, wp); v_l1 = light_vec(1, wp); v_l2 = light_vec(2, wp); v_l3 = light_vec(3, wp);\n"
    "#endif\n"
    "  } else {\n"
    "    v_l0 = vec4(vec3(u_ambient + (1.0 - u_ambient) * max(dot(n, u_light), 0.0)), 1.0);\n"
    "#ifndef TT_LITE\n"
    "    v_l1 = v_l2 = v_l3 = vec4(0.0);\n"
    "#else\n"
    "    v_spec = vec3(0.0);\n"
    "#endif\n"
    "  }\n"
    "  vec2 uv0 = vec2(u_flip_u > 0.5 ? 1.0 - a_uv.x : a_uv.x, a_uv.y);\n"
    "  v_uv = vec4(mat2(u_tex_m.xy, u_tex_m.zw) * uv0 + u_tex_o, a_uv2);\n"
    "  v_nrm = vec4(n, a_alpha);\n"
    "  v_tan = vec4((u_model * vec4(tg, 0.0)).xyz, dot(wp - u_cam_pos, u_cam_fwd));\n"
    "  v_view = u_cam_pos - wp;\n"
    // the PC's normalmap3lights_env vertex program: the view direction mirrored on the normal, in
    // world space; its x and y place the reflection picture (x / 2 + 1/2, -y / 2 + 1/2)
    "  if (u_refl > 0.0) {\n"
    "    vec3 r = reflect(normalize(wp - u_cam_pos), n);\n"
    "    v_env = vec2(r.x * 0.5 + 0.5, r.y * -0.5 + 0.5);\n"
    "  } else v_env = vec2(0.0);\n"
    "  vec4 cp = u_mvp * vec4(p, 1.0);\n"
    "  if (u_scr.x != 0.0) v_uv.xy = cp.xy / max(cp.w, 0.001) * u_scr.xy - u_scr.zw;\n"
    "  gl_Position = cp;\n"
    "}\n";

// The PC's normalmap3lights pixel programs, per pixel: texture x (max(ambient + the lights, 0) x
// sDebugDiffuseLightIntensity + 2 x lightmap x its alpha [x the bump lookup factor]). With a bump
// map (normalmap3lights_lgt_bmp, ps a09e67df): the normal from the map - (2 g - 1, 2 a - 1, 2 b - 1)
// x (depth, depth, 1), normalised; depth = the part's mfBumpHeight x 2.6 (sMaterialBumpDepth,
// traced) - in the frame x = cross(n, t), y = t, z = n (vs 59a4cd5d); the lightmap term x
// dot(bumped normal, (g, g, b)), (g, g, b) the engine's sBumpLightmapLookup at the lightmap's
// luminance (normalised by its length; captured from the real game, every 8th entry of b here).
const char *kFS =
    "uniform sampler2D u_tex;\n"
    "uniform sampler2D u_lm;\n"
    "uniform sampler2D u_bump;\n"
    "uniform highp float u_lit;\n"   // (highp: the vertex shader shares it, and GLSL ES wants the same precision)
    "uniform float u_use_lm;\n"
    "uniform float u_lm_add;\n"     // 1: the PC's lightmap shader - 2 x lightmap x its alpha + the lights
    "uniform float u_lm_bump;\n"    // 1: a bump-mapped part: the normal from u_bump, the lookup factor (TT_LITE: the factor alone)
    "#ifndef TT_LITE\n"           // the per-pixel lighting (TT_LITE, the Vita: per vertex, no bump)
    "uniform vec3 u_bump_depth;\n"
    "uniform float u_bumplut[33];\n"
    "uniform float u_light_clamp;\n"
    "uniform vec3 u_lamb;\n"       // soft term, constant part (ambient lights, half of directional ones)
    "uniform vec3 u_shx;\n"        // soft term, linear part per normal axis (x, y, z)
    "uniform vec3 u_shy;\n"
    "uniform vec3 u_shz;\n"
    "uniform highp vec4 u_lpos[4];\n"
    "uniform vec3 u_lcol[4];\n"    // colour x intensity x dimmer
    "uniform highp vec4 u_latt[4];\n"
    "#endif\n"
    "uniform float u_lm_scale;\n"
    "uniform float u_alpha_ref;\n"
    "uniform float u_const_alpha;\n"
    "uniform vec4 u_dofp;\n"      // near, far, near fall-off, far fall-off
    "uniform float u_dof_out;\n"  // 1: alpha = the blur amount (scenedepthoffield)
    "uniform float u_glow_out;\n" // > 0: the glow pass's alpha - the part's glow intensity, nothing else
    "uniform highp vec4 u_spec;\n"   // (shared with the vertex shader) specular: a, 1 - a, strength, on
    "uniform highp float u_vnd;\n"
    "uniform vec4 u_spec_col;\n"     // mSpecularColor, w: mSpecularOnAlpha
    "uniform float u_spec_map;\n"    // 1: the colour from u_specmap (mhSpecularColorMap, unit 4)
    "uniform sampler2D u_specmap;\n"
    "varying vec3 v_view;\n"
    "#ifdef TT_LITE\n"
    "varying vec3 v_spec;\n"
    "#endif\n"
    "uniform sampler2D u_env;\n"   // the reflection map (unit 3) and its strength (mfReflectivity)
    "uniform highp float u_refl;\n"   // (highp: shared with the vertex shader)
    "varying vec2 v_env;\n"
    "varying vec4 v_uv;\n"
    "varying vec4 v_nrm;\n"
    "varying vec4 v_tan;\n"
    "varying vec4 v_l0;\n"
    "#ifndef TT_LITE\n"
    "varying vec4 v_l1;\n"
    "varying vec4 v_l2;\n"
    "varying vec4 v_l3;\n"
    "vec3 one_light(int i, vec4 l, vec3 nw)\n"
    "{\n"
    "  if (u_lpos[i].w < -0.5) return vec3(0.0);\n"
    "  return u_lcol[i] * max(dot(nw, normalize(l.xyz)) * u_latt[i].z + u_latt[i].w, 0.0) * l.w;\n"
    "}\n"
    // the PC's normalmap3lights_spc: per point light, (a x + 1 - a)^2 of the half vector's dot
    // with the normal (x^n, n = 1 / eccentricity^2), times its fade and colour
    "vec3 one_spec(int i, vec4 l, vec3 nw, vec3 vv)\n"
    "{\n"
    "  if (u_lpos[i].w < 0.5) return vec3(0.0);\n"
    "  float s = max(u_spec.x * max(dot(normalize(vv + normalize(l.xyz)), nw), 0.0) + u_spec.y, 0.0);\n"
    "  return u_lcol[i] * (s * s * l.w);\n"
    "}\n"
    "#endif\n"
    "void main()\n"
    "{\n"
    "  vec4 c = texture2D(u_tex, v_uv.xy);\n"
    "#ifndef TT_PLAIN\n"          // (TT_PLAIN: draws without a lightmap - no lookup)
    "  vec4 lmt = texture2D(u_lm, v_uv.zw);\n"
    "  vec3 lm = lmt.rgb * u_lm_scale;\n"
    "#endif\n"
    "  vec3 light;\n"
    "#if !defined(TT_LITE) && !defined(TT_PLAIN)\n"
    "  vec3 spec_n = normalize(v_nrm.xyz);\n"   // (the specular's normal: the bumped one where there is a bump map)
    "#endif\n"
    "#if defined(TT_PLAIN)\n"
    "  light = v_l0.xyz;\n"
    "#elif defined(TT_LITE)\n"
    // (the light map of a part with relief counts for less: u_bumplut against a flat normal, as a line)
    "  float lf = 1.0 - u_lm_bump * (0.2928 - 0.633 * max(min(dot(lmt.rgb, vec3(0.3, 0.59, 0.11)), 1.0) - 0.57, 0.0));\n"
    "  light = u_lm_add > 0.5 ? lm * (lmt.a * lf) + v_l0.xyz : mix(v_l0.xyz, lm, u_use_lm);\n"
    "#else\n"
    "  if (u_lit > 0.5) {\n"
    "    vec3 n = normalize(v_nrm.xyz), nw = n, nts = vec3(0.0, 0.0, 1.0);\n"
    "    if (u_lm_bump > 0.5) {\n"
    "      vec4 s = texture2D(u_bump, v_uv.xy);\n"
    "      nts = normalize(vec3(2.0 * s.g - 1.0, 2.0 * s.a - 1.0, 2.0 * s.b - 1.0) * u_bump_depth);\n"
    "      vec3 t = v_tan.xyz - n * dot(n, v_tan.xyz);\n"
    "      t = dot(t, t) > 1e-8 ? normalize(t) : vec3(1.0, 0.0, 0.0);\n"
    "      nw = normalize(cross(n, t) * nts.x + t * nts.y + n * nts.z);\n"
    "    }\n"
    "    spec_n = nw;\n"
    "    vec3 sum = max(u_lamb + u_shx * nw.x + u_shy * nw.y + u_shz * nw.z, vec3(0.0));\n"
    "    sum += (one_light(0, v_l0, nw) + one_light(1, v_l1, nw) + one_light(2, v_l2, nw) + one_light(3, v_l3, nw)) * (1.0 - u_vnd);\n"
    "    vec3 vl = u_light_clamp > 0.5 ? max(sum, vec3(0.0)) : sum;\n"
    "    float bf = 1.0;\n"
    "    if (u_lm_bump > 0.5) {\n"
    "      float x = min(dot(lmt.rgb, vec3(0.3, 0.59, 0.11)), 1.0) * 32.0;\n"
    "      int i = int(floor(min(x, 31.0)));\n"
    "      float lo = 0.0, hi = 0.0;\n"
    "      for (int k = 0; k < 32; k++) if (k == i) { lo = u_bumplut[k]; hi = u_bumplut[k + 1]; }\n"
    "      float b = mix(lo, hi, x - float(i)), g = sqrt(max(1.0 - b * b, 0.0));\n"
    "      bf = g * nts.x + g * nts.y + b * nts.z;\n"
    "    }\n"
    "    light = u_lm_add > 0.5 ? lm * lmt.a * bf + vl : mix(vl, lm, u_use_lm);\n"
    "  } else {\n"
    "    light = mix(v_l0.xyz, lm, u_use_lm);\n"
    "  }\n"
    "#endif\n"
    "  float a = c.a * v_nrm.w * u_const_alpha;\n"
    "#ifndef TT_NO_DISCARD\n"      // (a shader with discard costs the tile GPU its hidden-surface removal)
    "  if (a < u_alpha_ref) discard;\n"
    "#endif\n"
    "  gl_FragColor = vec4(c.rgb * light, a);\n"
    "#ifndef TT_PLAIN\n"
    "  if (u_spec.w > 0.0) {\n"
    "#ifdef TT_LITE\n"
    "    vec3 sp = v_spec;\n"
    "#else\n"
    "    vec3 nn = spec_n, vv = normalize(v_view);\n"
    "    vec3 sp = (one_spec(0, v_l0, nn, vv) + one_spec(1, v_l1, nn, vv) + one_spec(2, v_l2, nn, vv) + one_spec(3, v_l3, nn, vv)) * u_spec.z;\n"
    "#endif\n"
    "    sp = max(sp * (u_spec_map > 0.5 ? texture2D(u_specmap, v_uv.xy).rgb : u_spec_col.rgb), vec3(0.0));\n"
    "    gl_FragColor.rgb += sp;\n"
    "    gl_FragColor.a += dot(sp, vec3(0.45, 0.885, 0.165)) * u_spec_col.w;\n"
    "  }\n"
    "#endif\n"
    // (normalmap3lights_env's pixel program: + the picture at v_env x the reflectivity x the
    // picture's alpha at the texture's own coordinates)
    "  if (u_refl > 0.0) gl_FragColor.rgb += texture2D(u_env, clamp(v_env, 0.0, 1.0)).rgb * u_refl * texture2D(u_env, v_uv.xy).a;\n"
    "#ifndef TT_PLAIN\n"
    "  if (u_dof_out > 0.5) {\n"   // 0.5 sharp, to 1 beyond far, to 0 before near
    "    float z = max(v_tan.w, 0.0);\n"
    "    gl_FragColor.a = z < u_dofp.x ? 0.5 - 0.5 * min((u_dofp.x - z) / u_dofp.z, 1.0)\n"
    "                                  : 0.5 + 0.5 * clamp((z - u_dofp.y) / u_dofp.w, 0.0, 1.0);\n"
    "  }\n"
    "  if (u_glow_out > 0.0) gl_FragColor = vec4(0.0, 0.0, 0.0, u_glow_out);\n"
    "#endif\n"
    "}\n";

enum { A_POS, A_NRM, A_UV, A_UV2, A_ALPHA, A_BI, A_BW, A_TAN };

// 4 x 4 matrices, column-major (GL)
struct Mat4 {
    float m[16];
    static Mat4 identity() { Mat4 r{}; r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1; return r; }
};
// A sphere (world centre, radius) against the view's six planes (vp column-major: plane = row 3
// +- row 0 / 1 / 2): false when wholly outside one of them.
bool sphere_in_view(const float *m, float x, float y, float z, float r) {
    for (int i = 0; i < 3; i++)
        for (int sg = -1; sg <= 1; sg += 2) {
            const float a = m[3] + sg * m[i], b = m[7] + sg * m[4 + i], c = m[11] + sg * m[8 + i], d = m[15] + sg * m[12 + i];
            const float len = std::sqrt(a * a + b * b + c * c);
            if (len > 0 && a * x + b * y + c * z + d < -r * len) return false;
        }
    return true;
}

// the box (b0 - b1, through the model matrix mm) against the view's planes (vp): outside when all
// eight corners are beyond one plane
bool box_in_view(const float *vp, const float *mm, const Vec3 &b0, const Vec3 &b1) {
    float cx[8], cy[8], cz[8];
    for (int k = 0; k < 8; k++) {
        const float x = k & 1 ? b1.x : b0.x, y = k & 2 ? b1.y : b0.y, z = k & 4 ? b1.z : b0.z;
        cx[k] = mm[0] * x + mm[4] * y + mm[8] * z + mm[12];
        cy[k] = mm[1] * x + mm[5] * y + mm[9] * z + mm[13];
        cz[k] = mm[2] * x + mm[6] * y + mm[10] * z + mm[14];
    }
    for (int i = 0; i < 3; i++)
        for (int sg = -1; sg <= 1; sg += 2) {
            const float a = vp[3] + sg * vp[i], b = vp[7] + sg * vp[4 + i], c = vp[11] + sg * vp[8 + i], d = vp[15] + sg * vp[12 + i];
            int out = 0;
            for (int k = 0; k < 8; k++) out += a * cx[k] + b * cy[k] + c * cz[k] + d < 0;
            if (out == 8) return false;
        }
    return true;
}

Mat4 operator*(const Mat4 &a, const Mat4 &b) {
    Mat4 r{};
    for (int c = 0; c < 4; c++)
        for (int rr = 0; rr < 4; rr++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a.m[k * 4 + rr] * b.m[c * 4 + k];
            r.m[c * 4 + rr] = s;
        }
    return r;
}
// the matrix of p -> rotate(t.rot, p * scale) + t.trans
Mat4 from_transform(const Transform &t, Vec3 scale) {
    Vec3 ex = rotate(t.rot, {scale.x, 0, 0}), ey = rotate(t.rot, {0, scale.y, 0}), ez = rotate(t.rot, {0, 0, scale.z});
    Mat4 r = Mat4::identity();
    r.m[0] = ex.x; r.m[1] = ex.y; r.m[2] = ex.z;
    r.m[4] = ey.x; r.m[5] = ey.y; r.m[6] = ey.z;
    r.m[8] = ez.x; r.m[9] = ez.y; r.m[10] = ez.z;
    r.m[12] = t.trans.x; r.m[13] = t.trans.y; r.m[14] = t.trans.z;
    return r;
}

Vec3 apply(const Transform &t, const Vec3 &p) { return rotate(t.rot, p) + t.trans; }

const PropertySetKey *key(World &w, Agent *a, const char *name) {
    if (!a->props) return nullptr;
    // the name's hash, once per (literal) name: asked for every agent every frame
    static std::unordered_map<const char *, uint64_t> crcs;
    auto it = crcs.find(name);
    if (it == crcs.end()) it = crcs.emplace(name, crc64(name)).first;
    return a->props->find(it->second, w.props());
}

// Posing spread over the cores (jobs.h): while the draw list is built the main thread only gathers
// each skinned agent's animation layers (that loads and caches files); the mixing (pure arithmetic
// on the skeleton and clips) and each GPU-skinned mesh's bone palette then run as pieces on the
// helper threads (the Vita: cores 1 - 3; the PC: in order on the caller), before anything is drawn.
// TOMI_NO_JOBS=1 / no-jobs.txt in the data folder: all on the main thread, as before.
struct PoseJob {
    const SkeletonData *skel;
    std::vector<AnimLayer> layers;
    std::vector<Transform> *out;
    std::vector<LookAtApply> looks;   // head turns after the mix (anim/lookat.h)
    const HeldPose *held = nullptr;   // where ended animations left bones that nothing plays on (Agent::held_pose), ...
    std::vector<char> held_at;        // ... and which those are
    std::unique_ptr<MixSplit> split;  // a big pose spread over several pieces (run_combined)
};
// fine-timers.txt: the longest single pose piece and the pieces per batch (logged every 60 scenes)
std::atomic<unsigned> g_pose_longest_us{0}, g_pose_pieces{0}, g_pose_batches{0};
std::atomic<unsigned> g_pose_longest_what{0};   // its layers << 20 | bones << 8 | look-ats (for the log)
std::atomic<unsigned> g_pose_look_us{0};        // the longest head-turn step alone
// a pose job's work: the mix, then the head turns
void finish_pose(PoseJob &j) {
    const uint64_t t0 = plat_ticks_us();
    mix(*j.skel, j.layers, *j.out, j.held, &j.held_at);
    const uint64_t t1 = plat_ticks_us();
    if (!j.looks.empty()) apply_lookats(*j.skel, j.looks, *j.out);
    j.out = nullptr;
    const unsigned us = (unsigned)(plat_ticks_us() - t0), lus = (unsigned)(plat_ticks_us() - t1);
    for (unsigned m = g_pose_look_us.load(); lus > m && !g_pose_look_us.compare_exchange_weak(m, lus);) {}
    for (unsigned m = g_pose_longest_us.load(); us > m;)
        if (g_pose_longest_us.compare_exchange_weak(m, us)) {
            g_pose_longest_what = (unsigned)(std::min<size_t>(j.layers.size(), 4095) << 20 | std::min<size_t>(j.skel->bones.size(), 4095) << 8 |
                                             std::min<size_t>(j.looks.size(), 255));
            break;
        }
}
struct PalJob {
    const std::vector<uint64_t> *bones;     // the mesh's bones
    const SkeletonData *skel;
    const std::vector<Transform> *now, *rest;
    size_t palette;                          // index into palettes_
    int skin_bones;
    const std::vector<int> *map;             // per mesh bone: its skeleton bone (Renderer::bone_map)
    int dep = -1;                            // the pose job that makes `now` (run_combined; -1: made already)
};
std::vector<PoseJob> g_pose_jobs;
std::vector<PalJob> g_pal_jobs;
std::vector<std::vector<float>> *g_palettes;

void fill_palette(const std::vector<uint64_t> &bones, const SkeletonData &skel, const std::vector<Transform> &now,
                  const std::vector<Transform> &rest, std::vector<float> &palette, int skin_bones,
                  const std::vector<int> *map) {
    // per mesh bone: rest -> now as a rotation q and translation t (p' = q p + t);
    // t.w = 1 when the skeleton has the bone (else its weights drop out)
    palette.assign((size_t)skin_bones * 8, 0.0f);
    for (size_t k = 0; k < bones.size(); k++) {
        float *q = palette.data() + k * 4, *t = palette.data() + (size_t)skin_bones * 4 + k * 4;
        q[3] = 1;
        const int b = map && k < map->size() ? (*map)[k] : skel.index(bones[k]);
        if (b < 0 || (size_t)b >= now.size() || (size_t)b >= rest.size()) continue;
        const Transform &n = now[(size_t)b], &r = rest[(size_t)b];
        Quat qr = n.rot * conj(r.rot);
        Vec3 tr = n.trans - rotate(qr, r.trans);
        q[0] = qr.x; q[1] = qr.y; q[2] = qr.z; q[3] = qr.w;
        t[0] = tr.x; t[1] = tr.y; t[2] = tr.z; t[3] = 1;
    }
}

void run_pose_job(void *, int i) {
    PoseJob &j = g_pose_jobs[(size_t)i];
    if (j.out) finish_pose(j);
}
void run_pal_job(void *, int i) {
    const PalJob &j = g_pal_jobs[(size_t)i];
    fill_palette(*j.bones, *j.skel, *j.now, *j.rest, (*g_palettes)[j.palette], j.skin_bones, j.map);
}
// the poses and then the palettes as one batch (a palette piece waits for its pose's piece: those
// come first, so they are taken or done already) - started before the draw records are collected and
// finished after, so the helpers pose while the main thread prepares (draw_scene)
// The batch's pieces: a pose whole; a big pose's layers read and its bones mixed in parts (one
// character's pose - LeChuck's - took ~4 ms on one helper while the others waited), then chained;
// a palette. A piece first waits for the pieces [dep0, dep1) it needs (always earlier ones).
struct PosePiece { int kind, job; size_t a, b; int dep0, dep1; };
enum { kPoseWhole, kPoseSample, kPoseBones, kPoseFinish, kPalette };
std::vector<PosePiece> g_pieces;
// fine-timers.txt: the batch pieces' time by kind (whole, read, mix, finish, palette) and the time
// pieces waited for the ones they need, summed over the threads (logged every 60 scenes)
bool g_piece_timers;
std::atomic<unsigned> g_piece_us[5], g_piece_dep_us;
void run_combined(void *, int i) {
    const PosePiece &p = g_pieces[(size_t)i];
    const uint64_t t0 = g_piece_timers ? plat_ticks_us() : 0;
    for (int d = p.dep0; d < p.dep1; d++) jobs_wait_done(d);   // (not jobs_wait: see jobs.h)
    const uint64_t t1 = g_piece_timers ? plat_ticks_us() : 0;
    if (g_piece_timers) g_piece_dep_us += (unsigned)(t1 - t0);
    struct Timed {   // (the piece's own time, at the end of the switch below)
        int kind; uint64_t t1;
        ~Timed() { if (g_piece_timers) g_piece_us[kind] += (unsigned)(plat_ticks_us() - t1); }
    } timed{p.kind, t1};
    switch (p.kind) {
    case kPoseWhole: run_pose_job(nullptr, p.job); break;
    case kPoseSample: mix_split_sample(*g_pose_jobs[(size_t)p.job].split, p.a, p.b); break;
    case kPoseBones: mix_split_bones(*g_pose_jobs[(size_t)p.job].split, p.a, p.b); break;
    case kPoseFinish: {
        PoseJob &j = g_pose_jobs[(size_t)p.job];
        mix_split_finish(*j.split, *j.out);
        if (!j.looks.empty()) apply_lookats(*j.skel, j.looks, *j.out);
        j.out = nullptr;
        break;
    }
    case kPalette: run_pal_job(nullptr, p.job); break;
    }
}
// The posing batch's pieces (run_combined): the poses (big ones split), and the palettes when
// `palettes` - also for the poses that agents hanging on a bone wait for in the middle of the draw
// list (LeChuck's, the monkey in his hand: ~4 ms whole on one core while the main thread waited)
void build_pieces(bool palettes, size_t nj = (size_t)-1) {
    // (only the first `nj` pose jobs: the mid-list batch takes those the set-aside agents need)
    if (nj > g_pose_jobs.size()) nj = g_pose_jobs.size();
    // the biggest poses first (layers x bones): the helpers take pieces in order, and one
    // character's pose (LeChuck's, 2 - 8 ms on the Vita) started last held the frame up -
    // each piece writes only its own pose, so the order changes nothing else.
    // TOMI_POSE_ORDER=made: in the order made, as before
    static const bool made_order = getenv("TOMI_POSE_ORDER") != nullptr;
    if (!made_order)
        std::stable_sort(g_pose_jobs.begin(), g_pose_jobs.begin() + (long)nj, [](const PoseJob &a, const PoseJob &b) {
            return a.layers.size() * a.skel->bones.size() > b.layers.size() * b.skel->bones.size();
        });
    for (PalJob &p : g_pal_jobs) {
        p.dep = -1;
        for (size_t k = 0; k < nj; k++)
            if (g_pose_jobs[k].out == p.now) { p.dep = (int)k; break; }
    }
    // the pieces: big poses (layers x bones >= TOMI_POSE_SPLIT, default 600; 0: none) in
    // three parts read and three mixed, then chained; the rest whole; then the palettes
    static const size_t split_at = getenv("TOMI_POSE_SPLIT") ? (size_t)atol(getenv("TOMI_POSE_SPLIT")) : 600;
    const size_t parts = 3;
    const size_t n = nj + (palettes ? g_pal_jobs.size() : 0);
    size_t room = n < JOBS_MAX ? JOBS_MAX - n : 0;   // (a split pose adds 2 x parts pieces: only while they fit)
    g_pieces.clear();
    std::vector<int> done_piece(nj, -1), sample0(nj, -1);
    for (size_t k = 0; k < nj; k++) {
        PoseJob &j = g_pose_jobs[k];
        const size_t nl = j.layers.size(), nb = j.skel->bones.size();
        if (j.out && split_at > 0 && nl >= 2 && nl * nb >= split_at && room >= 2 * parts) {
            room -= 2 * parts;
            j.split = std::make_unique<MixSplit>();
            mix_split_prepare(*j.split, *j.skel, std::move(j.layers), j.held, &j.held_at);
            sample0[k] = (int)g_pieces.size();
            for (size_t q = 0; q < parts; q++)
                g_pieces.push_back({kPoseSample, (int)k, nl * q / parts, nl * (q + 1) / parts, 0, 0});
        } else {
            done_piece[k] = (int)g_pieces.size();
            g_pieces.push_back({kPoseWhole, (int)k, 0, 0, 0, 0});
        }
    }
    std::vector<int> bones0(nj, -1);
    for (size_t k = 0; k < nj; k++) {
        if (sample0[k] < 0) continue;
        const size_t nb = g_pose_jobs[k].skel->bones.size();
        bones0[k] = (int)g_pieces.size();
        for (size_t q = 0; q < parts; q++)
            g_pieces.push_back({kPoseBones, (int)k, nb * q / parts, nb * (q + 1) / parts, sample0[k], sample0[k] + (int)parts});
    }
    for (size_t k = 0; k < nj; k++) {
        if (bones0[k] < 0) continue;
        done_piece[k] = (int)g_pieces.size();
        g_pieces.push_back({kPoseFinish, (int)k, 0, 0, bones0[k], bones0[k] + (int)parts});
    }
    for (size_t k = 0; palettes && k < g_pal_jobs.size(); k++) {
        const int d = g_pal_jobs[k].dep >= 0 ? done_piece[(size_t)g_pal_jobs[k].dep] : -1;
        g_pieces.push_back({kPalette, (int)k, 0, 0, d >= 0 ? d : 0, d >= 0 ? d + 1 : 0});
    }
}

// every piece of a list, JOBS_MAX at a time
void run_all(size_t n, void (*fn)(void *, int)) {
    for (size_t at = 0; at < n; at += JOBS_MAX) {
        const int k = (int)std::min<size_t>(JOBS_MAX, n - at);
        if (at == 0) { jobs_start(fn, nullptr, k); jobs_finish(); continue; }
        // (later chunks: the index is offset through a small trampoline)
        static size_t base;
        static void (*inner)(void *, int);
        base = at;
        inner = fn;
        jobs_start([](void *, int i) { inner(nullptr, (int)(base + (size_t)i)); }, nullptr, k);
        jobs_finish();
    }
}

bool jobs_on() {
    static const bool on = [] {
        if (getenv("TOMI_NO_JOBS")) return false;
        PlatFile *f = plat_file_open("no-jobs.txt");
        if (f) plat_file_close(f);
        plat_log(PLAT_LOG_INFO, "posing: %s (no-jobs.txt: all on the main thread)", f ? "main thread" : "spread over the cores");
        return f == nullptr;
    }();
    return on;
}

// every shader value the renderer sets, by name (one location table per shader variant)
#define TT_UNIFORMS(X) X(mvp) X(model) X(light) X(ambient) X(lit) X(lamb) X(shx) X(shy) X(shz) X(lpos) \
    X(lcol) X(latt) X(tex) X(lm) X(use_lm) X(lm_scale) X(alpha_ref) X(const_alpha) X(light_clamp) X(lm_bump) \
    X(bumplut) X(bump) X(bump_depth) X(cam_pos) X(cam_fwd) X(dofp) X(dof_out) X(glow_out) X(flip_u) X(lm_add) \
    X(tex_m) X(tex_o) X(scr) X(skin) X(bq) X(bt) X(env) X(refl) X(spec) X(spec_col) X(spec_map) X(specmap) X(vnd)

// test settings read in per-draw / per-light code: once (getenv searches the environment each call)
bool tt_env_light_trace() { static const bool v = getenv("TOMI_LIGHT_TRACE") != nullptr; return v; }
bool tt_env_light_ipad() { static const bool v = getenv("TOMI_LIGHT_IPAD") != nullptr; return v; }
bool tt_env_dir_old() { static const bool v = getenv("TOMI_DIR_FLIP") != nullptr; return v; }
bool tt_env_untextured() { static const bool v = getenv("TOMI_UNTEXTURED") != nullptr; return v; }

// The specular fit (T3EffectMaterialInterface::GetSpecularFactor 0x3f60bc): the PC's shaders raise the
// (the real deck's constants, oracle spectrace_deckconst.txt: sMaterialSpecularParams0 = (a, 1 - a,
// mfReflectivity, mSpecularOnAlpha), Params1 = (mSpecularColor, eccentricity); a 35.4652 / 8.77819 /
// 7.00095 for eccentricity 0.1005 / 0.2041 / 0.2294, this fit 35.4653 / 8.7788 / 7.0005)
// half vector's dot product x to n = 1 / max(eccentricity^2, 1e-6) as (a x + 1 - a)^2, with a such
// that the largest difference from x^n on 0..1 is as small as it gets. Kept per eccentricity.
// (The powers are worked out once a value, not in each of the 120 steps: 0.15 s a value on the Vita, in the
// middle of the frame that first showed a character with it - ~0.6 s at the dock. ready_mesh asks for a
// model's values when it is loaded. The results are the same to the bit.)
float specular_fit(float ecc) {
    static std::mutex lock;
    static std::unordered_map<float, float> done;
    {
        std::lock_guard<std::mutex> g(lock);
        auto it = done.find(ecc);
        if (it != done.end()) return it->second;
    }
    const double n = 1.0 / std::max((double)ecc * ecc, 1e-6);
    std::vector<double> xn(1001);
    for (int i = 0; i <= 1000; i++) xn[(size_t)i] = std::pow(i / 1000.0, n);
    auto err = [&](double a) {
        double m = 0;
        for (int i = 0; i <= 1000; i++) {
            const double x = i / 1000.0, v = std::max(a * x + 1 - a, 0.0);
            m = std::max(m, std::fabs(v * v - xn[(size_t)i]));
        }
        return m;
    };
    double lo = 1, hi = std::max(2.0, n);
    const double g_ = 0.6180339887;
    for (int k = 0; k < 60; k++) {
        const double c = hi - g_ * (hi - lo), d = lo + g_ * (hi - lo);
        if (err(c) < err(d)) hi = d; else lo = c;
    }
    std::lock_guard<std::mutex> g(lock);
    return done[ecc] = (float)((lo + hi) / 2);
}

bool ends_with(const std::string &s, const char *suf) {
    size_t n = strlen(suf);
    return s.size() >= n && s.compare(s.size() - n, n, suf) == 0;
}

}  // namespace

struct Renderer::GpuMesh {
    MeshData data;
    bool ok = false;
    unsigned vbo[8] = {0, 0, 0, 0, 0, 0, 0, 0};   // pos, normal, uv, uv2, alpha; skinned: bone indices, weights; tangent
    bool gpu_skin = false;               // skinned in the vertex shader (bones <= TT_SKIN_BONES)
    unsigned seq = 0;                    // (as GpuTexture::seq)
    bool cull_checked = false, cull_never = false;   // view culling: the box as a sphere (once)
    signed char rain = -1;               // the rain spheres' mesh (rain-half.txt); -1: not looked yet
    signed char unseen = -1;             // 1: every vertex wholly see-through; -1: not looked yet
    Vec3 cull_c{0, 0, 0};
    float cull_r = 0;
    // per part, one record (one block of memory: the Vita fetched three before): its textures when
    // nothing overrides them (tex_done), and its entry in the chores' texture table (World::tex_xforms;
    // null: none) found while the table had size xf_gen - 1 (0: not looked up; the table only ever
    // gains entries, at fixed places - a std::map)
    // The overridden way (a chore's swap, the agent's override lists or "Render Texture Overrides")
    // is remembered too: for which agent and a fingerprint of every name it reads (slow_*)
    struct SetPick { size_t xf_gen = 0; const Agent *xf_agent = nullptr; const TexXform *txf = nullptr; const Renderer::GpuTexture *dt = nullptr, *lt = nullptr; bool tex_done = false;
                     const Agent *slow_agent = nullptr; uint64_t slow_fp = 0; const Renderer::GpuTexture *slow_dt = nullptr, *slow_lt = nullptr; bool slow_skip = false;
                     // the table's entry for the texture alone (the same for every agent without entries of
                     // its own: the two pirate ships, the barrels and the cloud domes share their meshes, and
                     // the one-agent record above was looked up again for each, ~230 times a frame)
                     size_t bare_gen = 0; const TexXform *bare_txf = nullptr; };
    std::vector<SetPick> set_pick;
    unsigned ibo = 0;
    std::vector<float> skin_pos, skin_nrm;   // skinned: this frame's vertices
};

// draw_scene's list. pending: the slow way still to do (on the main thread: it may load)
struct Renderer::TexPick { const GpuTexture *dt = nullptr, *lt = nullptr; const TexXform *txf = nullptr; bool skip = false; bool pending = false; };
// a part of a model: its matrix, and that with the view (kept elsewhere: a model's parts share them)
struct Renderer::Item { GpuMesh *m; const MeshData::Set *set; const Mat4 *model, *mvp; float depth; bool blend; Agent *agent;
                        int layer; bool depth_test, depth_write; float alpha; int palette; TexPick tex;
                        Vec3 ball{0, 0, 0}; };   // ball: its sphere's centre in the world (light_place)
// the original's render instances (docs/renderer-original.md): everything a draw needs, resolved once
struct Renderer::Inst {
    const Item *it;
    const GpuTexture *dt, *lt_bind, *bt;   // diffuse, lightmap as bound, bump
    int mode, state, light;                // light: a block in `blocks`, -1 none
    float ref, calpha, tm[4], to[2];
    bool lit, lm_add, use_lm, bumped;      // bumped: it has a relief picture (`bt`: only where the shaders show it)
    uint32_t effect;
    // looked up when it is first drawn with them: its reflection and shine pictures, its shine's fit
    mutable bool env_known, shine_known;
    mutable const GpuTexture *env, *shine;
    mutable float fit;
};

namespace {
// room for a picture's matrices, which stay where they are while more come (the memory is kept for the next picture)
struct MatRoom {
    static constexpr size_t kBlock = 256;
    std::vector<std::unique_ptr<Mat4[]>> blocks;
    size_t used = 0;
    void clear() { used = 0; }
    Mat4 *add() {
        if (used / kBlock == blocks.size()) blocks.emplace_back(new Mat4[kBlock]);
        Mat4 *m = &blocks[used / kBlock][used % kBlock];
        used++;
        return m;
    }
    const Mat4 *add(const Mat4 &v) { Mat4 *m = add(); *m = v; return m; }
};
}  // namespace

// ---- the kept list ----
// What draw_scene works out for an agent and its parts stays from picture to picture while nothing of the agent changed (the numbers
// that the drawing's copy of the game gives each agent: Scene::marks). At Flotsam's docks 357 agents were asked and ~460 parts made,
// lit and sorted for every picture, ~40 of them other than in the picture before: 17 of the 27 ms of the Vita's drawing there.
// Each picture still has: what hangs on bones and what turns to the camera placed; the parts in view found; their matrices with the
// view; pictures that chores move or swap; the lights' colours. TOMI_DRAW_ANEW=1 / draw-anew.txt: everything anew, as before (so
// without a copy, and with a test switch that changes the list: kept_list_on)
struct Renderer::KeptPart {
    Item it;
    Inst in;                          // (of `it`, above)
    uint64_t order1 = 0, order2 = 0;  // its place among the parts: layer and effect; pictures and model
    uint64_t group = 0;               // its light group
    uint32_t lights_at = 0;           // its light set (pick) is of these lights (KeptScene::lights_gen) ...
    int pick = -1;                    // (-1: the group has no lights)
    Vec3 at{0, 0, 0};                 // ... and for this place
    Mat4 *own = nullptr;              // its own two matrices (Item::model, mvp): it does not sit at the model's origin
    bool on_bone = false;             // it follows a bone whole
    bool gone = false;                // not drawn: overridden with nothing; the vignette's panel that shows nothing
    bool glows = false, settled = false;
    std::string swap;                 // the picture that a chore puts in place of its own, as last picked
};
struct Renderer::KeptMesh {
    GpuMesh *m = nullptr;
    bool ready = false;               // its parts are made: when it first comes into view
    uint32_t tex_names = 0;           // (World::tex_xform_names then)
    bool moved = true;                // its agent moved since it was last in view: its parts' own matrices, sides and lights are looked at again
    bool sphere = false;
    float x = 0, y = 0, z = 0, r = 0; // its sphere in the world (while `sphere`)
    std::vector<KeptPart> parts;      // (they stay where they are: Inst::it)
    std::vector<Mat4> own;
};
struct Renderer::KeptAgent {
    Agent *a = nullptr;
    uint32_t dress = 0;               // Scene::AgentMark::dress its models and parts are of
    bool shadow = false;              // "<parent>_shadow": not drawn while the parent is hidden
    bool shares = false;              // posed and placed with another agent's skeleton
    bool on_bone = false;             // it, or something it hangs on, hangs on a bone
    bool late = false;                // drawn among the see-through parts (drawn_late)
    bool facing = false, clear = false, always = false;   // turned to the camera; see-through altogether; never left out ("Render Cull" off)
    bool redo = true;                 // its matrix has to be made again: another place or size
    uint32_t place = 0;               // Scene::AgentMark::place it stands at
    Transform stood;
    Vec3 scale{1, 1, 1};
    Mat4 model{}, mvp{};
    int layer = 0;
    bool depth_test = true, depth_write = true;
    float alpha = 1;
    std::vector<KeptMesh> meshes;
};
struct Renderer::KeptScene {
    std::vector<uint32_t> look;                       // per agent: the mark its entry was made at (0: never)
    std::vector<std::unique_ptr<KeptAgent>> agents;   // null: nothing of it is drawn
    // the light sets in use: a group and its lights for the parts at some place (`dynamic`: pc_part); `block`: its values in picture `made`
    struct Pick { uint64_t group; bool lightmapped, own; Vec3 ambient; int n, light[3]; int amb, dir; bool dynamic; int block; uint32_t made; };
    std::vector<Pick> picks;
    uint32_t lights_gen = 0, picture = 0;
    uint64_t lights_sig = 0;                          // ... of these lights: where they stand (as of SceneLights::changes, and so ranked)
    uint32_t lights_changes = 0;
    bool by_radius = true;
    // the last picture's parts, as the list had them and as they were drawn; `sorted`: no part has changed its place since
    struct At { uint64_t layer; float depth; uint32_t at; KeptPart *p; };
    std::vector<KeptPart *> opaque, opaque_order;
    std::vector<At> blended;                          // (as drawn)
    std::vector<KeptPart *> blended_list;
    bool sorted = false;
};

Renderer::Renderer(World &w) : w_(w) {}

// not with the switches of tests that change the list's parts one by one: those have the list anew
static bool kept_list_on() {
    static const bool on = [] {
        for (const char *n : {"TOMI_DRAW_ANEW", "TOMI_SKIP_SET", "TOMI_TEXXF_EVERY_DRAW", "TOMI_PICK_PER_PART", "TOMI_TEX_SLOW_EVERY_DRAW", "TOMI_TEX_PICK_LOG",
                              "TOMI_UNTEXTURED", "TOMI_TEX_AT_COLLECT", "TOMI_PARTS_CORES", "TOMI_SKIP_AGENTS", "TOMI_BONE_LOG", "TOMI_CAMFACE", "TOMI_NO_CULL",
                              "TOMI_CULL_SPHERE", "TOMI_PART_MATRICES", "TOMI_DEPTH_LIST", "TOMI_LAYER_STRICT", "TOMI_LIGHTS_PER_FRAME", "TOMI_LIGHTS",
                              "TOMI_UNLIT_ADDITIVE", "TOMI_NO_BUMP_LM", "TOMI_CULL", "TOMI_VIGNETTE_OLD_CULL", "TOMI_VIG_CULLFLIP", "TOMI_VIG_SKIP", "TOMI_CULL_LOG",
                              "TOMI_TEX_FORCE_V", "TOMI_ITEM_LOG", "TOMI_SKIP_LM", "TOMI_LIGHT_TRACE", "TOMI_LIGHT_IPAD", "TOMI_LIGHT_PICK_STRENGTH",
                              "TOMI_LIGHT_BASE_EVERY_CALL", "TOMI_NO_PLACED_MEMO"})
            if (getenv(n)) return false;
        for (const char *f : {"draw-anew.txt", "parts-cores.txt", "skip-agents.txt", "no-cull.txt"})
            if (PlatFile *p = plat_file_open(f)) { plat_file_close(p); plat_log(PLAT_LOG_INFO, "%s: the drawing's list is made anew for each picture", f); return false; }
        return meta_pc_layouts();
    }();
    return on;
}

Renderer::~Renderer() {
    for (auto &kv : meshes_) {
        GpuMesh &m = *kv.second;
        if (m.vbo[0]) glDeleteBuffers(8, m.vbo);
        if (m.ibo) glDeleteBuffers(1, &m.ibo);
    }
    for (auto &kv : textures_) gfx_gl_texture_free(kv.second.id);
    gfx_gl_texture_free(white_);
    if (prog_) glDeleteProgram(prog_);
}

static bool data_switch(const char *name);
extern bool g_relief;

bool Renderer::init() {
    static const char *const attribs[] = {"a_pos", "a_nrm", "a_uv", "a_uv2", "a_alpha", "a_bi", "a_bw", "a_tan", nullptr};
    // TT_LITE (the Vita; TOMI_SHADER_LITE=1 on the PC to see it): the lights per vertex and no bump
    // detail - the per-pixel version (4 lights, bump map, 32-step lookup a pixel) is for the PC
#ifdef __vita__
    // (shader-full.txt in the data folder: the PC's per-pixel lighting and bump maps - to see what they cost)
    const bool lite = !data_switch("shader-full.txt");
#else
    const bool lite = getenv("TOMI_SHADER_LITE") != nullptr;
#endif
    g_relief = !lite || getenv("TOMI_RELIEF_LOADED") || data_switch("relief-loaded.txt");
    // the GPU bone palette: TT_SKIN_BONES per mesh, or TOMI_GPU_BONES / gpu-bones.txt in the data
    // folder (a number: the Vita reads no environment); TOMI_CPU_SKIN / cpu-skin.txt: on the CPU
    bool cpu_skin_file = false;
    {
        size_t n = 0;
        if (void *b = plat_file_load("gpu-bones.txt", &n)) {
            std::string t((const char *)b, n);
            plat_free(b);
            if (atoi(t.c_str()) > 0) skin_bones_ = atoi(t.c_str());
        }
        if (const char *e = getenv("TOMI_GPU_BONES"); e && atoi(e) > 0) skin_bones_ = atoi(e);
        if (PlatFile *f = plat_file_open("cpu-skin.txt")) { plat_file_close(f); cpu_skin_file = true; }
    }
    const std::string defs = std::string(lite ? "#define TT_LITE 1\n" : "") + "#define TT_BONES " + std::to_string(skin_bones_) + "\n";
    const std::string defs_small = std::string(lite ? "#define TT_LITE 1\n" : "") + "#define TT_BONES " + std::to_string(small_bones_) + "\n";
    // three variants of the scene shader (switches on the same text): 0 main; 1 without the cutout's
    // discard (draws with no alpha threshold - the same picture; on the Vita's tile GPU a shader with
    // discard loses its hidden-surface removal); 2 "plain", the Vita's (lite) only - also no
    // lightmap lookup and no depth-of-field / glow outputs, for draws that use none (the rain, the
    // sky domes, the vignette; the GPU test: the rain alone half of the Vita's GPU time).
    // TOMI_ONE_SHADER / one-shader.txt: variant 0 for everything (tests).
    bool one_shader = getenv("TOMI_ONE_SHADER") != nullptr;
    if (PlatFile *f = plat_file_open("one-shader.txt")) { plat_file_close(f); one_shader = true; }
    const std::string fs_lite = lite ? "#define TT_LITE 1\n" : "";
    const char *vdefs[3] = {"", "#define TT_NO_DISCARD 1\n", "#define TT_NO_DISCARD 1\n#define TT_PLAIN 1\n"};
    // 3 - 5: 0 - 2 without the bone palette, for the draws not skinned (most of them: the Vita sent
    // the palette's 2 x 160 vectors with each). TOMI_SKIN_IN_ALL / skin-in-all.txt: 0 - 2 for all.
    bool skin_in_all = getenv("TOMI_SKIN_IN_ALL") != nullptr;
    if (PlatFile *f = plat_file_open("skin-in-all.txt")) { plat_file_close(f); skin_in_all = true; }
    // 6 - 8: 0 - 2 with a palette of small_bones_ (16), for the meshes of few bones - the sails,
    // cannons, flag, waves, Elaine's rope (3 - 11). TOMI_ONE_PALETTE / one-palette.txt: 0 - 2 for those.
    bool one_palette = getenv("TOMI_ONE_PALETTE") != nullptr;
    if (PlatFile *f = plat_file_open("one-palette.txt")) { plat_file_close(f); one_palette = true; }
    // 9: the plain one with the cutout's discard, not skinned (the Vita's lite only): cutouts without
    // a lightmap - the start screen's seven full-screen tree layers and its background, all alpha
    // tested - ran the main shader's lightmap and depth-of-field work on every pixel (28 fps there,
    // the GPU ~35 ms a frame). TOMI_PLAIN_CUTOUT_OFF / plain-cutout-off.txt: the main one, as before.
    bool plain_cut_off = getenv("TOMI_PLAIN_CUTOUT_OFF") != nullptr;
    if (PlatFile *f = plat_file_open("plain-cutout-off.txt")) { plat_file_close(f); plain_cut_off = true; }
    for (int v = 0; v < 10; v++) {
        const int b = v % 3;   // its switches' variant
        if (v == 9) {
            variants_[9] = variants_[3];
            if (!lite || one_shader || plain_cut_off || skin_in_all) continue;
        } else if (v >= 6) {
            variants_[v] = variants_[b];
            if (one_palette || one_shader || small_bones_ >= skin_bones_) continue;
            if (b > 0 && variants_[b].id == variants_[b - 1].id) { variants_[v] = variants_[v - 1]; continue; }   // (as 0 - 2)
        } else if (v >= 3) {
            variants_[v] = variants_[b];
            if (skin_in_all || one_shader) continue;
            if (b > 0 && variants_[b].id == variants_[b - 1].id) { variants_[v] = variants_[v - 1]; continue; }   // (as 0 - 2)
        } else {
            variants_[v] = variants_[v > 0 ? v - 1 : 0];
            if (v > 0 && (one_shader || (v == 2 && !lite))) continue;   // (the same program as the one before)
        }
        const std::string vs = (v >= 6 && v < 9 ? defs_small : defs) + ((v >= 3 && v < 6) || v == 9 ? "#define TT_NO_SKIN 1\n" : "") + kVS,
                          fs = fs_lite + (v == 9 ? std::string("#define TT_PLAIN 1\n") : std::string(vdefs[b])) + kFS;
        const char *names[10] = {"scene renderer", "scene renderer (no cutout)", "scene renderer (plain)",
                                "scene renderer (not skinned)", "scene renderer (no cutout, not skinned)", "scene renderer (plain, not skinned)",
                                "scene renderer (small palette)", "scene renderer (no cutout, small palette)", "scene renderer (plain, small palette)",
                                "scene renderer (plain cutout, not skinned)"};
        if (init_tick) init_tick();
        variants_[v].id = gl_api_program(vs.c_str(), fs.c_str(), attribs, names[v]);
        if (!variants_[v].id) {
            if (v == 0) return false;
            variants_[v] = v == 9 ? variants_[3] : variants_[v >= 3 ? b : v - 1];
            continue;
        }
        int i = 0;
#define TT_QUERY(n) variants_[v].loc[i++] = glGetUniformLocation(variants_[v].id, "u_" #n);
        TT_UNIFORMS(TT_QUERY)
#undef TT_QUERY
    }
    prog_ = variants_[0].id;
    {   // the direct sceGxm path's step 1 (render/gxm_direct.h): what vitaGL compiled, logged once
        static const char *const unames[] = {
#define TT_NAME(n) "u_" #n,
            TT_UNIFORMS(TT_NAME)
#undef TT_NAME
        };
        if (gxd::available()) {
            const std::vector<std::string> names(std::begin(unames), std::end(unames));
            std::vector<unsigned> seen;
            for (int v = 0; v < 10; v++) {
                const unsigned id = variants_[v].id;
                if (!id || std::find(seen.begin(), seen.end(), id) != seen.end()) continue;
                seen.push_back(id);
                gxd::ProgInfo info;
                gxd::read_program(id, names, 8, info);
                plat_log(PLAT_LOG_INFO, "direct gxm: variant %d: %s", v, gxd::describe(info).c_str());
            }
        }
    }
    if (init_tick) init_tick();
    init_text();
    use_variant(0);
    gpu_skin_ = !getenv("TOMI_CPU_SKIN") && !cpu_skin_file && u_skin_ >= 0 && u_bq_ >= 0 && u_bt_ >= 0;
    plat_log(PLAT_LOG_INFO, "skinning: %s, palette %d bones (gpu-bones.txt / cpu-skin.txt), shader %s",
             gpu_skin_ ? "GPU" : "CPU", skin_bones_, lite ? "lite" : "full");
    std::vector<uint8_t> px(16 * 16 * 4, 255);
    white_ = gfx_gl_texture_rgba(16, 16, px.data());
    return true;
}

// whether a model's parts are ever drawn with their shine (draw_scene, spec_on): on the Vita the
// characters' only, unless spec-all.txt
// whether the shaders show the parts' relief (the bump map). The Vita's light a part at its corners only (TT_LITE), so its relief pictures
// were loaded (at the docks 56 of 406 pictures, 15 of 82 MB) and bound for each draw for nothing. relief-loaded.txt / TOMI_RELIEF_LOADED=1: still
bool g_relief = true;

static bool shine_used(const MeshData &d) {
#ifdef __vita__
    static const bool all = data_switch("spec-all.txt");
    return all || !d.bones.empty();
#else
    (void)d;
    return true;
#endif
}

// relief on lit parts without a light map too, as the PC game has it (the iron barrels of Roe Island); where the shaders show relief.
// TOMI_RELIEF_LM_ONLY=1: on parts with a light map only, as before
static bool relief_all() {
    static const bool only = getenv("TOMI_RELIEF_LM_ONLY") != nullptr;
    return g_relief && !only && meta_pc_layouts();
}

// two parts of a model that only their triangles tell apart
static bool parts_alike(const MeshData::Set &a, const MeshData::Set &b) {
    return a.alpha_mode == b.alpha_mode && a.double_sided == b.double_sided && a.screen_uv == b.screen_uv && a.screen_zoom == b.screen_zoom && a.vertex_alpha == b.vertex_alpha && a.self_lit == b.self_lit &&
           a.lighting_group == b.lighting_group && a.diffuse_crc == b.diffuse_crc && a.rigid_bone == b.rigid_bone && a.own_ambient_key == b.own_ambient_key &&
           a.reflectivity == b.reflectivity && a.eccentricity == b.eccentricity && a.spec_on_alpha == b.spec_on_alpha && a.spec_strength == b.spec_strength &&
           a.bump_height == b.bump_height && a.glow == b.glow && memcmp(a.spec_color, b.spec_color, sizeof a.spec_color) == 0 &&
           memcmp(&a.own_ambient, &b.own_ambient, sizeof a.own_ambient) == 0 && memcmp(&a.local, &b.local, sizeof a.local) == 0 && a.diffuse == b.diffuse &&
           a.lightmap == b.lightmap && a.bump == b.bump && a.env == b.env && a.spec_map == b.spec_map;
}

// Parts alike get their triangles one behind the other in the list, so that the drawing can hand over a run of them as one (draw_scene):
// a character's body is in many parts, one for each group of bones the original could pose at once
static void group_parts(MeshData &d) {
    const size_t n = d.sets.size();
    bool any = false;
    for (size_t i = 0; i < n; i++) {
        d.sets[i].alike = (int)i;
        for (size_t j = 0; j < i; j++)
            if (d.sets[j].alike == (int)j && parts_alike(d.sets[j], d.sets[i])) { d.sets[i].alike = (int)j; any = true; break; }
    }
    if (!any) return;
    std::vector<std::pair<int, int>> used;
    for (const auto &set : d.sets) if (set.count > 0) used.push_back({set.start, set.start + set.count});
    std::sort(used.begin(), used.end());
    bool shared = !used.empty() && (used.front().first < 0 || (size_t)used.back().second > d.indices.size());
    for (size_t k = 1; k < used.size(); k++) shared = shared || used[k].first < used[k - 1].second;
    if (shared) {   // (two parts with triangles in common: they stay as they are)
        for (size_t i = 0; i < n; i++) d.sets[i].alike = (int)i;
        return;
    }
    std::vector<uint32_t> list;
    list.reserve(d.indices.size());
    for (size_t i = 0; i < n; i++) {
        if (d.sets[i].alike != (int)i) continue;
        for (size_t j = i; j < n; j++) {
            MeshData::Set &set = d.sets[j];
            if (set.alike != (int)i) continue;
            const int at = (int)list.size();
            list.insert(list.end(), d.indices.begin() + set.start, d.indices.begin() + set.start + set.count);
            set.start = at;
        }
    }
    d.indices.swap(list);
}

// what the drawing wants of every model (any thread)
static void ready_mesh(MeshData &d) {
    if (d.uv2.empty()) d.uv2.assign((size_t)d.nverts * 2, 0.0f);
    if (d.alpha.empty()) d.alpha.assign((size_t)d.nverts, 1.0f);
    if (d.tangent.size() != (size_t)d.nverts * 3) {   // none: (1, 0, 0) - only bump-mapped parts use it
        d.tangent.assign((size_t)d.nverts * 3, 0.0f);
        for (int i = 0; i < d.nverts; i++) d.tangent[(size_t)i * 3] = 1.0f;
    }
    // each part's vertex range from its own indices (the file's mMin / mMaxVertIndex not trusted):
    // the Vita's draws pass it (glDrawRangeElements), so vitaGL need not scan every index of every
    // draw for the highest one
    for (auto &set : d.sets) {
        int lo = d.nverts, hi = 0;
        for (int k = set.start; k < set.start + set.count && k < (int)d.indices.size(); k++) {
            const int v = (int)d.indices[(size_t)k];
            lo = v < lo ? v : lo;
            hi = v > hi ? v : hi;
        }
        set.min_vert = lo <= hi ? lo : 0;
        set.max_vert = hi;
        if (shine_used(d) && (!set.spec_map.empty() || set.spec_color[0] > 0 || set.spec_color[1] > 0 || set.spec_color[2] > 0))
            specular_fit(set.eccentricity);   // (kept for the drawing)
    }
    group_parts(d);
}

Renderer::GpuMesh *Renderer::mesh(const std::string &name) {
    std::string key = lower(name);
    auto it = meshes_.find(key);
    if (it != meshes_.end()) {
        if (!it->second->ok) return nullptr;
        if (!it->second->seq) it->second->seq = ++mesh_seq_;   // (loaded ahead)
        return it->second.get();
    }
    auto m = std::make_unique<GpuMesh>();
    m->seq = ++mesh_seq_;
    if (static const bool ll = getenv("TOMI_LATE_LOAD_LOG") != nullptr; ll)   // debug: loads after a frame's start
        plat_log(PLAT_LOG_INFO, "load mesh %s%s", key.c_str(), in_picture_ ? " (in the picture)" : "");
    m->ok = load_mesh(w_.resources(), key, m->data);
    if (m->ok) ready_mesh(m->data);
    return add_mesh(key, std::move(m));
}

Renderer::GpuMesh *Renderer::add_mesh(const std::string &key, std::unique_ptr<GpuMesh> m) {
    if (m->ok) {
        MeshData &d = m->data;
        glGenBuffers(1, m->vbo + 7);
        glBindBuffer(GL_ARRAY_BUFFER, m->vbo[7]);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(d.tangent.size() * sizeof(float)), d.tangent.data(), GL_STATIC_DRAW);
        glGenBuffers(5, m->vbo);
        const std::vector<float> *arrays[5] = {&d.pos, &d.normal, &d.uv, &d.uv2, &d.alpha};
        for (int k = 0; k < 5; k++) {
            glBindBuffer(GL_ARRAY_BUFFER, m->vbo[k]);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(arrays[k]->size() * sizeof(float)), arrays[k]->data(),
                         d.skinned && k < 2 ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
        }
        // skinned: mesh bone index and weight per vertex (3 each; no bone: index 0, weight 0)
        m->gpu_skin = d.skinned && gpu_skin_ && d.bones.size() <= (size_t)skin_bones_;
        if (d.skinned && !m->gpu_skin)
            plat_log(PLAT_LOG_INFO, "skinned on the CPU: %s (%zu bones)", key.c_str(), d.bones.size());
        if (d.skinned) {
            std::vector<float> bi((size_t)d.nverts * 3, 0.0f), bw((size_t)d.nverts * 3, 0.0f);
            for (size_t k = 0; k < bi.size() && k < d.vbones.size(); k++)
                if (d.vbones[k] >= 0 && k < d.vweights.size()) { bi[k] = (float)d.vbones[k]; bw[k] = d.vweights[k]; }
            glGenBuffers(2, m->vbo + 5);
            glBindBuffer(GL_ARRAY_BUFFER, m->vbo[5]);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(bi.size() * sizeof(float)), bi.data(), GL_STATIC_DRAW);
            glBindBuffer(GL_ARRAY_BUFFER, m->vbo[6]);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(bw.size() * sizeof(float)), bw.data(), GL_STATIC_DRAW);
        }
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        std::vector<uint16_t> idx(d.indices.size());
        for (size_t k = 0; k < idx.size(); k++) idx[k] = (uint16_t)std::min<uint32_t>(d.indices[k], 65535);
        glGenBuffers(1, &m->ibo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m->ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx.size() * 2), idx.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    }
    GpuMesh *raw = m->ok ? m.get() : nullptr;
    meshes_[key] = std::move(m);
    return raw;
}

// The drawing's GPU work starts after its lists (gl_begin), and the wait for the last frame's GPU
// work runs before any texture or mesh upload (on the Vita uploads are GPU transfers: made while the
// GPU still drew the last frame they came out wrong - r34). early-sync.txt in the data folder (or
// TOMI_EARLY_ORDER): the GPU work at the scene's start and no upload wait, as before 2026-12-15.
static bool data_switch(const char *name) {
    PlatFile *f = plat_file_open(name);
    if (f) plat_file_close(f);
    if (f) plat_log(PLAT_LOG_INFO, "%s: on", name);
    return f != nullptr;
}
static bool early_order() {
    static const bool v = data_switch("early-sync.txt") || getenv("TOMI_EARLY_ORDER");
    return v;
}
bool Renderer::split_order() { return !early_order(); }
static bool upload_wait() { return !early_order(); }

const Renderer::GpuTexture *Renderer::texture(const std::string &name) {
    if (name.empty()) return nullptr;
    std::string key = lower(name);
    auto it = textures_.find(key);
    if (it != textures_.end()) {
        if (!it->second.id) return nullptr;
        if (!it->second.seq) it->second.seq = ++texture_seq_;   // (loaded ahead)
        return &it->second;
    }
    if (upload_wait()) run_gpu_wait();
    if (static const bool ll = getenv("TOMI_LATE_LOAD_LOG") != nullptr; ll)   // debug
        plat_log(PLAT_LOG_INFO, "load texture %s%s", key.c_str(), in_picture_ ? " (in the picture)" : "");
    TextureImage img;
    bool pvrtc = gfx_gl_has_pvrtc() != 0;
    const bool read = load_texture(w_.resources(), key, img, pvrtc);
    const unsigned seq = ++texture_seq_;
    const GpuTexture *t = add_texture(key, read ? &img : nullptr);
    if (t) textures_[key].seq = seq;
    return t;
}

const Renderer::GpuTexture *Renderer::add_texture(const std::string &key, TextureImage *read) {
    GpuTexture t;
    if (read) {
        TextureImage &img = *read;
        std::vector<const uint8_t *> lv;
        std::vector<int> sizes;
        for (auto &l : img.levels) { lv.push_back(l.data()); sizes.push_back((int)l.size()); }
        if (img.format == TextureImage::RGBA8)
            t.id = gfx_gl_texture_mips(img.width, img.height, (int)lv.size(), lv.data());
        else if (img.format == TextureImage::DXT1 || img.format == TextureImage::DXT3 || img.format == TextureImage::DXT5)
            t.id = gfx_gl_texture_dxt(img.width, img.height,
                                      img.format == TextureImage::DXT1 ? 1 : img.format == TextureImage::DXT3 ? 3 : 5,
                                      (int)lv.size(), lv.data(), sizes.data());
        else
            t.id = gfx_gl_texture_pvrtc(img.width, img.height, img.format == TextureImage::PVRTC2 ? 2 : 4,
                                        (int)lv.size(), lv.data(), sizes.data());
        // a DXT picture the upload left out (on the Vita: a side under 16 pixels, see gfx_gl_texture_dxt):
        // decoded to RGBA, which is enlarged there
        if (!t.id && (img.format == TextureImage::DXT1 || img.format == TextureImage::DXT3 || img.format == TextureImage::DXT5)) {
            std::vector<std::vector<uint8_t>> rgba(img.levels.size());
            std::vector<const uint8_t *> rl;
            for (size_t k = 0; k < img.levels.size() && texture_level_rgba(img, k, rgba[k]); k++) rl.push_back(rgba[k].data());
            if (!rl.empty()) t.id = gfx_gl_texture_mips(img.width, img.height, (int)rl.size(), rl.data());
        }
        t.alpha = img.exact_alpha_mode != 0;
        // the picture's own wrap (mSamplerState): clamped where it says 0 - the end cut-scene's "Tales
        // of" banner slides in by its texture offset (keys to -1.4 in U); repeated, the parchment
        // filled the screen (TOMI_WRAP_ALL=1: everything repeated, as before)
        static const bool wrap_all = getenv("TOMI_WRAP_ALL") != nullptr;
        if (t.id && img.sampler_state >= 0 && !wrap_all && ((img.sampler_state & 0xf) == 0 || ((img.sampler_state >> 4) & 0xf) == 0)) {
            glBindTexture(GL_TEXTURE_2D, t.id);
            if ((img.sampler_state & 0xf) == 0) glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F /* GL_CLAMP_TO_EDGE */);
            if (((img.sampler_state >> 4) & 0xf) == 0) glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
            // (left bound, as the upload leaves it)
        }
    }
    if (!t.id) {
        stats_.missing_textures++;
        plat_log(PLAT_LOG_WARN, "texture missing: %s", key.c_str());   // (once: the result is kept)
    }
    textures_[key] = t;
    return t.id ? &textures_[key] : nullptr;
}

static bool upload_wait();

const PropertySetKey *Renderer::akey(Agent *a, AgentKey which) {
    if (!a->props) return nullptr;
    static_assert(sizeof kDrawKeys / sizeof kDrawKeys[0] == kAgentKeyCount);
    AgentKeys &c = agent_keys_[a];
    if (!c.mark.same(a->props, w_.props())) {
        g_akey_rebuild++;
        for (int i = 0; i < kAgentKeyCount; i++) c.k[i] = key(w_, a, kDrawKeys[i]);
    }
    return c.k[which];
}

const std::vector<Renderer::GpuMesh *> &Renderer::agent_gpu_meshes(Agent *a) {
    const PropertySetKey *k1 = akey(a, kMesh), *k2 = akey(a, kMeshList);
    MeshListCache &c = mesh_lists_[a];
    bool same = c.k1 == k1 && c.k2 == k2;
    if (same) {   // the same keys: the same names still? (a key's value can change in place)
        size_t n = 0;
        if (k1 && !k1->value.s.empty()) same = n < c.names.size() && c.names[n++] == k1->value.s;
        if (same && k2)
            for (const auto &it : k2->value.items)
                if (!it.s.empty() && !(n < c.names.size() && c.names[n++] == it.s)) { same = false; break; }
        same = same && n == c.names.size();
    }
    if (!same && upload_wait()) run_gpu_wait();   // (test switch: see texture())
    if (!same) {
        c.k1 = k1;
        c.k2 = k2;
        c.names = agent_meshes(a);
        c.meshes.clear();
        for (const auto &nm : c.names)
            if (GpuMesh *m = mesh(nm)) c.meshes.push_back(m);
    }
    return c.meshes;
}

std::vector<std::string> Renderer::agent_meshes(Agent *a) {
    std::vector<std::string> out;
    if (const PropertySetKey *k = key(w_, a, "D3D Mesh"))
        if (!k->value.s.empty()) out.push_back(k->value.s);
    if (const PropertySetKey *k = key(w_, a, "D3D Mesh List"))
        for (const auto &it : k->value.items)
            if (!it.s.empty()) out.push_back(it.s);
    return out;
}

// The animation that poses an agent: the newest playing chore with an animation resource for it
// (per chore, (agent name, .anm file) for every animation resource of its ChoreAgents: mResources
// -> ChoreResource mhObject), at the controller's time; else its idle animation. (The original
// blends every playing animation by contribution and priority; one is enough for a picture.)
// Linear blend skinning on the CPU: a vertex = sum of weight x (bone now) . (bone at rest)^-1 of
// the bind position, the bones in the agent's frame; rest = the skeleton's mLocalPos / mLocalQuat
// chain (Skeleton::ComputeRestTransforms), now = anim/pose.h with the agent's animation.
void Renderer::skin(GpuMesh &m, Agent *a, std::vector<float> *palette) {
    ProfileScope prof("skinning");   // (animation mixing included; also timed alone)
    MeshData &d = m.data;
    const PropertySetKey *sk = akey(a, kSkeleton);
    uint64_t tsk = profile_now_us();
    const SkeletonData *skel = agent_skeleton(a);
    profile_add("pose skeleton", profile_now_us() - tsk);
    if (!m.gpu_skin) {
        m.skin_pos = d.pos;
        m.skin_nrm = d.normal;
    }
    if (skel) {
        size_t nb = skel->bones.size();
        // the rest pose: once per skeleton (it never changes)
        std::vector<Transform> &rest = rest_poses_[skel];
        if (rest.size() != nb) {
            rest.assign(nb, Transform{});
            for (size_t i = 0; i < nb; i++) {
                const auto &b = skel->bones[i];
                Transform l{b.local_rot, b.local_pos};
                rest[i] = b.parent >= 0 && (size_t)b.parent < i ? bone_chain(l, rest[(size_t)b.parent]) : l;
            }
        }
        // the pose: once per agent and skeleton per drawn frame (an agent's meshes share it)
        auto pk = std::make_pair(a, skel);
        auto pit = poses_.find(pk);
        static const bool dbg_any = getenv("TOMI_LAYERS") != nullptr;
        // (only for palettes in palettes_ - bone_pose poses a parent with a palette of its own, now)
        const bool in_list = palette && !palettes_.empty() && palette >= palettes_.data() && palette < palettes_.data() + palettes_.size();
        const bool defer = m.gpu_skin && in_list && jobs_on() && !dbg_any;
        if (pit != poses_.end() && !defer)   // a pose still waiting for its job, needed now (CPU skinning)
            for (auto &j : g_pose_jobs)
                if (j.out == &pit->second) finish_pose(j);
        if (pit == poses_.end()) {
        std::vector<Transform> now;
        // the animation layers (anim/mixer.h): 0 the walk animator's idle (its chore looping on
        // the game clock), 1 its forward walk at the walk's own clock, weighted by the walk's
        // contribution (WalkAnimator::Update), 2.. every playing chore that has the agent, by its
        // controller's time and contribution, in the order they were started
        std::vector<AnimLayer> layers;
        std::string agent = lower(a->name);
        // where ended animations left it: for the bones that nothing plays on now (all that plays is taken from held_at below)
        const HeldPose *held = a->held_pose && a->held_pose->skel == skel ? a->held_pose.get() : nullptr;
        std::vector<char> held_at;
        if (held) held_at = held->on;
        auto plays = [&](const BoneSet &b) { for (size_t i = 0; i < held_at.size() && i < b->size(); i++) if ((*b)[i]) held_at[i] = 0; };
        auto add_source = [&](const char *key_name, float t, float scale, int group) {
            const PropertySetKey *k = key(w_, a, key_name);
            if (!k) return;
            const MetaValue *ma = k->value.member("mhAnim"), *mc = k->value.member("mhChore");
            if (mc && !mc->s.empty()) {
                if (const ChoreAnims *ca = load_chore_anims(w_.resources(), mc->s)) {
                    float tt = ca->length > 0 ? std::fmod(t, ca->length) : t;
                    chore_layers(w_.resources(), *ca, agent, tt, scale, group, layers, true);   // (looping: fmod above)
                    chore_layers(w_.resources(), *ca, "default", tt, scale, group, layers, true);   // (the chore's "default" agent: this one)
                    if (held) { plays(chore_bones(*skel, *ca, agent)); plays(chore_bones(*skel, *ca, "default")); }
                }
            } else if (ma && !ma->s.empty()) {
                // a bare animation (no chore around it): WalkAnimator::SetForwardAnimation 0x274228 plays
                // it on its own controller (AnimationManager::ApplyAnimation), above the idle's - so it
                // must not lose to the idle's resources here: running on the deck sets "Walk Animation -
                // Forward" to "Player - Run Anim", the bare sk20_move_guybrushwalkdeterminedship.anm, and
                // at priority 0 the idle's weight shift (2) kept the legs still while he moved ("glides",
                // on the Vita). The forward one above every idle resource - but under every chore:
                // its layers rank -3 (the mixer's base -30000), so +29000 puts it at -1000, over the
                // walk idles (-30000) and the style idles (-10000), under the chores (0 and up). It
                // was +100000, over the chores: when the end cut-scene moved Guybrush onto the
                // plank the walk animator's stride beat the cut-scene's floating pose (report: "guybrush
                // is walking instead of floating in the water"). TOMI_BARE_FORWARD_PRIO0=1: 0, as before.
                static const bool prio0 = getenv("TOMI_BARE_FORWARD_PRIO0") != nullptr;
                if (const AnimClip *c = load_clip(w_.resources(), ma->s)) {   // (looping, as the chore form)
                    layers.push_back({c, c->length > 0 ? std::fmod(t, c->length) : t, scale > 1 ? 1 : scale, group, 0});
                    if (group == 1 && !prio0) layers.back().base = 29000;
                    if (held) plays(clip_bones(*skel, *c));
                }
            }
        };
        uint64_t tl0 = profile_now_us();
        static const bool idle_game_clock = getenv("TOMI_IDLE_GAME_CLOCK") != nullptr;
        add_source("Walk Animation - Idle", idle_game_clock || a->idle_chore.empty() ? clock_ : a->idle_time, 1, 0);
        if (walks_) {
            auto it = walks_->find(a->name);
            if (it != walks_->end() && it->second.contribution > 0)
                add_source("Walk Animation - Forward", it->second.time, it->second.contribution, 1);
        }
        for (auto &l : layers) l.rank = -3;   // the walk animator's: under every chore (Controller::anim_rank)
        // the playing controllers that animate this agent, in their order (index built once per
        // drawn scene: build_agent_controllers)
        int group = 2;
        static const char *dbg_layers_early = getenv("TOMI_LAYERS");
        if (!agent_ctl_built_) build_agent_controllers();
        auto mine = agent_ctl_.find(agent);
        if (mine != agent_ctl_.end())
            for (const auto &e : mine->second) {
                const Controller *c = e.first;
                if (!e.second) {   // PlayAnimation on this agent
                    if (const AnimClip *clip = load_clip(w_.resources(), c->chore)) {
                        float t = clip->length > 0 && c->time > clip->length ? std::fmod(c->time, clip->length) : c->time;
                        layers.push_back({clip, t, c->contribution > 1 ? 1 : c->contribution, group++, 0});
                        layers.back().rank = c->anim_rank;   // (luaPlayAnimation: priority 0 unless given)
                        layers.back().base = c->mix_priority;
                        if (held) plays(clip_bones(*skel, *clip));
                    }
                } else {
                    if (dbg_layers_early && lower(dbg_layers_early) == agent)   // debug: which controller each group is
                        plat_log(PLAT_LOG_INFO, "group %d: %s (prio %d) t=%.2f", group, c->chore.c_str(), c->priority, c->time);
                    const size_t from = layers.size();
                    static const std::string as_default = "default";
                    chore_layers(w_.resources(), *e.second, e.on ? as_default : agent, c->time, c->contribution, group++, layers, c->looping || c->priority <= -1000000);   // (idle controllers loop)
                    // (an agent's own idle controller, World::idle_controllers: as the walk animator's)
                    const int rank = c->priority <= -1000000 ? -3 : c->anim_rank;
                    for (size_t li = from; li < layers.size(); li++) { layers[li].rank = rank; layers[li].base = c->mix_priority; }
                    if (held) plays(chore_bones(*skel, *e.second, e.on ? as_default : agent));
                }
            }
        // procedural look-ats of the playing chores (anim/lookat.h): the head turned towards the
        // target agent's look-at node, in this agent's frame
        std::vector<LookAtApply> looks;
        if (auto mine_look = agent_look_.find(agent); mine_look != agent_look_.end()) {
            Transform self{};
            bool have_self = false;
            {
                static const bool la_log = getenv("TOMI_LOOKAT_LOG") != nullptr;   // debug
                for (const AgentLook &e : mine_look->second) {
                    const Controller *c = e.ctl;
                    const ChoreLookAt &l = *e.path->look;
                    const bool idle = c->priority <= -1000000;
                    const float wgt = lookat_path_weight(*e.path, c->time, c->looping || (idle && !lookats_own_only())) * (c->contribution > 1 ? 1 : c->contribution);
                    // (as the mixer ranks the controllers' layers: under a talk's own the moods', its background's, the idle's)
                    const int rank = lookats_own_only() ? 0 : idle ? -3 : c->anim_rank;
                    const long long priority = mix_height(rank, c->mix_priority) + e.path->priority;
                    if (la_log) plat_log(PLAT_LOG_INFO, "lookat %s -> %s (%s) of %s%s%s t %.2f weight %.2f priority %lld", agent.c_str(), l.target.c_str(),
                                         l.target_node.c_str(), c->chore.c_str(), e.path->way.empty() ? "" : " > ", e.path->way.empty() ? "" : e.path->way.back()->anm.c_str(), c->time, wgt, priority);
                    if (wgt <= 0.001f) continue;
                    if (l.target.empty()) {   // look-ats off (anim/lookat.h LookAtApply::off)
                        const int hb = skel->index(l.host);
                        if (hb < 0) continue;
                        LookAtApply off;
                        off.bone = hb;
                        off.weight = wgt;
                        off.priority = priority;
                        off.off = true;
                        looks.push_back(off);
                        continue;
                    }
                    const Agent *t = w_.find_agent(l.target);
                    const int bone = skel->index(l.host);
                    if (!t || bone < 0) continue;
                    // the target agent's look-at node ("Look-at Target Node Name" / "Position", e.g.
                    // LookHere 1.5 m up), the offset in its frame; without it the agent's own node
                    Agent *ta = const_cast<Agent *>(t);
                    Transform tw = t->attach_node && t->parent == a ? Transform{} : placed(ta);
                    Vec3 at = l.offset;
                    if (!l.target_node.empty() && t->props) {
                        static const uint64_t k_name = crc64("Look-at Target Node Name"), k_pos = crc64("Look-at Target Node Position");
                        const PropertySet::Key *nm = t->props->find(k_name, w_.props());
                        const PropertySet::Key *np = t->props->find(k_pos, w_.props());
                        if (nm && np && lower(nm->value.s) == l.target_node && np->value.items.size() >= 3)
                            at = at + Vec3{(float)np->value.items[0].f, (float)np->value.items[1].f, (float)np->value.items[2].f};
                    }
                    if (!have_self) { self = placed(a); have_self = true; }
                    LookAtApply la;
                    la.bone = bone;
                    if (t->attach_node && t->parent == a) {
                        // hanging from this agent's own skeleton: a point on that bone of the pose being made
                        // (world_transform leaves the bone out)
                        la.target_bone = skel->index(t->attach_node);
                        la.target = t->local.trans + rotate(t->local.rot, at);
                    } else {
                        la.target = to_local(self, tw.trans + rotate(tw.rot, at));
                    }
                    la.weight = wgt;
                    la.priority = priority;
                    la.on_top = l.on_top;
                    if (!l.constraints.empty()) la.limits = l.constraints.front();
                    looks.push_back(la);
                }
            }
        }
        // lip sync (LipSync::UpdatePhonemes): each active mouth shape - a one-frame pose of the face
        // bones - at its contribution, in its own group above the chores, ordered by its priority
        if (lipsync_)
            if (const auto *mouths = lipsync_->entries(agent)) {
                int g = group++;
                for (const auto &e : *mouths)
                    if (e.contribution > 0.001f)
                        if (const AnimClip *clip = load_clip(w_.resources(), e.animation)) {
                            layers.push_back({clip, 0, e.contribution > 1 ? 1 : e.contribution, g, e.priority});
                            if (held) plays(clip_bones(*skel, *clip));
                        }
            }
        if (held && !memchr(held_at.data(), 1, held_at.size())) held = nullptr;   // (all of it plays)
        if (static const bool hl = getenv("TOMI_HELD_LOG") != nullptr; hl && held) {   // debug: who is drawn with bones left somewhere
            static std::map<std::string, std::pair<const void *, int>> said;
            int n = 0;
            float turn = 0, away = 0;
            for (size_t i = 0; i < held_at.size(); i++) {
                if (!held_at[i]) continue;
                n++;
                const auto &b = skel->bones[i];
                const Transform &l = held->local[i];
                turn = std::max(turn, 1 - std::fabs(l.rot.x * b.local_rot.x + l.rot.y * b.local_rot.y + l.rot.z * b.local_rot.z + l.rot.w * b.local_rot.w));
                const Vec3 d = l.trans - b.local_pos;
                away = std::max(away, std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z));
            }
            auto &s = said[agent];
            if (s.first != held || s.second != n)
                plat_log(PLAT_LOG_INFO, "drawn with held bones: %s, %d of %zu, up to %.1f degrees and %.3f away from their rest, %zu animations play", a->name.c_str(), n, held_at.size(),
                         2 * std::acos(turn > 1 ? 0.0f : 1 - turn) * 57.29578f, away, layers.size());
            s = {held, n};
        }
        // debug: TOMI_DROP_GROUP=n - that layer group (0 walk idle, 1 walk, 2.. controllers) left out
        if (static const char *dg = getenv("TOMI_DROP_GROUP"); dg)
            layers.erase(std::remove_if(layers.begin(), layers.end(), [&](const AnimLayer &l) { return l.group == atoi(dg); }),
                         layers.end());
        // debug: TOMI_DROP_LAYER=text - layers whose animation name contains it are left out
        if (static const char *drop = getenv("TOMI_DROP_LAYER"); drop)
            layers.erase(std::remove_if(layers.begin(), layers.end(),
                                        [&](const AnimLayer &l) { return l.clip->name.find(drop) != std::string::npos; }),
                         layers.end());
        static const char *dbg_layers = getenv("TOMI_LAYERS");   // (read once)
        if (const char *dbg = dbg_layers; dbg && lower(dbg) == agent) {
            {
                int mapped = 0;
                for (const auto &mb : d.bones) if (skel->index(mb) >= 0) mapped++;
                Transform wt = world_transform(a);
                plat_log(PLAT_LOG_INFO, "pose %s: skeleton %s (%zu bones), mesh %s: %zu bones, %d found in the skeleton; parent %s; at (%.2f %.2f %.2f)",
                         a->name.c_str(), sk->value.s.c_str(), skel->bones.size(), d.name.c_str(), d.bones.size(), mapped,
                         a->parent ? a->parent->name.c_str() : "-", wt.trans.x, wt.trans.y, wt.trans.z);
            }   // debug: the agent's layers
            for (const auto &c : w_.controllers())
                if (c->playing && !c->chore.empty())
                    plat_log(PLAT_LOG_INFO, "chore %s t=%.2f w=%.2f prio %d", c->chore.c_str(), c->time, c->contribution, c->priority);
            for (const auto &l : layers) {
                std::string inc;
                if (l.include)
                    for (const auto &g : *l.include) inc += " " + g.first + "=" + std::to_string(g.second).substr(0, 5);
                plat_log(PLAT_LOG_INFO, "layer %s: %s t=%.2f/%.2f w=%.2f group %d prio %d rank %d nest [%d %d %d]%s", a->name.c_str(),
                         l.clip->name.c_str(), l.time, l.clip->length, l.weight, l.group, l.priority + l.base, l.rank,
                         l.nest > 0 ? l.nest_prio[0] : 0, l.nest > 1 ? l.nest_prio[1] : 0, l.nest > 2 ? l.nest_prio[2] : 0,
                         inc.empty() ? "" : (" include" + inc).c_str());
            }
        }
        profile_add("pose layers", profile_now_us() - tl0);
        // no animation on the body (no layer with a track for the skeleton's root): the rest pose -
        // the T-pose - would show. Said once each time it starts, with the agent's chores.
        {
            int root = -1;
            for (size_t i = 0; i < skel->bones.size() && root < 0; i++)
                if (skel->bones[i].parent < 0) root = (int)i;
            bool body = false;
            for (const auto &l : layers)
                if (l.clip && l.weight > 0.01f && root >= 0 && l.clip->track(skel->bones[(size_t)root].name)) { body = true; break; }
            static std::map<std::string, bool> bare;   // (agent -> its body was bare last time)
            bool &was = bare[agent];
            if (!body && !was) {
                std::string ch;
                if (mine != agent_ctl_.end())
                    for (const auto &e : mine->second) ch += " " + e.first->chore + (e.first->playing ? "" : "(stopped)");
                const PropertySetKey *ik = key(w_, a, "Walk Animation - Idle");
                const MetaValue *ic = ik ? ik->value.member("mhChore") : nullptr;
                const MetaValue *ia = ik ? ik->value.member("mhAnim") : nullptr;
                plat_log(PLAT_LOG_INFO, "pose %s: no animation on the body (%zu layers; idle '%s%s'; chores:%s)", a->name.c_str(), layers.size(),
                         ic ? ic->s.c_str() : "", ia ? ia->s.c_str() : "", ch.c_str());
            }
            was = !body;
        }
        // (with a look-at alone it is turned all the same: the merfolk's weather vane on an idol or on the Voodoo Lady's hut has
        // no animation, only a chore that aims its arrow and its wheel - it stood as it was modelled and pointed the same way
        // everywhere (seen on the Vita, 2026-12-26). TOMI_LOOKAT_NEEDS_ANIM=1: as before)
        static const bool needs_anim = getenv("TOMI_LOOKAT_NEEDS_ANIM") != nullptr;
        if (layers.empty() && !held && (looks.empty() || needs_anim)) {
            now = rest;
            pit = poses_.emplace(pk, std::move(now)).first;
        } else if (defer) {   // mixed later, on the helper threads
            pit = poses_.emplace(pk, std::vector<Transform>()).first;
            g_pose_jobs.push_back({skel, std::move(layers), &pit->second, std::move(looks)});
            if (held) { g_pose_jobs.back().held = held; g_pose_jobs.back().held_at = std::move(held_at); }
        } else {
            { ProfileScope p("anim mix"); mix(*skel, layers, now, held, &held_at); }
            if (!looks.empty()) apply_lookats(*skel, looks, now);
            pit = poses_.emplace(pk, std::move(now)).first;
        }
        }
        const std::vector<Transform> &now = pit->second;
        if (static const char *dl = getenv("TOMI_LAYERS"); dl && lower(dl) == lower(a->name)) {   // debug: bind vs posed bounds (agent space)
            std::vector<int> bm(d.bones.size(), -1);
            for (size_t k = 0; k < d.bones.size(); k++) bm[k] = skel->index(d.bones[k]);
            Vec3 b0{1e9f, 1e9f, 1e9f}, b1{-1e9f, -1e9f, -1e9f}, p0 = b0, p1 = b1;
            for (int v = 0; v < d.nverts; v++) {
                Vec3 p{d.pos[(size_t)v * 3], d.pos[(size_t)v * 3 + 1], d.pos[(size_t)v * 3 + 2]};
                Vec3 sp{0, 0, 0};
                float ws = 0;
                for (int j = 0; j < 3; j++) {
                    int mb = d.vbones[(size_t)v * 3 + j];
                    float wt = d.vweights[(size_t)v * 3 + j];
                    if (mb < 0 || wt == 0 || bm[(size_t)mb] < 0) continue;
                    size_t b = (size_t)bm[(size_t)mb];
                    sp = sp + apply(now[b], to_local(rest[b], p)) * wt;
                    ws += wt;
                }
                if (ws > 0) sp = sp * (1 / ws);
                b0 = {std::min(b0.x, p.x), std::min(b0.y, p.y), std::min(b0.z, p.z)};
                b1 = {std::max(b1.x, p.x), std::max(b1.y, p.y), std::max(b1.z, p.z)};
                p0 = {std::min(p0.x, sp.x), std::min(p0.y, sp.y), std::min(p0.z, sp.z)};
                p1 = {std::max(p1.x, sp.x), std::max(p1.y, sp.y), std::max(p1.z, sp.z)};
            }
            plat_log(PLAT_LOG_INFO, "pose %s bounds: bind (%.2f %.2f %.2f)-(%.2f %.2f %.2f), posed (%.2f %.2f %.2f)-(%.2f %.2f %.2f)",
                     a->name.c_str(), b0.x, b0.y, b0.z, b1.x, b1.y, b1.z, p0.x, p0.y, p0.z, p1.x, p1.y, p1.z);
            for (size_t i = 0; i < skel->bones.size() && i < 8; i++)
                plat_log(PLAT_LOG_INFO, "  bone %zu (parent %d): rest (%.3f %.3f %.3f) now (%.3f %.3f %.3f)", i, skel->bones[i].parent,
                         rest[i].trans.x, rest[i].trans.y, rest[i].trans.z, now[i].trans.x, now[i].trans.y, now[i].trans.z);
        }
        // per mesh bone: the skeleton bone's (now, rest)
        // (made once per mesh and skeleton: it was a search of the skeleton for every mesh bone, for
        // every skinned mesh every frame, on the GPU path too where only the palette uses it)
        const std::vector<int> &map = bone_map(d, *skel);
        if (pose_check_on())
            for (int b : map) if (b >= 0) pose_check_bones_[skel].insert(b);
        if (m.gpu_skin && palette) {
            if (defer) {   // filled after the pose jobs (sized now: an empty palette means "none")
                palette->assign((size_t)skin_bones_ * 8, 0.0f);
                g_pal_jobs.push_back({&d.bones, skel, &now, &rest, (size_t)(palette - palettes_.data()), skin_bones_, &map});
                return;
            }
            ProfileScope pp("pose palette");
            fill_palette(d.bones, *skel, now, rest, *palette, skin_bones_, &map);
            return;
        }
        for (int v = 0; v < d.nverts; v++) {
            Vec3 p{d.pos[(size_t)v * 3], d.pos[(size_t)v * 3 + 1], d.pos[(size_t)v * 3 + 2]};
            Vec3 n{d.normal[(size_t)v * 3], d.normal[(size_t)v * 3 + 1], d.normal[(size_t)v * 3 + 2]};
            Vec3 sp, sn;
            float wsum = 0;
            for (int j = 0; j < 3; j++) {
                int mb = d.vbones[(size_t)v * 3 + j];
                float wt = d.vweights[(size_t)v * 3 + j];
                if (mb < 0 || wt == 0 || map[(size_t)mb] < 0) continue;
                size_t b = (size_t)map[(size_t)mb];
                Vec3 q = apply(now[b], to_local(rest[b], p));
                Vec3 qn = rotate(now[b].rot, unrotate(rest[b].rot, n));
                sp = sp + q * wt;
                sn = sn + qn * wt;
                wsum += wt;
            }
            if (wsum > 0) {
                sp = sp * (1 / wsum);
                m.skin_pos[(size_t)v * 3] = sp.x; m.skin_pos[(size_t)v * 3 + 1] = sp.y; m.skin_pos[(size_t)v * 3 + 2] = sp.z;
                m.skin_nrm[(size_t)v * 3] = sn.x; m.skin_nrm[(size_t)v * 3 + 1] = sn.y; m.skin_nrm[(size_t)v * 3 + 2] = sn.z;
            }
        }
    }
    if (m.gpu_skin) return;
    // (while a scene is being prepared: uploaded when its GPU work starts - gl_begin; the last
    // skinning of a mesh before it is what the draws see, as before)
    if (prep_phase_) {
        if (std::find(skin_uploads_.begin(), skin_uploads_.end(), &m) == skin_uploads_.end()) skin_uploads_.push_back(&m);
        return;
    }
    upload_skinned(m);
}

// The bones that things hang on, where they stand in this picture: kept with those things, for the scripts
// (Agent::bone_at). The poses are all made by now.
void Renderer::note_bones(Scene &s) {
    if (poses_.empty()) return;
    for (const auto &ap : s.agents) {
        Agent *a = ap.get();
        if (!a->attach_node || !a->parent) continue;
        const auto it = poses_.lower_bound(std::make_pair(a->parent, (const SkeletonData *)nullptr));
        if (it == poses_.end() || it->first.first != a->parent) continue;
        const int b = it->first.second->index(a->attach_node);
        if (b < 0 || (size_t)b >= it->second.size()) continue;
        a->bone_at = it->second[(size_t)b];
        a->bone_node = a->attach_node;
        a->bone_parent = a->parent;
    }
}

void Renderer::upload_skinned(GpuMesh &m) {
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo[0]);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(m.skin_pos.size() * sizeof(float)), m.skin_pos.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo[1]);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(m.skin_nrm.size() * sizeof(float)), m.skin_nrm.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void Renderer::run_gpu_wait() {
    if (!gpu_wait_) return;
    std::function<void()> f = std::move(gpu_wait_);
    gpu_wait_ = nullptr;
    f();
}

// per agent (lower case): the playing controllers that animate it, in controller order - a
// PlayAnimation on it (chore null) or a chore with resources for it (ChoreAnims::by_agent)
bool Renderer::bone_pose(Agent *parent, uint64_t node, Transform &out) {
    const SkeletonData *skel = agent_skeleton(parent);
    if (!skel) return false;
    int bi = skel->index(node);
    if (bi < 0) return false;
    static const bool no_memo = getenv("TOMI_NO_PLACED_MEMO") != nullptr;   // (as before, to compare)
    if (!no_memo) {
        auto pm = parent_pose_memo_.find(parent);
        if (pm != parent_pose_memo_.end()) {
            if (!pm->second || (size_t)bi >= pm->second->size()) return false;
            out = (*pm->second)[(size_t)bi];
            return true;
        }
    }
    auto it = poses_.find(std::make_pair(parent, skel));
    if (it != poses_.end())   // posed, but its mixing still waiting for the jobs: done here, now
        for (auto &j : g_pose_jobs)
            if (j.out == &it->second) finish_pose(j);
    if (it == poses_.end()) {   // the parent not posed yet this draw: pose it (cached for its own meshes)
        for (GpuMesh *m : agent_gpu_meshes(parent)) {
            if (!m->data.skinned) continue;
            std::vector<float> pal;
            skin(*m, parent, &pal);
            break;
        }
        it = poses_.find(std::make_pair(parent, skel));
        if (!no_memo) parent_pose_memo_[parent] = it != poses_.end() ? &it->second : nullptr;
        if (it == poses_.end() || (size_t)bi >= it->second.size()) return false;
    } else if (!no_memo) {
        parent_pose_memo_[parent] = &it->second;   // (its job finished above)
    }
    if ((size_t)bi >= it->second.size()) return false;
    out = it->second[(size_t)bi];
    return true;
}

Transform Renderer::placed(Agent *a, int depth) {
    if (!a->parent || depth > 16) return a->local;
    static const bool no_memo = getenv("TOMI_NO_PLACED_MEMO") != nullptr;   // (as before, to compare)
    if (!no_memo) {
        auto it = placed_memo_.find(a);
        if (it != placed_memo_.end()) return it->second;
    }
    Transform r;
    Transform bt;
    if (a->attach_node && bone_pose(a->parent, a->attach_node, bt)) r = (a->local * bt) * placed(a->parent, depth + 1);
    else r = a->local * placed(a->parent, depth + 1);
    if (!no_memo) placed_memo_[a] = r;
    return r;
}

const std::vector<int> &Renderer::bone_map(const MeshData &d, const SkeletonData &skel) {
    std::vector<int> &m = bone_maps_[std::make_pair(&d, &skel)];
    if (m.size() != d.bones.size()) {
        m.assign(d.bones.size(), -1);
        for (size_t k = 0; k < d.bones.size(); k++) m[k] = skel.index(d.bones[k]);
    }
    return m;
}

const SkeletonData *Renderer::agent_skeleton(Agent *a) {
    auto it = skel_memo_.find(a);
    if (it != skel_memo_.end()) return it->second;
    const PropertySetKey *sk = akey(a, kSkeleton);
    const SkeletonData *skel = sk && !sk->value.s.empty() ? load_skeleton(w_.resources(), sk->value.s) : nullptr;
    skel_memo_[a] = skel;
    return skel;
}

bool Renderer::bone_delta(Agent *a, uint64_t node, Transform &out) {
    const SkeletonData *skel = agent_skeleton(a);
    if (!skel) return false;
    const int bi = skel->index(node);
    Transform now;
    if (bi < 0 || !bone_pose(a, node, now)) return false;
    // the bone's rest place in the agent's frame: its chain of rest transforms
    std::vector<int> chain;
    for (int b = bi; b >= 0 && chain.size() < 256; b = skel->bones[(size_t)b].parent) chain.push_back(b);
    Transform rest{};
    for (size_t k = chain.size(); k-- > 0;) {
        const SkeletonData::Bone &b = skel->bones[(size_t)chain[k]];
        const Transform l{b.local_rot, b.local_pos};
        rest = k + 1 == chain.size() ? l : bone_chain(l, rest);
    }
    // a point p of the bind pose: rest^-1 then now
    const Transform inv{conj(rest.rot), unrotate(rest.rot, Vec3{0, 0, 0} - rest.trans)};
    out = bone_chain(inv, now);
    return true;
}

bool Renderer::bone_world(Agent *a, uint64_t node, Vec3 &out) {
    Transform b;
    if (!a || !bone_pose(a, node, b)) return false;
    Transform w = placed(a);
    out = rotate(w.rot, b.trans) + w.trans;
    return true;
}

// The scene's lights (module_light.prop agents): on / off, type (0 directional, 1 point, 2 ambient),
// colour x intensity x dimmer, world position, distances, wrap-around, light groups (CRCs)
void Renderer::gather_lights(Scene &s) {
    ProfileScope prof("gather lights");
    // the scene's light agents and their keys: found again only when agents come or go or the
    // property sets' structure changes (it was every agent's has_parent - a string made for each -
    // and ten key look-ups per light, every frame). TOMI_LIGHT_KEYS_EVERY_FRAME=1: as before.
    SceneLights &sl_cache = scene_lights_[&s];
    const bool other = lights_of_ != &sl_cache;
    if (other) {   // (each scene's lights are kept: the last one's go back to it)
        if (lights_of_) { lights_.swap(lights_of_->lights); lights_by_group_.swap(lights_of_->by_group); }
        lights_.swap(sl_cache.lights);
        lights_by_group_.swap(sl_cache.by_group);
        lights_of_ = &sl_cache;
        pc_base_.clear();
    }
    static const bool keys_every = getenv("TOMI_LIGHT_KEYS_EVERY_FRAME") != nullptr;
    static const std::string kLightModule = "module_light.prop";
    if (sl_cache.pick.update(w_, w_.props(), s, keys_every, [&](Agent *a) { return a->props->has_parent(kLightModule, w_.props()) ? 1 : 0; })) {
        // (the lights that were there keep what was found for them: both lists are in the scene's order)
        std::vector<std::pair<Agent *, LightAgentKeys>> old;
        old.swap(sl_cache.agents);
        size_t at = 0;
        for (Agent *a : sl_cache.pick.of[1]) {
            size_t j = at;
            while (j < old.size() && old[j].first != a) j++;
            if (j < old.size()) { sl_cache.agents.push_back(std::move(old[j])); at = j + 1; }
            else sl_cache.agents.push_back({a, LightAgentKeys{}});
        }
        sl_cache.seen.clear();
    }
    for (auto &ak : sl_cache.agents) {
        Agent *a = ak.first;
        LightAgentKeys &lk = ak.second;
        if (!lk.mark.same(a->props, w_.props()) || keys_every) {
            lk.on = key(w_, a, "Light Turned On");
            lk.type = key(w_, a, "Light Type");
            lk.color = key(w_, a, "Light Color");
            lk.intensity = key(w_, a, "Light Intensity");
            lk.dimmer = key(w_, a, "Light Dimmer");
            lk.min_d = key(w_, a, "Light Min Distance");
            lk.max_d = key(w_, a, "Light Max Distance");
            lk.wrap = key(w_, a, "Light Wrap Around");
            lk.groups = key(w_, a, "Light Groups");
            lk.dyn_lm = key(w_, a, "Dynamic on LightMap");
        }
    }
    static const bool light_list = getenv("TOMI_LIGHT_LIST") != nullptr;
    // one light as it is now; false: turned off
    auto read_light = [&](const std::pair<Agent *, LightAgentKeys> &ak, Light &l) {
        Agent *a = ak.first;
        const LightAgentKeys &K = ak.second;
        auto fk = [](const PropertySetKey *k, float d) { return k && k->value.kind == MetaValue::Float ? (float)k->value.f : d; };
        if (const PropertySetKey *k = K.on; k && !k->value.i) return false;
        if (static const char *sl = getenv("TOMI_SKIP_LIGHTS"); sl) {   // debug: lights whose name contains one of these (lower case, commas) left out
            static const std::vector<std::string> skip = [] {
                std::vector<std::string> v;
                std::string all = lower(getenv("TOMI_SKIP_LIGHTS")), cur;
                for (char ch : all + ",") { if (ch == ',') { if (!cur.empty()) v.push_back(cur); cur.clear(); } else cur += ch; }
                return v;
            }();
            const std::string nl = lower(a->name);
            bool hit = false;
            for (const auto &x : skip) if (nl.find(x) != std::string::npos) hit = true;
            if (hit) return false;
        }
        l.type = 1; l.color = {1, 1, 1}; l.pos = {0, 0, 0}; l.dir = {0, 0, 1};
        l.min_dist = 0; l.inv_range = 0; l.reach = 0; l.wrap_scale = 1; l.wrap_bias = 0;
        l.groups.clear(); l.on_lightmap = false;
        if (const PropertySetKey *k = K.type)
            if (const MetaValue *t = k->value.member("mLightType")) l.type = (int)t->i;
        float r = 1, g = 1, b = 1;
        if (const PropertySetKey *k = K.color) {
            if (const MetaValue *c = k->value.member("r")) r = (float)c->f;
            if (const MetaValue *c = k->value.member("g")) g = (float)c->f;
            if (const MetaValue *c = k->value.member("b")) b = (float)c->f;
        }
        static const bool linear = getenv("TOMI_LIGHT_LINEAR") != nullptr;   // (experiment: Color::GammaToLinear)
        if (linear) { r = std::pow(r, 2.2f); g = std::pow(g, 2.2f); b = std::pow(b, 2.2f); }
        float k = fk(K.intensity, 1) * fk(K.dimmer, 1);
        l.color = {r * k, g * k, b * k};
        // a light at zero (intensity or dimmer 0) stays: it still claims its groups and adds
        // nothing. Dropped, its parts found no light and took the fixed one: the opening's logo
        // glow layers (group logo_glow, lit only by light_logos_glow, which the chore keeps at 0
        // between its green pulses) washed the cards white for ~1.7 s each.
        if (l.color.x < 0) l.color.x = 0;
        if (l.color.y < 0) l.color.y = 0;
        if (l.color.z < 0) l.color.z = 0;
        Transform lw = world_transform(a);
        l.pos = lw.trans;
        l.dir = rotate(lw.rot, Vec3{0, 0, 1});   // Node::Forward
        l.min_dist = fk(K.min_d, 0);
        float mx = fk(K.max_d, 0);
        l.inv_range = mx > l.min_dist ? 1.0f / (mx - l.min_dist) : 0.0f;
        // (0x5f0f90 takes the far distance off for every light. Left at the full distance when near and far are the same, the
        // 50 units wide light of the manatee's mouth came last and Guybrush stood there black. TOMI_LIGHT_REACH_OLD=1: as before)
        static const bool reach_old = getenv("TOMI_LIGHT_REACH_OLD") != nullptr;
        l.reach = l.inv_range > 0 ? l.min_dist + 1.0f / l.inv_range : reach_old ? 0.0f : mx;
        float wrap = fk(K.wrap, 0);
        l.wrap_scale = 1.0f / (1.0f + wrap);
        l.wrap_bias = wrap / (1.0f + wrap);
        if (const PropertySetKey *gk = K.groups) {
            // (the names' CRCs again only when the names change: per light, every frame, before)
            LightAgentKeys &KW = const_cast<LightAgentKeys &>(K);
            bool same = KW.group_names.size() == gk->value.items.size();
            for (size_t gi = 0; same && gi < gk->value.items.size(); gi++) same = KW.group_names[gi] == gk->value.items[gi].s;
            if (!same) {
                KW.group_names.clear();
                KW.group_crcs.clear();
                for (const auto &it : gk->value.items) {
                    KW.group_names.push_back(it.s);
                    if (!it.s.empty()) KW.group_crcs.push_back(crc64(it.s));
                }
            }
            l.groups = KW.group_crcs;
        }
        if (const PropertySetKey *dk = K.dyn_lm; dk && (dk->value.kind == MetaValue::Bool || dk->value.kind == MetaValue::Int))
            l.on_lightmap = dk->value.i != 0;
        l.name = a->name;
        if (light_list) {   // debug: every light once (name, type, groups)
            static std::set<std::string> seen;
            if (seen.insert(a->name).second) {
                std::string g;
                if (const PropertySetKey *gk = key(w_, a, "Light Groups"))
                    for (const auto &it : gk->value.items) g += " " + it.s;
                plat_log(PLAT_LOG_INFO, "light %s type %d lm %d colour (%.2f %.2f %.2f) dist %.2f..%.2f forward (%.3f %.3f %.3f) groups%s", a->name.c_str(), l.type, (int)l.on_lightmap,
                         l.color.x, l.color.y, l.color.z, l.min_dist, mx, l.dir.x, l.dir.y, l.dir.z, g.c_str());
            }
        }
        return true;
    };
    // Those that changed since the last picture, where the drawing's copy of the game says which (at the docks 8 of 30: its fires
    // flicker); all of them when one was turned on or off or got other groups. TOMI_DRAW_ANEW=1 / draw-anew.txt: all of them, always
    const bool marked = kept_list_on() && !s.marks_behind && s.marks.size() == s.agents.size();
    std::vector<SceneLights::Seen> &seen = sl_cache.seen;
    if (marked && !seen.empty() && seen.size() == sl_cache.agents.size()) {
        static Light now;
        bool same_ones = true, any = false;
        for (size_t i = 0; same_ones && i < seen.size(); i++) {
            const Scene::AgentMark &mark = s.marks[sl_cache.agents[i].first->mark_at];
            SceneLights::Seen &z = seen[i];
            if (z.light == mark.light && z.place == mark.place) continue;
            const bool on = read_light(sl_cache.agents[i], now);
            if (on != (z.at >= 0) || (on && now.groups != lights_[(size_t)z.at].groups)) { same_ones = false; break; }
            if (on) std::swap(lights_[(size_t)z.at], now);
            z.light = mark.light;
            z.place = mark.place;
            any = true;
        }
        if (same_ones) {
            if (any) { pc_base_.clear(); sl_cache.changes++; }
            return;
        }
    }
    // (the list and the group index keep their storage between frames: they were made again every
    // frame - a name string and a group list per light, a list per group)
    size_t n_lights = 0;
    for (auto &kv : lights_by_group_) kv.second.clear();
    seen.clear();
    for (const auto &ak : sl_cache.agents) {
        if (n_lights == lights_.size()) lights_.emplace_back();
        const bool on = read_light(ak, lights_[n_lights]);
        if (marked) {
            const Scene::AgentMark &mark = s.marks[ak.first->mark_at];
            seen.push_back({mark.light, mark.place, on ? (int)n_lights : -1});
        }
        if (on) n_lights++;
    }
    lights_.resize(n_lights);
    pc_base_.clear();
    sl_cache.changes++;
    for (size_t i = 0; i < lights_.size(); i++)
        for (size_t g = 0; g < lights_[i].groups.size(); g++) {
            bool again = false;   // (a group named twice on one light: listed once, as the match was)
            for (size_t h = 0; h < g; h++) if (lights_[i].groups[h] == lights_[i].groups[g]) again = true;
            if (!again) lights_by_group_[lights_[i].groups[g]].push_back((int)i);
        }
}

// "Render Cull" off: an agent that is always drawn. Chapter 3's Morgan on the deck at night stands far from the place her pose
// puts her, and was left out as out of view: her sword hung in the air. TOMI_RENDER_CULL_OLD=1: as before
static bool never_left_out(const PropertySetKey *k) {
    static const bool old = getenv("TOMI_RENDER_CULL_OLD") != nullptr;
    return !old && k && k->value.kind == MetaValue::Bool && !k->value.i;
}

// TOMI_LIGHT_ORIGIN=1: the lights picked for the agent's place and by their far distance, as before
static bool light_origin() {
    static const bool v = getenv("TOMI_LIGHT_ORIGIN") != nullptr;
    return v;
}

// Where a part is for the picking of its lights: the middle of its own sphere, turned and placed with its agent (0x775cae: not with
// the agent's size, nor a bone's movement)
static Vec3 light_place(const Transform &t, const MeshData::Set &set) { return light_origin() ? t.trans : t.trans + rotate(t.rot, set.ball_c); }

// The PC's order of the point lights for a part (0x5f0f90), smallest first; below 0: not one of them. By how far the part's middle is
// from where the light starts to fade; past its end the far distance itself, while the light still touches the part's sphere. Measured
// from the agent's place, and by the far distance, the lights under the Voodoo Lady's chair counted as much as its own, which it lost
float Renderer::light_rank(const Light &l, const Vec3 &at, float size) const {
    const Vec3 dv = l.pos - at;
    const float d = std::sqrt(dv.x * dv.x + dv.y * dv.y + dv.z * dv.z);
    if (!light_radius_distances_) return d;
    if (light_origin()) return std::max(d - l.reach, 0.0f);
    if (d >= l.reach) return d - l.reach > size ? -1.0f : l.reach;
    return d > l.min_dist ? d - l.min_dist : 0.0f;
}

// The lights of a mesh part: its lighting group through the agent's "Render Lighting Groups"
// (mesh group -> light group), else the group itself; ambient lights summed, the four strongest
// others (at the object's centre) passed on. False: no light matches (the fixed light is used).
bool Renderer::set_lights(Agent *a, uint64_t group, uint64_t texture, const Vec3 &centre, float size, bool lightmapped, const Vec3 *own, LightBlock &out) {
    if (tt_env_light_trace()) {   // debug: the part's group and the agent's mapping, once
        static std::set<std::pair<std::string, uint64_t>> seen_map;
        if (seen_map.insert({a->name, group}).second) {
            std::string m;
            if (const PropertySetKey *k = key(w_, a, "Render Lighting Groups")) {
                char buf[64];
                snprintf(buf, sizeof buf, " kind %d, %zu items:", (int)k->value.kind, k->value.items.size());
                m += buf;
                for (const auto &it : k->value.items) { snprintf(buf, sizeof buf, " %016llx(%d)", (unsigned long long)it.i, (int)it.kind); m += buf; }
            } else m = " none";
            plat_log(PLAT_LOG_INFO, "lightmap %s part group %016llx; Render Lighting Groups%s", a->name.c_str(), (unsigned long long)group, m.c_str());
        }
    }
    uint64_t want = group;
    if (const PropertySetKey *k = akey(a, kLightingGroups); k && k->value.kind == MetaValue::Pairs)
        for (size_t i = 0; i + 1 < k->value.items.size(); i += 2)
            if ((uint64_t)k->value.items[i].i == texture) { want = (uint64_t)k->value.items[i + 1].i; break; }
    // T3EffectLightsInterface::SetLights: a soft term (constant + linear in the normal; the iPad
    // keeps spherical harmonics) gets the ambient lights and every directional light, wrap-weighted
    // (half constant, half along its direction); point lights are ranked by their faded strength at
    // the object (LightGroup::FindLights): the three strongest lit per vertex, the others folded
    // into the soft term from their direction
    Vec3 c0{0, 0, 0}, cx{0, 0, 0}, cy{0, 0, 0}, cz{0, 0, 0};
    auto soft = [&](const Vec3 &col, const Vec3 &dir) {
        c0 = c0 + col * 0.5f;
        cx = cx + col * (0.5f * dir.x);
        cy = cy + col * (0.5f * dir.y);
        cz = cz + col * (0.5f * dir.z);
    };
    std::vector<std::pair<float, const Light *>> &pts = lt_pts_;
    pts.clear();
    bool any = false;
    static const std::vector<int> no_lights;
    // the PC data's sets (set_lights_pc) use only the point lights' ranking from here: the soft term
    // is not worked out for them (the trace prints it)
    const bool pc = meta_pc_layouts() && !tt_env_light_ipad();
    const bool skip_soft = pc && !tt_env_light_trace();
    const auto gl = lights_by_group_.find(want);
    for (int li : gl != lights_by_group_.end() ? gl->second : no_lights) {   // (the group's lights, in order)
        const Light &l = lights_[(size_t)li];
        any = true;
        if (skip_soft && l.type != 1) continue;
        if (l.type == 2) { c0 = c0 + l.color; continue; }
        if (l.type == 0) { soft(l.color, l.dir * (tt_env_dir_old() ? -1.0f : 1.0f)); continue; }   // forward: towards the light (set_lights_pc)
        // the PC's picking (0x5f0f90; 0x5f0cd0 is for cartoon-shaded parts, which these chapters have
        // none of): the three NEAREST (light_rank), RenderUseLightsRadiusForDistances being true for the
        // whole game (_project.lua; global 0x90f47c, passed to it). Ranked by their
        // faded strength at the centre (the iPad's), the room-sized meshes of the Voodoo Lady's shop got
        // no light at all and lost its purple glow (blue 17.9 against the real 34.7). Stored negated:
        // the sort below keeps the largest first. TOMI_LIGHT_PICK_STRENGTH=1: the iPad's ranking.
        static const bool pick_strength = getenv("TOMI_LIGHT_PICK_STRENGTH") != nullptr;
        if (pc && !pick_strength) {
            // (a black light is not a candidate: 0x5f0f90 compares the colour with zero - the deck's
            // light_ShipAGlowLeChuck, dark between its pulses, took the cabin door's third slot from
            // the blue night light)
            if (l.color.x <= 0 && l.color.y <= 0 && l.color.z <= 0) continue;
            const float d = light_rank(l, centre, size);
            if (d >= 0) pts.push_back({-d, &l});
            continue;
        }
        float att = 1;
        if (l.inv_range > 0) {
            Vec3 dv = l.pos - centre;
            float d = std::sqrt(dv.x * dv.x + dv.y * dv.y + dv.z * dv.z);
            att = 1.0f - std::max(d - l.min_dist, 0.0f) * l.inv_range;
            if (att <= 0) continue;
            att *= att;
        }
        pts.push_back({(l.color.x + l.color.y + l.color.z) * att, &l});
    }
    if (tt_env_light_trace()) {   // debug: per agent and group, once: the lights it gets
        static std::set<std::pair<std::string, uint64_t>> seen;
        if (seen.insert({a->name, want}).second) {
            std::string ls;
            for (const Light &l : lights_) {
                bool m = false;
                for (uint64_t gcrc : l.groups) if (gcrc == want) m = true;
                if (!m) continue;
                char buf[160];
                snprintf(buf, sizeof buf, " [%s t%d (%.2f %.2f %.2f)]", l.name.c_str(), l.type, l.color.x, l.color.y, l.color.z);
                ls += buf;
            }
            plat_log(PLAT_LOG_INFO, "lights %s group %016llx: soft (%.2f %.2f %.2f) +x(%.2f %.2f %.2f) +y(%.2f %.2f %.2f) +z(%.2f %.2f %.2f); %zu point;%s",
                     a->name.c_str(), (unsigned long long)want, c0.x, c0.y, c0.z, cx.x, cx.y, cx.z, cy.x, cy.y, cy.z, cz.x, cz.y, cz.z,
                     pts.size(), ls.c_str());
        }
    }
    if (!any) return false;
    std::stable_sort(pts.begin(), pts.end(), [](const auto &x, const auto &y) { return x.first > y.first; });   // (ties: the group's order)
    if (pc) {
        if (light_origin()) return set_lights_pc(pc_group(want, lightmapped), pts, own, out);
        if (pts.size() > 3) pts.resize(3);
        int amb = -1, dir = -1;
        pc_nearest(want, centre, amb, dir);
        bool dynamic = false;
        for (const auto &p : pts) dynamic = dynamic || p.second->on_lightmap;
        return set_lights_pc(pc_part(want, lightmapped, amb, dir, dynamic), pts, own, out);
    }
    float *pos = out.pos, *col = out.col, *att = out.att;
    for (int i = 0; i < 4; i++) {
        pos[i * 4] = pos[i * 4 + 1] = pos[i * 4 + 2] = 0; pos[i * 4 + 3] = -1;
        col[i * 3] = col[i * 3 + 1] = col[i * 3 + 2] = 0;
        att[i * 4] = att[i * 4 + 1] = 0; att[i * 4 + 2] = 1; att[i * 4 + 3] = 0;
    }
    for (size_t i = 0; i < pts.size(); i++) {
        const Light &l = *pts[i].second;
        if (i < 3) {
            pos[i * 4] = l.pos.x; pos[i * 4 + 1] = l.pos.y; pos[i * 4 + 2] = l.pos.z; pos[i * 4 + 3] = 1;
            col[i * 3] = l.color.x; col[i * 3 + 1] = l.color.y; col[i * 3 + 2] = l.color.z;
            att[i * 4] = l.min_dist; att[i * 4 + 1] = l.inv_range;
            att[i * 4 + 2] = l.wrap_scale; att[i * 4 + 3] = l.wrap_bias;
        } else {   // folded into the soft term, from the object towards the light, faded
            Vec3 dv = l.pos - centre;
            float d = std::sqrt(dv.x * dv.x + dv.y * dv.y + dv.z * dv.z);
            float f = pts[i].first / std::max(l.color.x + l.color.y + l.color.z, 0.0001f);
            soft(l.color * f, d > 0 ? dv * (1 / d) : Vec3{0, 1, 0});
        }
    }
    out.amb[0] = c0.x; out.amb[1] = c0.y; out.amb[2] = c0.z;
    out.sx[0] = cx.x; out.sx[1] = cx.y; out.sx[2] = cx.z;
    out.sy[0] = cy.x; out.sy[1] = cy.y; out.sy[2] = cy.z;
    out.sz[0] = cz.x; out.sz[1] = cz.y; out.sz[2] = cz.z;
    return true;
}

// a shader variant current, and its location table the renderer's
void Renderer::use_variant(int v) {
    cur_variant_ = v;
    glUseProgram(variants_[v].id);
    int i = 0;
#define TT_TAKE(n) u_##n##_ = variants_[v].loc[i++];
    TT_UNIFORMS(TT_TAKE)
#undef TT_TAKE
}

// a light block's values to the shader (only when the block changes between draws)
// (test: every value goes to the shaders for every scene and light set, as before patch 0047)
static bool send_all_values() {
    static const bool v = getenv("TOMI_SEND_ALL") != nullptr || data_switch("send-all.txt");
    return v;
}

void Renderer::upload_lights(const LightBlock &b, const LightBlock *held) {
    if (send_all_values()) held = nullptr;
    if (!held || memcmp(b.amb, held->amb, sizeof b.amb) != 0) glUniform3f(u_lamb_, b.amb[0], b.amb[1], b.amb[2]);
    if (!held || memcmp(b.sx, held->sx, sizeof b.sx) != 0) glUniform3f(u_shx_, b.sx[0], b.sx[1], b.sx[2]);
    if (!held || memcmp(b.sy, held->sy, sizeof b.sy) != 0) glUniform3f(u_shy_, b.sy[0], b.sy[1], b.sy[2]);
    if (!held || memcmp(b.sz, held->sz, sizeof b.sz) != 0) glUniform3f(u_shz_, b.sz[0], b.sz[1], b.sz[2]);
    if (!held || memcmp(b.pos, held->pos, sizeof b.pos) != 0) glUniform4fv(u_lpos_, 4, b.pos);
    if (!held || memcmp(b.col, held->col, sizeof b.col) != 0) glUniform3fv(u_lcol_, 4, b.col);
    if (!held || memcmp(b.att, held->att, sizeof b.att) != 0) glUniform4fv(u_latt_, 4, b.att);
    if (!held || memcmp(&b.vnd, &held->vnd, sizeof b.vnd) != 0) glUniform1f(u_vnd_, b.vnd);
}

// The PC build's lighting (shader normalmap3lights, D3D9 bytecode in its .t3fxb files): per pixel
// texture x max(ambient + Light0..2 colour x max(N.L, 0) x fade + LightDir colour x max(N.-dir, 0), 0),
// fade = (max(1 - max(d - min, 0) x invDelta, 0))^2 - no soft term, no wrap, no gamma. One ambient
// colour (sAmbientLightColor: the group's first ambient light), one directional light (sLightDir*:
// the group's first; any further ambient or directional lights add nothing - measured on the real
// game, see below) and three point lights (the strongest at the object). The point lights' picking
// is not read from the PC code yet (its SetLights) - it follows the iPad's ranking.
// pc_group: what a light set has from its group alone (TOMI_LIGHT_ORIGIN=1); pc_part: from its group and place; set_lights_pc: the whole
static bool no_vnd() {
#ifdef __vita__
    static const bool v = getenv("TOMI_NO_VND") != nullptr || !(data_switch("spec-lm.txt") || data_switch("spec-all.txt"));
#else
    static const bool v = getenv("TOMI_NO_VND") != nullptr;
#endif
    return v;
}

// The ambient (0x5f0ea0) and the directional light (0x5f0b70) of a part at `at`: the group's nearest, of two as near the first; a black
// ambient light counts, a black directional one does not. -1: none
void Renderer::pc_nearest(uint64_t group, const Vec3 &at, int &amb, int &dir) const {
    amb = dir = -1;
    const auto gl = lights_by_group_.find(group);
    if (gl == lights_by_group_.end()) return;
    float da = 0, dd = 0;
    for (int li : gl->second) {
        const Light &l = lights_[(size_t)li];
        if (l.type == 1 || (l.type == 0 && l.color.x <= 0 && l.color.y <= 0 && l.color.z <= 0)) continue;
        const Vec3 dv = l.pos - at;
        const float d = dv.x * dv.x + dv.y * dv.y + dv.z * dv.z;
        if (l.type == 2 && (amb < 0 || d < da)) { amb = li; da = d; }
        if (l.type == 0 && (dir < 0 || d < dd)) { dir = li; dd = d; }
    }
}

// What a part with these lights has of them, as the PC game decides it for each part (0x77611a, 0x7745ce). With a light map: only lights
// with "Dynamic on LightMap" light it, the ambient one too; and if none of its own is one (`dynamic`: its point lights), the point
// lights give it a shine (vnd). Decided for the whole group, one candle's light took the shine off everything in the Voodoo Lady's shop
Renderer::PcGroupBase Renderer::pc_part(uint64_t group, bool lightmapped, int amb, int dir, bool dynamic) const {
    const Light *a = amb >= 0 ? &lights_[(size_t)amb] : nullptr, *d = dir >= 0 ? &lights_[(size_t)dir] : nullptr;
    PcGroupBase b{group, lightmapped, Vec3{0, 0, 0}, d, false, a != nullptr};
    if (lightmapped) {
        b.vnd = !dynamic && !(d && d->on_lightmap) && !no_vnd();
        if (a && !a->on_lightmap) a = nullptr;
        if (d && !d->on_lightmap) b.dir = nullptr;
    }
    if (a) b.amb = a->color;
    return b;
}

Renderer::PcGroupBase Renderer::pc_group(uint64_t group, bool lightmapped) {
    // a lightmapped part (normalmap3lights_lgt): the ambient lights, and of the others only those
    // with "Dynamic on LightMap" (sLightLightMapSpecularOnly scales each light: 0 / 1)
    Vec3 amb{0, 0, 0};
    const Light *dir = nullptr;
    // (the same for every object of the group in this drawn scene: worked out once;
    // TOMI_LIGHT_BASE_EVERY_CALL=1: per call, as before)
    static const bool base_every = getenv("TOMI_LIGHT_BASE_EVERY_CALL") != nullptr;
    const PcGroupBase *base = nullptr;
    if (!base_every)
        for (const PcGroupBase &b : pc_base_)
            if (b.group == group && b.lightmapped == lightmapped) { base = &b; break; }
    bool vnd = false, have_amb = false;
    if (base) {
        amb = base->amb;
        dir = base->dir;
        vnd = base->vnd;
        have_amb = base->have_amb;
    } else {
        float dir_k = -1;
        static const std::vector<int> no_lights;
        const auto gl = lights_by_group_.find(group);
        // The real game (oracle tracedoor*.txt, the cabin door in group ShipA, which has two ambient
        // and two directional lights) takes ONE ambient light - the group's first; with that one
        // turned off, the next - and the first directional light; the others add nothing, however
        // bright (made 3x / 4x brighter: still left out). TOMI_LIGHT_SUM_AMBIENT=1: the old way
        // (every ambient light summed, the strongest directional, the rest at half into the ambient).
        static const bool sum_old = getenv("TOMI_LIGHT_SUM_AMBIENT") != nullptr;
        if (!sum_old) {
            for (int li : gl != lights_by_group_.end() ? gl->second : no_lights) {
                const Light &l = lights_[(size_t)li];
                if (l.type == 2 && !have_amb) { amb = l.color; have_amb = true; }
                if (l.type == 0 && !dir && (!lightmapped || l.on_lightmap)) dir = &l;
            }
        }
        for (int li : !sum_old ? no_lights : gl != lights_by_group_.end() ? gl->second : no_lights) {   // (the group's lights, in order)
            const Light &l = lights_[(size_t)li];
            if (l.type == 2) { amb = amb + l.color; have_amb = true; }
            if (l.type == 0 && lightmapped && !l.on_lightmap) continue;
            if (l.type == 0) {
                float k = l.color.x + l.color.y + l.color.z;
                if (k > dir_k) {
                    if (dir) amb = amb + dir->color * 0.5f;
                    dir = &l;
                    dir_k = k;
                } else {
                    amb = amb + l.color * 0.5f;
                }
            }
        }
        // A lightmapped part whose group has no light with "Dynamic on LightMap" (the beach - every
        // lightmapped part there; oracle spectrace_beach / _beachconst.txt): the real game draws it
        // with normalmap3lights_lgt[_spc]_vnd - lightmap x 2 x its alpha, no ambient (sent as 0), no
        // light's diffuse; its point lights only for the specular. With such lights (the deck's
        // ship): ..._lgt_Nlgt, ambient and those lights, no specular. TOMI_NO_VND=1: the old way.
        // The Vita: not unless its specular is drawn (spec-lm.txt or spec-all.txt; 22 ms of the beach's
        // GPU frame) - without it these parts were black (Flotsam's Club 41 / courthouse, 2026-12-17)
        if (lightmapped && !no_vnd()) {
            bool any_dyn = false;
            for (int li : gl != lights_by_group_.end() ? gl->second : no_lights) any_dyn = any_dyn || lights_[(size_t)li].on_lightmap;
            if (!any_dyn) { vnd = true; amb = Vec3{0, 0, 0}; dir = nullptr; }
        }
        if (!base_every) pc_base_.push_back(PcGroupBase{group, lightmapped, amb, dir, vnd, have_amb});
    }
    return PcGroupBase{group, lightmapped, amb, dir, vnd, have_amb};
}

bool Renderer::set_lights_pc(const PcGroupBase &base, const std::vector<std::pair<float, const Light *>> &pts, const Vec3 *own, LightBlock &out) {
    const uint64_t group = base.group;
    const bool lightmapped = base.lightmapped;
    Vec3 amb = base.amb;
    const Light *dir = base.dir;
    const bool vnd = base.vnd, have_amb = base.have_amb;
    // No ambient light in the group: the part's own ambient (mAmbientColor) takes its place. In the real game's draws
    // (oracle logs of 2026-12-12 and -21) LeChuck's three beard swirls get 0.388 / 0.355 / 0.339 and the blended sea of
    // the finale 0.719, their own values; the same sea in the opening, whose group has light_ocean_amb, gets that light
    // alone. Parts with a light map: none. The port gave them black - the dark band on the finale's horizon.
    // TOMI_NO_OWN_AMBIENT=1: as before.
    static const bool no_own = getenv("TOMI_NO_OWN_AMBIENT") != nullptr;
    if (own && !have_amb && !lightmapped && !no_own) amb = *own;
    float *pos = out.pos, *col = out.col, *att = out.att;
    for (int i = 0; i < 4; i++) {
        pos[i * 4] = pos[i * 4 + 1] = pos[i * 4 + 2] = 0; pos[i * 4 + 3] = -1;
        col[i * 3] = col[i * 3 + 1] = col[i * 3 + 2] = 0;
        att[i * 4] = att[i * 4 + 1] = 0; att[i * 4 + 2] = 1; att[i * 4 + 3] = 0;
    }
    std::vector<const Light *> &pl = lt_pl_;
    pl.clear();
    for (size_t i = 0; i < pts.size() && (i < 3 || light_origin()); i++)   // (one that does not light it takes its place all the same)
        if (!lightmapped || vnd || pts[i].second->on_lightmap) pl.push_back(pts[i].second);
    for (size_t i = 0; i < pl.size() && i < 3; i++) {
        const Light &l = *pl[i];
        pos[i * 4] = l.pos.x; pos[i * 4 + 1] = l.pos.y; pos[i * 4 + 2] = l.pos.z; pos[i * 4 + 3] = 1;
        col[i * 3] = l.color.x; col[i * 3 + 1] = l.color.y; col[i * 3 + 2] = l.color.z;
        att[i * 4] = l.min_dist; att[i * 4 + 1] = l.inv_range;
    }
    if (dir) {
        // a directional light's forward axis points towards the light (lit faces look along it):
        // the bounce lights point down (light from the floor), the key lights up - the opening's
        // deck and Elaine frames come closer to the real game's (mean error 34.8 -> 32.5, 16.7 ->
        // 10.7; the cabin door no longer glows). TOMI_DIR_FLIP=1: the old sign (away from the light)
        Vec3 d = dir->dir * (tt_env_dir_old() ? -1.0f : 1.0f);
        pos[12] = d.x; pos[13] = d.y; pos[14] = d.z; pos[15] = 0;
        col[9] = dir->color.x; col[10] = dir->color.y; col[11] = dir->color.z;
    }
    out.amb[0] = amb.x; out.amb[1] = amb.y; out.amb[2] = amb.z;
    out.vnd = vnd ? 1.0f : 0.0f;
    for (int k = 0; k < 3; k++) out.sx[k] = out.sy[k] = out.sz[k] = 0;
    if (tt_env_light_trace())   // debug: what the PC lighting hands the shader
        plat_log(PLAT_LOG_INFO, "lights pc group %016llx: ambient (%.3f %.3f %.3f) dir %s (%.3f %.3f %.3f) points (%.2f %.2f %.2f) (%.2f %.2f %.2f) (%.2f %.2f %.2f) [%s %s %s]",
                 (unsigned long long)group, amb.x, amb.y, amb.z, dir ? dir->name.c_str() : "-", col[9], col[10], col[11],
                 col[0], col[1], col[2], col[3], col[4], col[5], col[6], col[7], col[8],
                 pl.size() > 0 ? pl[0]->name.c_str() : "-", pl.size() > 1 ? pl[1]->name.c_str() : "-", pl.size() > 2 ? pl[2]->name.c_str() : "-");
    return true;
}

// The point lights a part at `at` gets, as set_lights ranks them and set_lights_pc takes them: the three nearest (light_rank) of its
// group's, black ones left out, and of the three only those that light parts with a light map if it has one. -1: no light has its group
int Renderer::pick_lights(KeptScene &ks, const KeptPart &p, const Vec3 &at) {
    const auto gl = lights_by_group_.find(p.group);
    if (gl == lights_by_group_.end() || gl->second.empty()) return -1;
    const MeshData::Set &set = *p.it.set;
    const bool lightmapped = p.in.use_lm;
    const PcGroupBase base = light_origin() ? pc_group(p.group, lightmapped) : PcGroupBase{};
    KeptScene::Pick k{p.group, lightmapped, false, Vec3{0, 0, 0}, 0, {-1, -1, -1}, -1, -1, false, -1, 0};
    if (!light_origin()) pc_nearest(p.group, at, k.amb, k.dir);
    k.own = set.own_ambient_key && !lightmapped && !(light_origin() ? base.have_amb : k.amb >= 0);
    if (k.own) k.ambient = set.own_ambient;
    float dist[3];
    for (int li : gl->second) {
        const Light &l = lights_[(size_t)li];
        if (l.type != 1 || (l.color.x <= 0 && l.color.y <= 0 && l.color.z <= 0) || (light_origin() && lightmapped && !base.vnd && !l.on_lightmap)) continue;
        const float d = light_rank(l, at, set.ball_r);
        if (d < 0) continue;
        int j = k.n;
        while (j > 0 && dist[j - 1] > d) j--;   // (as far as one before it: after that one)
        if (j == 3) continue;
        for (int i = std::min(k.n, 2); i > j; i--) { dist[i] = dist[i - 1]; k.light[i] = k.light[i - 1]; }
        dist[j] = d;
        k.light[j] = li;
        if (k.n < 3) k.n++;
    }
    bool vnd = base.vnd;
    if (!light_origin()) {
        for (int i = 0; i < k.n; i++) k.dynamic = k.dynamic || lights_[(size_t)k.light[i]].on_lightmap;
        vnd = pc_part(p.group, lightmapped, k.amb, k.dir, k.dynamic).vnd;
    }
    if (lightmapped && !vnd) {
        int n = 0;
        for (int i = 0; i < k.n; i++) if (lights_[(size_t)k.light[i]].on_lightmap) k.light[n++] = k.light[i];
        for (int i = n; i < k.n; i++) k.light[i] = -1;
        k.n = n;
    }
    for (size_t i = 0; i < ks.picks.size(); i++) {
        const KeptScene::Pick &o = ks.picks[i];
        if (o.group == k.group && o.lightmapped == k.lightmapped && o.own == k.own && o.n == k.n && memcmp(o.light, k.light, sizeof k.light) == 0 &&
            o.amb == k.amb && o.dir == k.dir && o.dynamic == k.dynamic &&
            (!k.own || memcmp(&o.ambient, &k.ambient, sizeof k.ambient) == 0)) return (int)i;
    }
    ks.picks.push_back(k);
    return (int)ks.picks.size() - 1;
}

void Renderer::build_agent_controllers() {
    // The index changes only when controllers start or stop or an agent's idle chore changes (the
    // original registers a chore's values when it starts, not per frame); it was rebuilt - a map
    // of strings - for every drawn scene every frame. A fingerprint of what it depends on decides;
    // the idle stand-in controllers' clocks move every frame. TOMI_CTL_EVERY_FRAME=1: as before.
    {
        static const bool every = getenv("TOMI_CTL_EVERY_FRAME") != nullptr;
        uint64_t h = 1469598103934665603ull;
        auto mixh = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
        const std::hash<std::string> hs;
        mixh(w_.agent_gen());
        for (const auto &sp : w_.scenes())
            for (const auto &ap : sp->agents)
                if (!ap->idle_chore.empty()) { mixh((uint64_t)(uintptr_t)ap.get()); mixh(hs(ap->idle_chore)); }
        for (const auto &c : w_.controllers()) {
            if (!c->playing || c->chore.empty()) continue;
            mixh((uint64_t)(uintptr_t)c.get());
            mixh(hs(c->chore));
            mixh(hs(c->agent));
            mixh(hs(c->on));
        }
        if (!every && agent_ctl_valid_ && h == agent_ctl_sig_) {
            for (size_t i = 0; i < idle_ctls_.size() && i < idle_owner_.size(); i++) {
                const Agent *a = idle_owner_[i].first;
                const ChoreAnims *ca = idle_owner_[i].second;
                idle_ctls_[i].time = ca->length > 0 ? std::fmod(a->idle_time, ca->length) : a->idle_time;
            }
            agent_ctl_built_ = true;
            return;
        }
        agent_ctl_sig_ = h;
        agent_ctl_valid_ = true;
    }
    agent_ctl_.clear();
    agent_look_.clear();
    idle_owner_.clear();
    // first (lowest): idle chores that animate agents other than their owner (MonkeyC's idle,
    // adv_demo_monkeysinhold, poses MonkeyA and MonkeyB too), on the owner's idle clock; the
    // owner's own share comes from its "Walk Animation - Idle" (draw_agent)
    idle_ctls_.clear();
    if (idle_memo_gen_ != w_.agent_gen() || idle_memo_cache_ != g_cache_gen.load()) {
        idle_memo_.clear();
        idle_memo_gen_ = w_.agent_gen();
        idle_memo_cache_ = g_cache_gen.load();
    }
    for (const auto &sp : w_.scenes())
        for (const auto &ap : sp->agents) {
            const Agent *a = ap.get();
            if (a->idle_chore.empty()) continue;
            IdleMemo &memo = idle_memo_[a];
            if (memo.chore != a->idle_chore) {
                memo.chore = a->idle_chore;
                memo.own = lower(a->name);
                memo.anims = ends_with(a->idle_chore, ".chore") ? load_chore_anims(w_.resources(), a->idle_chore) : nullptr;
                memo.looks = memo.anims ? &chore_lookat_paths(w_.resources(), a->idle_chore) : nullptr;
                memo.any = memo.looks && !memo.looks->empty();
                if (memo.anims)
                    for (const auto &kv : memo.anims->by_agent) if (kv.first != memo.own && !kv.first.empty() && kv.first != "default") memo.any = true;
            }
            if (!memo.any) continue;
            const ChoreAnims *ca = memo.anims;
            const std::string &own = memo.own;
            Controller *ic = nullptr;
            auto stand_in = [&]() {
                if (ic) return ic;
                idle_ctls_.emplace_back();
                idle_owner_.push_back({a, ca});
                ic = &idle_ctls_.back();
                ic->chore = a->idle_chore;
                ic->time = ca->length > 0 ? std::fmod(a->idle_time, ca->length) : a->idle_time;
                ic->contribution = 1;
                ic->playing = true;
                ic->priority = -1000000;   // (an idle: ranked as one, AnimLayer::rank -3)
                return ic;
            };
            for (const auto &kv : ca->by_agent) {
                if (kv.first == own || kv.first.empty() || kv.first == "default") continue;
                agent_ctl_[kv.first].push_back({stand_in(), ca});
            }
            for (const LookAtPath &p : *memo.looks) {
                const std::string &who = p.agent == "default" ? own : p.agent;
                if (lookats_own_only() && (who == own || !ca->by_agent.count(who))) continue;
                agent_look_[who].push_back({stand_in(), &p});
            }
        }
    for (const auto &c : w_.controllers()) {
        if (!c->playing || c->chore.empty()) continue;
        if (!c->agent.empty() && ends_with(c->chore, ".anm")) { agent_ctl_[c->agent].push_back({c.get(), nullptr}); continue; }
        if (!ends_with(c->chore, ".chore")) continue;   // (controller chore names are lower case)
        if (!c->anims_tried) {
            c->anims = load_chore_anims(w_.resources(), c->chore);
            c->anims_tried = true;
            // its look-ats read now, as the chore starts (anim/lookat.h): read at a character's first
            // draw instead, the opening chore's took the Vita ~1.4 s in the middle of its shots
            c->looks = &chore_lookat_paths(w_.resources(), c->chore);
        }
        const ChoreAnims *ca = (const ChoreAnims *)c->anims;
        if (!ca) continue;
        for (const auto &kv : ca->by_agent) {
            const bool on = !c->on.empty() && kv.first == "default" && !default_lost();
            agent_ctl_[on ? c->on : kv.first].push_back({c.get(), ca, on});
        }
        for (const LookAtPath &p : *(const std::vector<LookAtPath> *)c->looks) {
            const std::string &who = p.agent == "default" && !c->on.empty() ? c->on : p.agent;
            if (lookats_own_only() && (p.agent == "default" || !ca->by_agent.count(who))) continue;
            agent_look_[who].push_back({c.get(), &p});
        }
    }
    agent_ctl_built_ = true;
}

void Renderer::preload_hidden(const std::vector<Scene *> &scenes) {
    static const bool off = getenv("TOMI_NO_PRELOAD_HIDDEN") != nullptr;
    if (off) return;
    for (Scene *s : scenes) {
        if (!s || !s->hidden) continue;
        auto it = preloaded_.find(s);
        if (it != preloaded_.end() && it->second.done) continue;
        preload_scene(*s);
        return;   // (one a frame)
    }
}

void Renderer::scenes_changed(const std::vector<Scene *> &open) {
    // (what the background thread still reads for a place that is gone is not wanted any more)
    if (later_)
        for (const auto &kv : preloaded_)
            if (kv.second.later && std::find(open.begin(), open.end(), kv.first) == open.end()) { later_->drop(); break; }
    later_full_ = false;
    kept_.clear();
    mesh_lists_.clear();
    agent_keys_.clear();
    preloaded_.clear();
    chores_seen_.clear();
    chores_wait_.clear();
    chores_from_ = 0;
    skin_uploads_.clear();
}

bool Renderer::release_unused(const std::vector<Scene *> &open) {
    static const bool keep = getenv("TOMI_KEEP_LOADED") != nullptr || data_switch("keep-loaded.txt");
    if (keep) return false;
    const uint64_t t0 = plat_ticks_us();
    // what the open scenes' agents use, among what is loaded (nothing is loaded here)
    std::set<const GpuMesh *> keep_m;
    std::set<std::string> keep_t;   // lower-case texture names
    auto keep_tex = [&](const std::string &n) { if (!n.empty()) keep_t.insert(lower(n)); };
    auto keep_model = [&](const GpuMesh &m) {
        keep_m.insert(&m);
        for (const auto &set : m.data.sets) {
            keep_tex(set.diffuse); keep_tex(set.lightmap); keep_tex(set.bump); keep_tex(set.env); keep_tex(set.spec_map);
        }
    };
    // (keep()'s models with their pictures: those remember the pictures that they were drawn with last, as the others do)
    for (const auto &kv : meshes_)
        if (kept_models_.count(kv.first) || std::find(made_models_.begin(), made_models_.end(), kv.first) != made_models_.end()) keep_model(*kv.second);
    for (Scene *s : open) {
        if (!s) continue;
        for (const auto &ap : s->agents) {
            Agent *a = ap.get();
            for (const std::string &n : agent_meshes(a)) {
                auto it = meshes_.find(lower(n));
                if (it != meshes_.end()) keep_model(*it->second);
            }
            keep_tex(a->texture_override_all);
            for (const auto &kv : a->texture_overrides) keep_tex(kv.second);
            if (const PropertySetKey *k = akey(a, kTexOverrides); k && k->value.kind == MetaValue::Pairs)
                for (size_t i = 0; i + 1 < k->value.items.size(); i += 2) keep_tex(k->value.items[i + 1].s);
        }
    }
    // the pictures the kept models picked last (a chore's swap)
    std::set<const GpuTexture *> keep_tp;
    for (const GpuMesh *m : keep_m)
        for (const auto &p : m->set_pick) { keep_tp.insert(p.dt); keep_tp.insert(p.lt); keep_tp.insert(p.slow_dt); keep_tp.insert(p.slow_lt); }
    size_t freed_m = 0, freed_t = 0, kept_m = 0, kept_t = 0;
    // the GPU done with everything first (the last frame may still read what goes now)
    glFinish();
    plat_log(PLAT_LOG_INFO, "location change: freeing (%zu models, %zu pictures loaded)", meshes_.size(), textures_.size());
    for (auto it = meshes_.begin(); it != meshes_.end();) {
        if (keep_m.count(it->second.get())) { kept_m++; ++it; continue; }
        GpuMesh &m = *it->second;
        if (m.vbo[0]) glDeleteBuffers(8, m.vbo);
        if (m.ibo) glDeleteBuffers(1, &m.ibo);
        for (auto b = bone_maps_.begin(); b != bone_maps_.end();)   // (keyed by the mesh's data)
            b = b->first.first == &m.data ? bone_maps_.erase(b) : std::next(b);
        it = meshes_.erase(it);
        freed_m++;
    }
    plat_log(PLAT_LOG_INFO, "location change: models freed, now the pictures");
    for (auto it = textures_.begin(); it != textures_.end();) {
        if (keep_t.count(it->first) || keep_tp.count(&it->second) || kept_pictures_.count(it->first)) { kept_t++; ++it; continue; }
        if (it->second.id) gfx_gl_texture_free(it->second.id);
        it = textures_.erase(it);
        freed_t++;
    }
    if (freed_m || freed_t) {
        // what stays is as if it had just been loaded: the drawing's order begins again (GpuTexture::seq: a place then looks the same
        // wherever the player comes from), and a model's pictures were looked up for agents that may be gone
        for (auto &kv : meshes_) { kv.second->seq = 0; kv.second->set_pick.clear(); }
        for (auto &kv : textures_) kv.second.seq = 0;
        scenes_changed(open);   // (and what points at what is gone)
    }
    plat_log(PLAT_LOG_INFO, "location change: freed %zu models and %zu pictures (kept %zu and %zu) in %.0f ms",
             freed_m, freed_t, kept_m, kept_t, (plat_ticks_us() - t0) / 1000.0);
    return freed_m || freed_t;
}

// Worth loading before it is seen: visible, or hidden but shown by a playing chore (World::chore_shows;
// TOMI_PRELOAD_VISIBLE_ONLY=1: not): read at their first draw, the voodoo swirl held its first shot
// 186 ms on the Vita (game time 150.6 s), the lightning monkey too. (All hidden ones: the PC's
// peak 671 -> 710 MB; those of chores read so far are nearly all of them, the dialogs' read-ahead
// having read the scene's chores.)
bool Renderer::shown_sometime(Agent *a) {
    static const bool visible_only = getenv("TOMI_PRELOAD_VISIBLE_ONLY") != nullptr;
    return !hidden_now(a) || (!visible_only && w_.chore_shows(lower(a->name)));
}

bool Renderer::hidden_now(Agent *a) {
    if (a->hidden) return true;
    const PropertySetKey *rv = akey(a, kRuntimeVisible);
    return rv && rv->value.kind == MetaValue::Bool && !rv->value.i;
}

// The interface's pages that are not shown now: the menu, the inventory, a question
static bool hidden_page(const Scene *s) { return s && s->hidden && s->name.compare(0, 3, "ui_") == 0; }

void Renderer::load_ahead(const std::vector<Scene *> &scenes) {
    static const bool off = getenv("TOMI_SERIAL_LOAD") != nullptr || getenv("TOMI_NO_PRELOAD") != nullptr || data_switch("serial-load.txt");
    if (off) return;
    std::vector<Agent *> agents;
    ahead_calls_++;
    for (Scene *s : scenes) {
        if (!s) continue;
        Preload &p = preloaded_[s];
        const size_t n = s->agents.size();
        // (a scene that was not among them last time - the menu, the inventory: what it shows now was hidden
        // when it was looked at; the menu's first page held 0.4 s, its pictures read one by one)
        if (p.seen && p.seen + 1 != ahead_calls_) p.ahead = 0;
        p.seen = ahead_calls_;
        if (p.ahead == n) continue;   // (all seen; preload_scene takes the rest: new chores)
        // (the agents that came since, at the list's end: all of them were gone through again for each one that
        // a location's scripts made, one a frame - ~30 ms at the dock)
        for (size_t i = p.ahead < n ? p.ahead : n; i < n; i++)
            if (shown_sometime(s->agents[i].get())) agents.push_back(s->agents[i].get());
        p.ahead = n;
    }
    if (agents.empty()) return;
    const uint64_t t0 = plat_ticks_us();
    // how much may be on its way at once (files read, pictures unpacked: about three times this is held)
    const size_t at_once = std::clamp<size_t>(plat_heap_free() / 10, (size_t)2 << 20, (size_t)8 << 20);
    std::vector<std::string> names;
    std::set<std::string> seen;
    // the models first: they name their pictures
    for (Agent *a : agents)
        for (const std::string &n : agent_meshes(a)) {
            std::string key = lower(n);
            if (!meshes_.count(key) && seen.insert(key).second) names.push_back(std::move(key));
        }
    if (upload_wait() && !names.empty()) run_gpu_wait();
    const size_t n_meshes = names.size();
    ReadCost read;
    {
        std::vector<std::unique_ptr<GpuMesh>> made(names.size());
        load_many(w_.resources(), names, [&](size_t i, FileBytes &b) {
            if (!b.data) return;
            auto m = std::make_unique<GpuMesh>();
            m->ok = mesh_from_bytes(b.data.get(), b.size, names[i], m->data);
            b = FileBytes();
            if (m->ok) ready_mesh(m->data);
            made[i] = std::move(m);
        }, [&](size_t i) {
            if (made[i] && made[i]->ok) add_mesh(names[i], std::move(made[i]));   // (else: tried again, and told of, when it is drawn)
            made[i].reset();
            if (g_resource_load_tick) g_resource_load_tick();
        }, at_once, &read);
    }
    const uint64_t t1 = plat_ticks_us();
    // (a small thing that a script made - the glow of Guybrush's infected hand, made anew in every place - stays when the place goes: else it
    // was read again in the first picture after every loading screen, 25 - 50 ms on the Vita. TOMI_MADE_GO=1: as before)
    static const bool made_go = getenv("TOMI_MADE_GO") != nullptr;
    for (Agent *a : agents) {
        if (a->scene_props || made_go) continue;
        for (const std::string &n : agent_meshes(a)) {
            std::string key = lower(n);
            const auto it = meshes_.find(key);
            if (it == meshes_.end() || !it->second->ok || it->second->data.pos.size() > 3 * 64) continue;
            made_models_.erase(std::remove(made_models_.begin(), made_models_.end(), key), made_models_.end());
            made_models_.push_back(std::move(key));
            if (made_models_.size() > 4) made_models_.erase(made_models_.begin());
        }
    }
    // the pictures: the models' own, and those that the agents' overrides put in their place. First those of what
    // is visible now: at the dock they do not all fit into the Vita's video memory, and the rest goes to its slower
    // main memory. What the interface's hidden pages show goes there straight away: it is loaded once and stays
    seen.clear();
    std::vector<std::string> first_names, later_names, page_names;
    size_t n_pictures = 0;
    for (int later = 0; later < 3; later++)
    for (Agent *a : agents) {
        if ((hidden_page(a->scene) ? 2 : (a->scene && a->scene->hidden) || hidden_now(a) ? 1 : 0) != later) continue;
        std::vector<std::string> &list = later == 2 ? page_names : later ? later_names : first_names;
        auto want = [&](const std::string &n) {
            if (n.empty()) return;
            std::string key = lower(n);
            if (!textures_.count(key) && seen.insert(key).second) list.push_back(std::move(key));
        };
        for (const std::string &n : agent_meshes(a)) {
            auto it = meshes_.find(lower(n));
            if (it == meshes_.end() || !it->second->ok) continue;
            const bool shine = shine_used(it->second->data);
            for (const auto &set : it->second->data.sets) {
                want(set.diffuse); want(set.lightmap); want(set.env);
                if (g_relief) want(set.bump);
                if (shine) want(set.spec_map);
            }
        }
        want(a->texture_override_all);
        for (const auto &kv : a->texture_overrides) want(kv.second);
        if (const PropertySetKey *k = akey(a, kTexOverrides); k && k->value.kind == MetaValue::Pairs)
            for (size_t i = 0; i + 1 < k->value.items.size(); i += 2) want(k->value.items[i + 1].s);
    }
    const bool pvrtc = gfx_gl_has_pvrtc() != 0;
    for (const std::vector<std::string> *list : {&first_names, &later_names, &page_names}) {
        if (list->empty()) continue;
        if (upload_wait()) run_gpu_wait();
        if (list == &page_names) plat_video_ram_first(1);
        const std::vector<std::string> &pics = *list;
        n_pictures += pics.size();
        std::vector<std::unique_ptr<TextureImage>> made(pics.size());
        load_many(w_.resources(), pics, [&](size_t i, FileBytes &b) {
            auto img = std::make_unique<TextureImage>();
            if (texture_from_bytes(b.data, b.size, pics[i], *img, pvrtc)) made[i] = std::move(img);
        }, [&](size_t i) {
            if (made[i]) add_texture(pics[i], made[i].get());
            made[i].reset();
            if (g_resource_load_tick) g_resource_load_tick();
        }, at_once, &read);
        if (list == &page_names) plat_video_ram_first(0);
    }
    if (n_meshes || n_pictures) {
        plat_log(PLAT_LOG_INFO, "loaded ahead on %d cores: %zu models in %.0f ms, %zu pictures in %.0f ms (%zu agents); of that the card: %.1f MB in %zu reads, %.0f ms",
                 jobs_helpers + 1, n_meshes, (t1 - t0) / 1000.0, n_pictures, (plat_ticks_us() - t1) / 1000.0, agents.size(),
                 read.bytes / 1048576.0, read.reads, read.us / 1000.0);
        if (n_meshes + n_pictures < 40) {   // (in play: which ones, for the next log)
            std::string l;
            for (const std::vector<std::string> *v : {&names, &first_names, &later_names, &page_names})
                for (const std::string &n : *v) l += (l.empty() ? "" : " ") + n;
            plat_log(PLAT_LOG_DEBUG, "  loaded ahead: %s", l.c_str());
        }
    }
}

bool Renderer::load_later_on() {
    static const bool off = getenv("TOMI_LOAD_WHEN_SHOWN") != nullptr || getenv("TOMI_NO_PRELOAD") != nullptr ||
                            data_switch("load-when-shown.txt") || !read_ahead_thread();
    if (off || !prog_) return false;
    if (!later_) later_ = std::make_unique<LaterLoads>(w_.resources(), gfx_gl_has_pvrtc() != 0, ready_mesh);
    return true;
}

// the pictures that a model's parts name
template <class F> static void pictures_of(const MeshData &d, F &&f) {
    const bool shine = shine_used(d);
    for (const auto &set : d.sets)
        for (const std::string *n : {&set.diffuse, &set.lightmap, &set.bump, &set.env, &set.spec_map})
            if (!n->empty() && (shine || n != &set.spec_map) && (g_relief || n != &set.bump)) f(lower(*n));
}

void Renderer::keep(std::vector<std::string> scenes, const std::vector<std::string> &pictures) {
    if (!load_later_on()) return;
    later_->look_at(std::move(scenes));
    keep_names({}, std::set<std::string>(pictures.begin(), pictures.end()));
}

void Renderer::keep_names(const std::set<std::string> &models, const std::set<std::string> &pictures) {
    kept_models_.insert(models.begin(), models.end());
    kept_pictures_.insert(pictures.begin(), pictures.end());
    for (const std::string &n : models) {
        auto it = meshes_.find(n);
        if (it == meshes_.end()) later_->ask(n, true, true);
        else if (it->second->ok)
            pictures_of(it->second->data, [&](const std::string &p) { if (kept_pictures_.insert(p).second && !textures_.count(p)) later_->ask(p, false, true); });
    }
    for (const std::string &n : pictures) if (!textures_.count(n)) later_->ask(n, false, true);
}

void Renderer::load_later(const std::vector<Scene *> &open, bool loading) {
    if (later_full_ || !load_later_on()) return;
    std::vector<std::string> named = ready_chore_pictures();   // (what the chores made ready put in place of others ...
    const size_t from = swaps_from_;
    const std::set<std::string> &swaps = w_.chores_swap(swaps_from_);   // ... and those that play: a cut-scene's is not read before it starts)
    if (swaps_from_ != from) named.insert(named.end(), swaps.begin(), swaps.end());
    if (std::set<std::string> m, p; later_->named(m, p)) keep_names(m, p);
    bool work = !named.empty() || later_->waiting();
    for (Scene *s : open) work = work || (s && preloaded_[s].later < s->agents.size());
    if (!work) return;
    // (vitaGL needs some room for itself, and the next place's first pictures come before this one's are gone)
    if (plat_video_memory_free() < ((size_t)24 << 20)) {
        plat_log(PLAT_LOG_INFO, "loaded in the background: no room in the graphics memory for more");
        later_full_ = true;
        later_->drop();
        return;
    }
    const uint64_t t0 = plat_ticks_us(), most = loading ? 15000 : 3000;
    bool page = false;
    auto picture = [&](const std::string &n) {
        if (n.empty()) return;
        if (page) kept_pictures_.insert(n);
        if (!textures_.count(n)) later_->ask(n, false, page);
    };
    // what the open scenes' agents name and is not loaded: whatever is shown is (load_ahead), so these are hidden
    for (Scene *s : open) {
        if (!s) continue;
        Preload &p = preloaded_[s];
        page = hidden_page(s);   // (the interface's stay)
        for (; p.later < s->agents.size() && plat_ticks_us() - t0 < most / 3; p.later++) {
            Agent *a = s->agents[p.later].get();
            for (const std::string &n : agent_meshes(a)) {
                const std::string key = lower(n);
                auto it = meshes_.find(key);
                if (page) kept_models_.insert(key);
                if (it == meshes_.end()) later_->ask(key, true, page);   // (its pictures: when it is there)
                else if (it->second->ok) pictures_of(it->second->data, picture);
            }
            picture(lower(a->texture_override_all));
            for (const auto &kv : a->texture_overrides) picture(lower(kv.second));
            if (const PropertySetKey *k = akey(a, kTexOverrides); k && k->value.kind == MetaValue::Pairs)
                for (size_t i = 0; i + 1 < k->value.items.size(); i += 2) picture(lower(k->value.items[i + 1].s));
        }
    }
    page = false;
    for (const std::string &n : named) picture(n);
    // what has been read
    LaterLoads::Loaded l;
    while (plat_ticks_us() - t0 < most && later_->take(l)) {
        if (l.kept) plat_video_ram_first(1);
        later_bytes_ += l.bytes;
        if (static const bool ll = getenv("TOMI_LATE_LOAD_LOG") != nullptr; ll)   // debug
            plat_log(PLAT_LOG_INFO, "loaded later %s%s", l.name.c_str(), l.kept ? " (kept)" : "");
        if (l.model) {
            auto it = meshes_.find(l.name);
            const GpuMesh *g = it != meshes_.end() && it->second->ok ? it->second.get() : nullptr;
            if (it == meshes_.end()) {
                auto m = std::make_unique<GpuMesh>();
                m->ok = true;
                m->data = std::move(*l.model);
                g = add_mesh(l.name, std::move(m));
                later_models_++;
            } else {
                later_late_++;
            }
            if (g)
                pictures_of(g->data, [&](const std::string &n) {
                    if (l.kept) kept_pictures_.insert(n);
                    if (!textures_.count(n)) later_->ask(n, false, l.kept);
                });
        } else if (l.picture && !textures_.count(l.name)) {
            add_texture(l.name, l.picture.get());
            later_pictures_++;
        } else {
            later_late_++;
        }
        if (l.kept) plat_video_ram_first(0);
        l = LaterLoads::Loaded();
    }
    later_us_ += plat_ticks_us() - t0;
    if ((later_models_ || later_pictures_) && !later_->waiting()) {
        plat_log(PLAT_LOG_INFO, "loaded in the background: %zu models, %zu pictures (%.1f MB), %.0f ms of the frames' time (%zu more were shown before)",
                 later_models_, later_pictures_, later_bytes_ / 1048576.0, later_us_ / 1000.0, later_late_);
        later_models_ = later_pictures_ = later_late_ = later_bytes_ = 0;
        later_us_ = 0;
    }
}

// What the chores now playing will show (a cut-scene's things, hidden until their moment): their models and
// pictures from the chore's start on, a few milliseconds a frame, instead of all of them in the frame that shows
// them (0.38 s in a cut-scene at the dock, play6 log). TOMI_NO_PRELOAD_CHORES=1: as before.
void Renderer::preload_chores() {
    static const bool off = getenv("TOMI_NO_PRELOAD_CHORES") != nullptr || getenv("TOMI_NO_PRELOAD") != nullptr;
    if (off) return;
    const size_t from = chores_from_;
    const std::set<std::string> &names = w_.chores_show(chores_from_);
    if (chores_from_ != from)
        for (const std::string &n : names)
            if (chores_seen_.insert(n).second) chores_wait_.push_back(n);
    const uint64_t t0 = plat_ticks_us();
    auto time_left = [&] { return plat_ticks_us() - t0 < 5000; };
    while (!chores_wait_.empty() && time_left()) {
        Agent *a = w_.find_agent(chores_wait_.front());
        bool all = true;
        if (a)
            for (const std::string &n : agent_meshes(a)) {
                GpuMesh *m = mesh(n);
                if (!m) continue;
                for (const auto &set : m->data.sets) {
                    const bool shine = !set.spec_map.empty() && shine_used(m->data);
                    for (const std::string *t : {&set.diffuse, &set.lightmap, g_relief ? &set.bump : &set.env, &set.env, shine ? &set.spec_map : &set.env}) {
                        if (!(all = time_left())) break;
                        if (!t->empty()) texture(*t);
                    }
                    if (!all) break;
                }
                if (!all) break;
            }
        if (!all) return;   // (the rest of it next frame)
        chores_wait_.pop_front();
    }
}

void Renderer::preload_first(const std::vector<Scene *> &shown, const std::vector<Scene *> &hidden) {
    static const bool off = getenv("TOMI_PRELOAD_BETWEEN") != nullptr;
    if (off) return;
    for (Scene *s : shown) {
        Camera *cam = s ? s->view_camera() : nullptr;
        if (cam && cam->agent && prog_) preload_scene(*s);   // (as draw_scene)
    }
    if (prog_) preload_chores();
    preload_hidden(hidden);
    preloaded_first_ = true;
}

void Renderer::preload_scene(Scene &s) {
    Preload &p = preloaded_[&s];
    if (p.done) return;
    // (the opening: the deck's meshes and textures loaded at its first shot, game time 54 s - 1.4 s
    // and 0.4 s of draw on the Vita; earlier builds loaded them by chance, their first frame after
    // New Game looking at the whole ship)
    // All at once made the Vita's New Game load frame 3.2 -> 8.5 s long; now a budget a frame
    // (TOMI_PRELOAD_MS, default 10 ms) - the deck's first shot comes ~30 s after the load.
    static const bool off = getenv("TOMI_NO_PRELOAD") != nullptr;
    static const uint64_t budget_us = (uint64_t)(getenv("TOMI_PRELOAD_MS") ? atof(getenv("TOMI_PRELOAD_MS")) : 10.0) * 1000;
    if (off) { p.done = true; return; }
    const uint64_t t0 = plat_ticks_us();
    while (p.next < s.agents.size() && plat_ticks_us() - t0 < budget_us) {
        Agent *a = s.agents[p.next++].get();
        if (!shown_sometime(a)) continue;
        for (GpuMesh *m : agent_gpu_meshes(a)) {
            p.meshes++;
            for (const auto &set : m->data.sets) {
                if (!set.diffuse.empty() && texture(set.diffuse)) p.textures++;
                if (!set.lightmap.empty() && texture(set.lightmap)) p.textures++;
                if (g_relief && !set.bump.empty() && texture(set.bump)) p.textures++;
                if (!set.env.empty() && texture(set.env)) p.textures++;   // (the coffin monkey's reflection map)
                if (!set.spec_map.empty() && shine_used(m->data) && texture(set.spec_map)) p.textures++;
            }
        }
        // the textures its overrides put in their place (the second ship: the first's model with the
        // "deck B" textures - nine of them loaded in one frame at its first shot, 78 ms on the Vita)
        if (!a->texture_override_all.empty() && texture(a->texture_override_all)) p.textures++;
        for (const auto &kv : a->texture_overrides)
            if (!kv.second.empty() && texture(kv.second)) p.textures++;
        if (const PropertySetKey *k = akey(a, kTexOverrides); k && k->value.kind == MetaValue::Pairs)
            for (size_t i = 0; i + 1 < k->value.items.size(); i += 2)
                if (!k->value.items[i + 1].s.empty() && texture(k->value.items[i + 1].s)) p.textures++;
    }
    p.spent_us += plat_ticks_us() - t0;
    if (p.next >= s.agents.size()) {
        p.done = true;
        plat_log(PLAT_LOG_INFO, "scene %s: %zu meshes and their textures (%zu uses) loaded ahead, %.0f ms over the frames",
                 s.name.c_str(), p.meshes, p.textures, p.spent_us / 1000.0);
    }
}

void Renderer::draw_cursor(int fb_w, int fb_h, float x, float y) {
    // Inventory_SetCursor: the held item's icon (ui_item_*.d3dtx), Cursor Size pixels at the PC's
    // 1024 x 768 (scaled to the viewport's height here), placed by Cursor Offset X / Y from the
    // pointer (-24, 24 of 48: centred). The plain pointers (cursor_on / cursor_off) are not drawn.
    const World &w = w_;
    static const bool always = getenv("TOMI_CURSOR_ALWAYS") != nullptr;   // (as before: also while the scripts hide it)
    if (w.cursor_tex.compare(0, 8, "ui_item_") != 0 || (w.cursor_hidden && !always)) return;
    if (x < -0.5f || y < -0.5f || x != x || y != y) return;
    const GpuTexture *t = texture(w.cursor_tex);
    if (!t || !t->id) return;
    int vw = fb_w, vh = w.viewport_w > 0 ? fb_w * w.viewport_h / w.viewport_w : fb_h;
    if (vh > fb_h) { vh = fb_h; vw = w.viewport_h > 0 ? fb_h * w.viewport_w / w.viewport_h : fb_w; }
    const float k = (float)vh / 768.0f;
    const float size = (w.cursor_size > 0 ? w.cursor_size : 48.0f) * k;
    const float px = (fb_w - vw) * 0.5f + x * vw + w.cursor_off[0] * k;
    const float py = (fb_h - vh) * 0.5f + y * vh - w.cursor_off[1] * k;
    glUseProgram(0);
    for (int i = 0; i < 8; i++) glDisableVertexAttribArray((GLuint)i);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glActiveTexture(GL_TEXTURE0);
    gfx_gl_set_2d(fb_w, fb_h, fb_w, fb_h);
    uint8_t c[4];
    for (int i = 0; i < 4; i++) c[i] = (uint8_t)std::lround(std::clamp(w.cursor_rgba[i], 0.0f, 1.0f) * 255.0f);
    GfxVertex2D v[4] = {{px, py, 0, 0, {c[0], c[1], c[2], c[3]}},
                        {px + size, py, 1, 0, {c[0], c[1], c[2], c[3]}},
                        {px, py + size, 0, 1, {c[0], c[1], c[2], c[3]}},
                        {px + size, py + size, 1, 1, {c[0], c[1], c[2], c[3]}}};
    gfx_gl_draw_quad(t->id, v);
}

bool Renderer::draw_scene(Scene &s, int fb_w, int fb_h, bool clear) {
    ProfileScope prof("draw scenes");   // (skinning included)
    stats_ = Stats();
    drawn_.clear();
    Camera *cam = s.view_camera();
    if (!cam || !cam->agent || !prog_) return false;
    if (!preloaded_first_) preload_scene(s);
    struct InPicture { bool &on; explicit InPicture(bool &b) : on(b) { on = true; } ~InPicture() { on = false; } } in_picture(in_picture_);

    // the viewport: 4:3 (the iPad's 1024 x 768), letterboxed
    int vw = fb_w, vh = fb_w * w_.viewport_h / w_.viewport_w;
    if (vh > fb_h) { vh = fb_h; vw = fb_h * w_.viewport_w / w_.viewport_h; }
    bool dof = false;
    DofParams dp;

    // view: the camera's frame has x to the left, y up, z forward (world_to_viewport); GL's eye
    // space x right, y up, z backward
    Transform ct = world_transform(cam->agent);
    if (getenv("TOMI_CAM_LOG")) {   // debug: the camera the 3D scene is drawn with
        Vec3 fw = rotate(ct.rot, Vec3{0, 0, 1});
        plat_log(PLAT_LOG_INFO, "draw camera %s (%s) at (%.2f %.2f %.2f) forward (%.2f %.2f %.2f) fov %.2f", cam->agent->name.c_str(),
                 s.name.c_str(), ct.trans.x, ct.trans.y, ct.trans.z, fw.x, fw.y, fw.z, cam->fov);
    }
    Mat4 cam_world = from_transform(ct, {1, 1, 1});
    // inverse of a rotation + translation
    Mat4 view = Mat4::identity();
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) view.m[c * 4 + r] = cam_world.m[r * 4 + c];
    Vec3 t{-(view.m[0] * ct.trans.x + view.m[4] * ct.trans.y + view.m[8] * ct.trans.z),
           -(view.m[1] * ct.trans.x + view.m[5] * ct.trans.y + view.m[9] * ct.trans.z),
           -(view.m[2] * ct.trans.x + view.m[6] * ct.trans.y + view.m[10] * ct.trans.z)};
    view.m[12] = t.x; view.m[13] = t.y; view.m[14] = t.z;
    Mat4 flip = Mat4::identity();
    flip.m[0] = -1;
    flip.m[10] = -1;
    float vfov = cam->fov / 1.3333333730697632f * kDegToRad;
    float aspect = (float)w_.viewport_w / (float)w_.viewport_h;
    float n = cam->near_clip > 0 ? cam->near_clip : 0.01f, f = cam->far_clip > n ? cam->far_clip : 1000.0f;
    float fy = 1.0f / std::tan(vfov * 0.5f);
    Mat4 proj{};
    proj.m[0] = fy / aspect;
    proj.m[5] = fy;
    proj.m[10] = (f + n) / (n - f);
    proj.m[11] = -1;
    proj.m[14] = 2 * f * n / (n - f);
    Mat4 vp = proj * flip * view;

    // The frame's GPU work starts here, not at the scene's start: the viewport, the clear, the shader
    // values and the depth / cull state, the processor-skinned vertices' uploads - and before them,
    // once a frame, the wait for the last frame's GPU work (set_gpu_wait; the Vita's glFinish against
    // stale tiles). The lists, posing and preparing above then overlap the GPU finishing the last
    // frame; they made the wait sit before ~10-20 ms of processor work before.
    // A shader variant made current. The values that hold for the whole picture go to it when it is first used in one, and those that never
    // change at its very first use (every variant got them all for every scene, also those without a part: at the docks 29 times a frame
    // for the 4 variants in use). TOMI_SEND_ALL=1 / send-all.txt: as before
    if (++pictures_ == 0) pictures_ = 1;
    auto begin_variant = [&](int v) {
        use_variant(v);
        if (variants_[v].picture == pictures_) return;
        const bool never = variants_[v].picture == 0;
        for (Variant &o : variants_) if (o.id == variants_[v].id) o.picture = pictures_;   // (a program shared by variants: set once)
        if (never) {
            glUniform1i(u_tex_, 0);
            glUniform1i(u_lm_, 1);
            glUniform1i(u_bump_, 2);
            glUniform1i(u_env_, 3);
            glUniform1i(u_specmap_, 4);
            Vec3 light{0.35f, 0.85f, 0.4f};
            float ll = std::sqrt(light.x * light.x + light.y * light.y + light.z * light.z);
            glUniform3f(u_light_, light.x / ll, light.y / ll, light.z / ll);
            glUniform1f(u_ambient_, 0.6f);
            glUniform1f(u_lm_scale_, 2.0f);
            // the summed lights are clamped at 0 before the lightmap is added (normalmap3lights:
            // texture x (2 x lightmap x alpha + max(ambient + lights, 0))): light_islandFill's red -5
            // otherwise ate the rock island's lightmap. TOMI_NO_LIGHT_CLAMP=1: the sum unclamped
            glUniform1f(u_light_clamp_, getenv("TOMI_NO_LIGHT_CLAMP") ? 0.0f : 1.0f);
            // The PC's bump-mapped lightmap variant scales the lightmap term by dot(lookup direction,
            // bumped normal). The lookup (sBumpLightmapLookup, 256 x 256 A8R8G8B8, built by the engine:
            // "Setup Bumpmap Lookup"; captured from the real game with the oracle's draw trace) gives at
            // the lightmap's luminance a colour (r, g, b) ~ (0, 0.69, 0.69) up to luminance 0.576, tilting to (0, 0.2, 0.97);
            // the shader normalises it by its own length and uses (g, g, b): against a flat normal
            // b / |(r, g, b)|, 0.707 rising to 0.98. The rock island's lightmap (luminance ~0.2) so
            // counts at 71 %. Here every 8th entry; the bump detail itself is taken as flat. TOMI_NO_BUMP_LM=1: off.
            static const float lut[33] = {0.7072f, 0.7072f, 0.7072f, 0.7072f, 0.7072f, 0.7072f, 0.7072f, 0.7072f, 0.7072f,
                                          0.7072f, 0.7072f, 0.7072f, 0.7072f, 0.7072f, 0.7072f, 0.7072f, 0.7072f, 0.7072f,
                                          0.7072f, 0.7267f, 0.7533f, 0.782f, 0.8099f, 0.8326f, 0.8575f, 0.8771f, 0.8968f,
                                          0.9162f, 0.9325f, 0.9471f, 0.9592f, 0.9704f, 0.9793f};
            glUniform1fv(u_bumplut_, 33, lut);
        }
        glUniform1f(u_glow_out_, 0.0f);
        glUniform4f(u_spec_, 0.0f, 0.0f, 0.0f, 0.0f);
        glUniform1f(u_refl_, 0.0f);
        // depth of field: each opaque part writes its blur amount into the target's alpha (the PC's
        // scenedepthoffield pass); blended parts keep what is behind them (alpha writes masked)
        Vec3 fw = rotate(ct.rot, Vec3{0, 0, 1});
        glUniform3f(u_cam_pos_, ct.trans.x, ct.trans.y, ct.trans.z);
        glUniform3f(u_cam_fwd_, fw.x, fw.y, fw.z);
        glUniform4f(u_dofp_, dp.near_dist, dp.far_dist, dp.near_falloff > 0.001f ? dp.near_falloff : 0.001f,
                    dp.far_falloff > 0.001f ? dp.far_falloff : 0.001f);
        glUniform1f(u_dof_out_, 0.0f);
    };
    bool bound = false;   // (one of the variants is the current program)
    bool gl_begun = false;
    auto gl_begin = [&]() {
        if (gl_begun) return;
        gl_begun = true;
        run_gpu_wait();
        gfx_gl_drawing = 1;   // (no picture is handed over from here on without a wait: gfx_gl.c)
        prep_phase_ = false;
        for (GpuMesh *m : skin_uploads_) upload_skinned(*m);
        skin_uploads_.clear();
        glViewport((fb_w - vw) / 2, (fb_h - vh) / 2, vw, vh);
        // depth of field (render/dof.h): the camera's keys; only for a scene drawn first (the 3D scene)
        if (dof_on_ && clear) {
            Agent *ca = cam->agent;
            const PropertySetKey *en = key(w_, ca, "Depth Of Field Enabled");
            if (en && (en->value.kind == MetaValue::Bool || en->value.kind == MetaValue::Int) && en->value.i) {
                auto f = [&](const char *n, float d) {
                    const PropertySetKey *k = key(w_, ca, n);
                    return k && k->value.kind == MetaValue::Float ? (float)k->value.f : d;
                };
                dp.near_dist = f("Depth Of Field - Near", 0);
                dp.far_dist = f("Depth Of Field - Far", 1e6f);
                dp.near_falloff = f("Depth Of Field Fall Off - Near", 1);
                dp.far_falloff = f("Depth Of Field Fall Off - Far", 1);
                dp.clip_near = cam->near_clip > 0 ? cam->near_clip : 0.01f;
                dp.clip_far = cam->far_clip > dp.clip_near ? cam->far_clip : 1000.0f;
                if (!dof_) dof_ = std::make_unique<DepthOfField>();
                dof = dof_->begin(vw, vh);
                static float last[4] = {-1, -1, -1, -1};
                if (dof && (last[0] != dp.near_dist || last[1] != dp.far_dist || last[2] != dp.near_falloff || last[3] != dp.far_falloff)) {
                    last[0] = dp.near_dist; last[1] = dp.far_dist; last[2] = dp.near_falloff; last[3] = dp.far_falloff;
                    plat_log(PLAT_LOG_DEBUG, "depth of field %s: sharp %.2f - %.2f, fall-off %.2f / %.2f", ca->name.c_str(),
                             dp.near_dist, dp.far_dist, dp.near_falloff, dp.far_falloff);
                }
            }
        }
        if (clear) {
            glClearColor(0, 0, 0, 1);
            glClearDepth(1.0);
            glDepthMask(GL_TRUE);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        } else {
            glDepthMask(GL_TRUE);
            glClear(GL_DEPTH_BUFFER_BIT);
        }
        // (the picture's shader values: begin_variant)
        cur_variant_ = 0;
        if (send_all_values()) {
            for (int v = 9; v >= 0; v--) begin_variant(v);
            bound = true;
        }
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        // back faces: Direct3D's default (D3DRS_CULLMODE CCW) skips them for every part not marked
        // mbDoubleSided. The port drew both sides of everything: in the opening's "Deep in the
        // Caribbean" shot the camera is 285 m from the sky domes' centre, outside their 249 m - the real
        // game draws only the domes' far side, behind the island and the ship; the port drew the near
        // wall too and hid them (oracle skydomes.txt / skydometrace.txt). TOMI_CULL=off / cw / ccw.
        {
            static const char *cm = getenv("TOMI_CULL");
            static const GLenum front = cm && cm[0] == 'c' && cm[1] == 'w' ? GL_CW : GL_CCW;   // (the port's mirrored view: D3D's clockwise fronts are counter-clockwise here)
            glFrontFace(front);
            glCullFace(GL_BACK);
            glDisable(GL_CULL_FACE);
        }
        for (int k = 0; k < 5; k++) glEnableVertexAttribArray((GLuint)k);
        glEnableVertexAttribArray((GLuint)A_TAN);
    };
    // (early-sync.txt: the GPU work starts here, as before 2026-12-15)
    if (split_order()) prep_phase_ = true;
    else gl_begin();

    palettes_.clear();
    for (int k = 0; k < 6; k++) { pal_prog_[k] = 0; pal_last_[k] = -1; }   // (palette numbers start again)
    poses_.clear();
    placed_memo_.clear();
    skel_memo_.clear();
    parent_pose_memo_.clear();
    agent_ctl_built_ = false;
    gather_lights(s);
    skin_attribs_ = false;

    static const bool no_3d = getenv("TOMI_NO_3D_ALPHA") != nullptr || data_switch("no-3d-alpha.txt");
    // drawn among the see-through parts though nothing of it need be: "Render Force As Alpha" (the picture in chapter 5's rips, which
    // writes no depth: the sky came over it), or a "Render Constant Alpha" of any value (GetForceAsAlphaPass 0x2226ac)
    auto drawn_late = [&](Agent *a) {
        if (no_3d) return false;
        if (const PropertySetKey *k = akey(a, kForceAsAlpha); k && k->value.kind == MetaValue::Bool && k->value.i) return true;
        const PropertySetKey *k = akey(a, kConstAlpha);
        return k && k->value.kind == MetaValue::Float && k->value.f >= 0;
    };
    // "Render Layer" (lower first), "Render Depth Test" / "Render Depth Write" (Renderable keys):
    // interface pieces draw over lower layers, some without the depth test
    std::vector<Item> items;
    static MatRoom mats;   // (the items' matrices)
    mats.clear();
    // room for the biggest list so far at once (the opening's deck: ~360 items of ~170 bytes, moved
    // ~9 times as the list grew). TOMI_ITEMS_GROW=1: grown as needed, as before
    static size_t items_peak = 0;
    static const bool items_grow = getenv("TOMI_ITEMS_GROW") != nullptr;
    if (!items_grow) items.reserve(items_peak);
    // a part's textures (the scripts' and the agent's overrides, a chore's swap) and its entry in the
    // chores' texture table: worked out as the list's item is made, while its agent, mesh and part
    // are fresh in the cache - in the preparation below, the first to touch them again, they cost the
    // Vita a fetch from memory each (TOMI_TEX_AT_COLLECT=1: worked out there, as before)
    // the agent's part of the pick (the same for all its parts): its override lists empty, and its
    // "Render Texture Overrides" key
    // xf_own: the chores' texture table has entries of this agent's own ("<agent>|<texture>"); fp: the
    // fingerprint of the agent's names the overridden way reads (once per agent, not per part:
    // the second pirate ship's 16 overrides were read for each of its 62 parts)
    // TOMI_PICK_PER_PART=1: both per part, as before
    struct AgentTex { const PropertySetKey *rto = nullptr; bool lists_empty = true; bool xf_own = true; uint64_t fp = 0; };
    static const bool pick_per_part = getenv("TOMI_PICK_PER_PART") != nullptr;
    auto agent_tex = [&](Agent *a) {
        AgentTex t;
        t.lists_empty = a->texture_override_all.empty() && a->texture_overrides.empty();
        if (t.lists_empty) t.rto = akey(a, kTexOverrides);   // (kept between frames per agent)
        if (pick_per_part) return t;
        t.xf_own = false;
        const std::string &an = a->name;
        for (const auto &kv : w_.tex_xforms) {
            const std::string &k = kv.first;
            if (k.size() <= an.size() || k[an.size()] != '|') continue;
            size_t i = 0;
            while (i < an.size() && k[i] == (char)std::tolower((unsigned char)an[i])) i++;
            if (i == an.size()) { t.xf_own = true; break; }
        }
        uint64_t fp = 1469598103934665603ull;
        auto mixb = [&](const void *d, size_t n) {
            const unsigned char *c = (const unsigned char *)d;
            for (size_t i = 0; i < n; i++) fp = (fp ^ c[i]) * 1099511628211ull;
        };
        auto mixs = [&](const std::string &x) { const size_t n = x.size(); mixb(&n, sizeof n); mixb(x.data(), n); };
        mixs(a->texture_override_all);
        { const size_t n = a->texture_overrides.size(); mixb(&n, sizeof n); }
        for (const auto &kv : a->texture_overrides) { mixs(kv.first); mixs(kv.second); }
        const PropertySetKey *rk = t.rto;
        mixb(&rk, sizeof rk);
        if (rk) {
            mixb(&rk->value.kind, sizeof rk->value.kind);
            const size_t n = rk->value.items.size();
            mixb(&n, sizeof n);
            for (const auto &v : rk->value.items) mixs(v.s);
        }
        t.fp = fp;
        return t;
    };
    // fast_only (the helper cores' part list): only what the part remembers - the slow way (overrides,
    // a swap, a first time: it may load a texture) is left pending for this thread
    auto pick_tex = [&](const Item &it, const AgentTex &at, bool fast_only = false) -> TexPick {
        TexPick r;
        if (!fast_only) g_pick_n++;
        const GpuTexture *&dt = r.dt, *&lt = r.lt;
        const MeshData::Set &set = *it.set;
        size_t set_index = (size_t)(it.set - it.m->data.sets.data());
        // debug: TOMI_SKIP_SET=agent:n - that agent's part n is not drawn
        if (static const char *ss = getenv("TOMI_SKIP_SET"); ss) {
            static const std::string spec = ss;
            const size_t c = spec.find(':');
            if (c != std::string::npos && lower(it.agent->name) == lower(spec.substr(0, c)) &&
                (int)set_index == atoi(spec.c_str() + c + 1)) { r.skip = true; return r; }
        }
        const PropertySetKey *rto = at.rto;
        if (it.m->set_pick.size() != it.m->data.sets.size()) it.m->set_pick.assign(it.m->data.sets.size(), {});
        GpuMesh::SetPick &sp = it.m->set_pick[set_index];
        // a chore's texture swap (TexXform::replace) for this part's texture; the same entry gives its
        // transform below (looked up once per draw: the table is keyed by name)
        const TexXform *&txf = r.txf;
        if (!w_.tex_xforms.empty() && !set.diffuse.empty()) {
            static const bool xf_every = getenv("TOMI_TEXXF_EVERY_DRAW") != nullptr;
            const size_t gen = w_.tex_xforms.size() + 1;
            if (!xf_every && !at.xf_own) {   // no entries of its own: the texture's, whichever agent
                if (sp.bare_gen != gen) {
                    auto tx = w_.tex_xforms.find(set.diffuse_lower);
                    sp.bare_txf = tx != w_.tex_xforms.end() ? &tx->second : nullptr;
                    sp.bare_gen = gen;
                    if (!fast_only) g_pick_xf++;
                }
                txf = sp.bare_txf;
            } else if (!xf_every && sp.xf_gen == gen && sp.xf_agent == it.agent) {
                txf = sp.txf;
            } else {
                // this agent's entry ("<agent>|<texture>", chore_play.cpp apply_tex), else the texture's
                std::string key = lower(it.agent->name);
                key += '|';
                key += set.diffuse_lower;
                auto tx = w_.tex_xforms.find(key);
                if (tx == w_.tex_xforms.end()) tx = w_.tex_xforms.find(set.diffuse_lower);
                if (tx != w_.tex_xforms.end()) txf = &tx->second;
                if (!fast_only) g_pick_xf++;
                sp.xf_gen = gen;
                sp.xf_agent = it.agent;
                sp.txf = txf;
            }
        }
        const std::string *swap = txf && !txf->replace.empty() ? &txf->replace : nullptr;
        bool plain = !swap && at.lists_empty &&
                     !(rto && rto->value.kind == MetaValue::Pairs && !rto->value.items.empty());
        if (plain && sp.tex_done) {
            dt = sp.dt;
            lt = sp.lt;
        } else {
            if (fast_only) { r.pending = true; return r; }
            g_pick_slow++;
            // the fingerprint of what the overridden way reads (the part's own names are fixed)
            static const bool slow_every = getenv("TOMI_TEX_SLOW_EVERY_DRAW") != nullptr;
            uint64_t fp = pick_per_part ? 1469598103934665603ull : at.fp;
            auto mixb = [&](const void *d, size_t n) {
                const unsigned char *c = (const unsigned char *)d;
                for (size_t i = 0; i < n; i++) fp = (fp ^ c[i]) * 1099511628211ull;
            };
            auto mixs = [&](const std::string &x) { const size_t n = x.size(); mixb(&n, sizeof n); mixb(x.data(), n); };
            mixb(&plain, sizeof plain);
            mixb(&swap, sizeof swap);
            if (swap) mixs(*swap);
            if (pick_per_part) {
            mixs(it.agent->texture_override_all);
            { const size_t n = it.agent->texture_overrides.size(); mixb(&n, sizeof n); }
            for (const auto &kv : it.agent->texture_overrides) { mixs(kv.first); mixs(kv.second); }
            const PropertySetKey *rk = rto ? rto : nullptr;
            mixb(&rk, sizeof rk);
            if (rk) {
                mixb(&rk->value.kind, sizeof rk->value.kind);
                const size_t n = rk->value.items.size();
                mixb(&n, sizeof n);
                for (const auto &v : rk->value.items) mixs(v.s);
            }
            }
            if (!slow_every && rto && sp.slow_agent == it.agent && sp.slow_fp == fp) {
                if (sp.slow_skip) { r.skip = true; return r; }
                dt = sp.slow_dt;
                lt = sp.slow_lt;
            } else {
            std::string diffuse = swap ? *swap : set.diffuse;
            bool done = false;
            if (!it.agent->texture_override_all.empty()) { diffuse = it.agent->texture_override_all; done = true; }
            else if (!it.agent->texture_overrides.empty()) {
                auto ov = it.agent->texture_overrides.find(lower(diffuse));
                if (ov != it.agent->texture_overrides.end()) { diffuse = ov->second; done = true; }
            }
            if (!done)
                if (const PropertySetKey *k = rto ? rto : key(w_, it.agent, "Render Texture Overrides"); k && k->value.kind == MetaValue::Pairs)
                    for (size_t i = 0; i + 1 < k->value.items.size(); i += 2)
                        if (lower(k->value.items[i].s) == lower(diffuse)) { diffuse = k->value.items[i + 1].s; break; }
            if (rto) { sp.slow_agent = it.agent; sp.slow_fp = fp; sp.slow_skip = diffuse.empty() && !set.diffuse.empty(); }
            if (diffuse.empty() && !set.diffuse.empty()) { r.skip = true; return r; }   // overridden with nothing: not drawn
            if (static const char *pl = getenv("TOMI_TEX_PICK_LOG"); pl && it.agent->name == pl) {   // debug: the part's texture
                static std::set<std::string> seen;
                std::string k = set.diffuse + " -> " + diffuse + (swap ? " (swap " + *swap + ")" : std::string());
                if (seen.insert(k).second) plat_log(PLAT_LOG_INFO, "tex pick %s: %s", pl, k.c_str());
            }
            dt = texture(diffuse);
            lt = texture(set.lightmap);
            if (rto) { sp.slow_dt = dt; sp.slow_lt = lt; }
            if (plain) {
                sp.dt = dt;
                sp.lt = lt;
                sp.tex_done = true;
            }
            }
        }
        if (!dt && tt_env_untextured()) {   // debug: parts drawn without a texture (white)
            static std::set<std::string> seen;
            std::string k = it.agent->name + " / " + it.m->data.name + " #" + std::to_string(set_index);
            if (seen.insert(k).second)
                plat_log(PLAT_LOG_INFO, "untextured: %s (diffuse '%s', lightmap '%s', alpha mode %d)", k.c_str(),
                         set.diffuse.c_str(), set.lightmap.c_str(), set.alpha_mode);
        }
        return r;
    };
    static const bool tex_at_collect = getenv("TOMI_TEX_AT_COLLECT") != nullptr;
    uint64_t t_items = profile_now_us();
    // test: fine-timers.txt in the data folder (or TOMI_FINE_TIMERS): the list's parts timed apart
    // ("dl ..."), to find on the Vita where its time goes (the timing itself costs a little)
    static const bool fine = [] {
        if (getenv("TOMI_FINE_TIMERS")) return true;
        PlatFile *f = plat_file_open("fine-timers.txt");
        if (f) plat_file_close(f);
        return f != nullptr;
    }();
    uint64_t f_pre = 0, f_place = 0, f_cull = 0, f_parts = 0;
    g_piece_timers = fine;
    if (fine) {
        static unsigned calls = 0;
        if (++calls % 60 == 0) {
            plat_log(PLAT_LOG_INFO, "tex picks (last 60 scenes): %u, slow %u, table lookups %u (table %zu), agent-key rebuilds %u",
                     g_pick_n, g_pick_slow, g_pick_xf, w_.tex_xforms.size(), g_akey_rebuild);
            g_pick_n = g_pick_slow = g_pick_xf = g_akey_rebuild = 0;
            const unsigned what = g_pose_longest_what.load();
            plat_log(PLAT_LOG_INFO, "pose batches (last 60 scenes): %u, pieces %u, longest whole pose %u us (%u layers, %u bones, %u look-ats; "
                     "longest look-at step %u us); helpers busy %u %u %u us, naps %u",
                     g_pose_batches.load(), g_pose_pieces.load(), g_pose_longest_us.load(), what >> 20, (what >> 8) & 4095, what & 255,
                     g_pose_look_us.load(), jobs_busy_us[0], jobs_busy_us[1], jobs_busy_us[2], jobs_naps);
            plat_log(PLAT_LOG_INFO, "pose pieces (last 60 scenes, us): whole %u, read %u, mix %u, finish %u, palette %u; waiting for "
                     "needed pieces %u", g_piece_us[0].load(), g_piece_us[1].load(), g_piece_us[2].load(), g_piece_us[3].load(),
                     g_piece_us[4].load(), g_piece_dep_us.load());
            for (auto &u : g_piece_us) u = 0;
            g_piece_dep_us = 0;
            g_pose_look_us = 0;
            g_pose_batches = 0;
            g_pose_pieces = 0;
            g_pose_longest_us = 0;
            jobs_busy_us[0] = jobs_busy_us[1] = jobs_busy_us[2] = 0;
            jobs_naps = 0;
        }
    }
    // a model's sphere for the view test, once: its box's; none for a model with parts moved by a transform of their own, or without a box
    auto check_cull = [](GpuMesh *m) {
        m->cull_checked = true;
        const Vec3 &b0 = m->data.box_min, &b1 = m->data.box_max;
        Vec3 e = b1 - b0;
        m->cull_never = !(e.x > 0 || e.y > 0 || e.z > 0);
        for (const auto &st : m->data.sets) {
            const Transform &l = st.local;
            if (std::fabs(l.trans.x) + std::fabs(l.trans.y) + std::fabs(l.trans.z) > 1e-4f ||
                std::fabs(l.rot.x) + std::fabs(l.rot.y) + std::fabs(l.rot.z) > 1e-4f) m->cull_never = true;
        }
        m->cull_c = (b0 + b1) * 0.5f;
        m->cull_r = std::sqrt(e.x * e.x + e.y * e.y + e.z * e.z) * 0.5f * (m->data.skinned ? 1.5f : 1.0f);
    };
    // An agent whose placement needs a pose not ready yet (hanging on a bone of a skinned agent whose
    // pose is still waiting for the helper threads or not made yet - Elaine's rope on her root - or
    // sharing such an agent's skeleton) is set aside the moment that shows, and taken after the
    // first pass's poses are mixed: the pose is not mixed on this core in the middle of the list.
    // Only those few wait (a whole second pass with a test on every agent was slower: run r21).
    // TOMI_NO_LATE_ATTACHED=1: as before.
    static const bool no_late = getenv("TOMI_NO_LATE_ATTACHED") != nullptr;
    auto pose_waits = [&](Agent *p) {   // would placing (or sharing) p's pose mix one here, now?
        const SkeletonData *skel = agent_skeleton(p);
        if (!skel) return false;
        auto it = poses_.find(std::make_pair(p, skel));
        if (it == poses_.end()) {   // not posed yet: only a skinned agent gets one
            for (GpuMesh *m : agent_gpu_meshes(p)) if (m->data.skinned) return true;
            return false;
        }
        for (const auto &j : g_pose_jobs) if (j.out == &it->second) return true;   // its job not run yet
        return false;
    };
    auto must_wait = [&](Agent *a, Agent *pose_agent) {
        if (no_late || !jobs_on()) return false;
        if (pose_agent != a && pose_waits(pose_agent)) return true;
        int depth = 0;
        for (Agent *x = pose_agent; x && x->parent && depth < 16; x = x->parent, depth++)
            if (x->attach_node && pose_waits(x->parent)) return true;
        return false;
    };
    // The meshes' parts (their matrices, the item, the texture they remember) are made on the helper
    // cores after the agents' list: this thread kept the agents (visibility, placement, poses - those
    // may load and post GPU work), a slot per part, in order. A mesh's slots all go to one core (its
    // remembered textures are the mesh's, shared by agents); what must load comes back to this thread.
    // 2.7 of the beach's 7.6 ms list on the Vita (2026-12-21, fine-timers "dl parts").
    // OFF unless parts-cores.txt / TOMI_PARTS_CORES=1: on the Vita the beach's parts took 4.3 ms
    // this way against 2.2 ms on this thread (2026-12-21) - the helpers share cores 1 - 2 with the
    // update, which runs beside the drawing, so there was no spare core to take them.
    static const bool parts_cores = getenv("TOMI_PARTS_CORES") || data_switch("parts-cores.txt");
    struct PartJob { size_t base; GpuMesh *m; Agent *a; Mat4 model; float depth; int layer; bool dtest, dwrite; float calpha; int pal; AgentTex at; Transform stood; bool late; };
    static std::vector<PartJob> part_jobs;
    part_jobs.clear();
    std::vector<Agent *> late;
    // ---- the kept list (KeptPart, above) ----
    const bool kept = kept_list_on() && !keep_drawn_ && !s.marks_behind && !s.marks.empty() && s.marks.size() == s.agents.size();
    KeptScene *ks = nullptr;
    static std::vector<LightBlock> kept_blocks;   // this picture's light sets
    std::vector<size_t> late_at;                  // (late: their places in the scene)
    std::vector<KeptPart *> now_opaque, now_blended;
    bool kept_glow = false, kept_sel = false;
    unsigned n_made = 0, n_placed = 0, n_picked = 0;   // (fine-timers.txt: agents looked at anew, and placed anew; light sets chosen anew)
    // the view's six planes, as sphere_in_view and box_in_view make them for every model
    float plane[6][5];
    if (kept) {
        std::unique_ptr<KeptScene> &slot = kept_[&s];
        if (!slot) slot = std::make_unique<KeptScene>();
        ks = slot.get();
        if (ks->look.size() != s.agents.size()) {
            ks->look.resize(s.agents.size(), 0);
            ks->agents.resize(s.agents.size());
        }
        ks->picture++;
        kept_blocks.clear();
        // where the lights stand, and what they reach: while that stays, so does every part's choice of them
        if (ks->lights_gen == 0 || ks->lights_changes != lights_of_->changes || ks->by_radius != light_radius_distances_ || ks->picks.size() > 1024) {
            uint64_t sig = 0x84222325cbf29ce4ull;
            auto mix = [&](uint64_t v) { sig = (sig ^ v) * 0x9E3779B97F4A7C15ull; sig ^= sig >> 29; };
            auto mixf = [&](float f) { f += 0.0f; uint32_t u; memcpy(&u, &f, 4); mix(u); };
            mix(lights_.size() * 2 + (light_radius_distances_ ? 1 : 0));
            for (const Light &l : lights_) {
                mix((uint64_t)l.type * 4 + (l.on_lightmap ? 2 : 0) + (l.color.x <= 0 && l.color.y <= 0 && l.color.z <= 0 ? 1 : 0));
                mixf(l.pos.x); mixf(l.pos.y); mixf(l.pos.z); mixf(l.min_dist); mixf(l.inv_range); mixf(l.reach);
                for (uint64_t g : l.groups) mix(g);
            }
            ks->lights_changes = lights_of_->changes;
            ks->by_radius = light_radius_distances_;
            if (sig != ks->lights_sig || ks->lights_gen == 0 || ks->picks.size() > 1024) {
                ks->lights_sig = sig;
                ks->lights_gen++;
                ks->picks.clear();
            }
        }
        for (int i = 0; i < 6; i++) {
            const int k = i / 2, sg = i & 1 ? 1 : -1;
            float *p = plane[i];
            for (int j = 0; j < 4; j++) p[j] = vp.m[3 + 4 * j] + sg * vp.m[k + 4 * j];
            p[4] = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
        }
    }
    auto sphere_seen = [&](float x, float y, float z, float r) {
        for (const float *p : plane) if (p[4] > 0 && p[0] * x + p[1] * y + p[2] * z + p[3] < -r * p[4]) return false;
        return true;
    };
    auto box_seen = [&](const float *mm, const Vec3 &b0, const Vec3 &b1) {
        float cx[8], cy[8], cz[8];
        for (int k = 0; k < 8; k++) {
            const float x = k & 1 ? b1.x : b0.x, y = k & 2 ? b1.y : b0.y, z = k & 4 ? b1.z : b0.z;
            cx[k] = mm[0] * x + mm[4] * y + mm[8] * z + mm[12];
            cy[k] = mm[1] * x + mm[5] * y + mm[9] * z + mm[13];
            cz[k] = mm[2] * x + mm[6] * y + mm[10] * z + mm[14];
        }
        for (const float *p : plane) {
            int k = 0;
            while (k < 8 && p[0] * cx[k] + p[1] * cy[k] + p[2] * cz[k] + p[3] < 0) k++;
            if (k == 8) return false;
        }
        return true;
    };
    // an agent's entry for its keys' values now (null: nothing of it is drawn), its models made anew when they, or their pictures, are
    // others. The same tests as in the list below, which says why each
    auto keep_look = [&](Agent *a, std::unique_ptr<KeptAgent> &entry, uint32_t dress) {
        const PropertySetKey *rv = a->hidden ? nullptr : akey(a, kRuntimeVisible);
        if (a->hidden || (rv && rv->value.kind == MetaValue::Bool && !rv->value.i)) { entry.reset(); return; }
        if (!entry || entry->dress != dress) {
            entry.reset();
            const std::vector<GpuMesh *> &gmeshes = agent_gpu_meshes(a);
            if (gmeshes.empty()) return;
            entry = std::make_unique<KeptAgent>();
            entry->a = a;
            entry->dress = dress;
            entry->shadow = a->name.size() > 7 && a->name.compare(a->name.size() - 7, 7, "_shadow") == 0;
            if (const PropertySetKey *k = akey(a, kShareSkeleton); k && !k->value.s.empty()) entry->shares = true;
            entry->meshes.resize(gmeshes.size());
            for (size_t i = 0; i < gmeshes.size(); i++) entry->meshes[i].m = gmeshes[i];
        }
        KeptAgent &e = *entry;
        e.redo = true;
        e.facing = false;
        e.scale = {1, 1, 1};
        int layer = 0;
        bool depth_test = true, depth_write = true;
        float alpha = 1;
        if (const PropertySetKey *k = akey(a, kCameraFacing); k && k->value.kind == MetaValue::Bool && k->value.i) e.facing = true;
        e.always = never_left_out(akey(a, kCull));
        if (const PropertySetKey *k = akey(a, kAxisScale); k && k->value.items.size() >= 3)
            e.scale = {(float)k->value.items[0].f, (float)k->value.items[1].f, (float)k->value.items[2].f};
        if (const PropertySetKey *k = akey(a, kGlobalScale); k && k->value.kind == MetaValue::Float && k->value.f > 0) e.scale = e.scale * (float)k->value.f;
        if (const PropertySetKey *k = akey(a, kLayer)) layer = (int)k->value.i;
        if (const PropertySetKey *k = akey(a, kDepthTest); k && k->value.kind == MetaValue::Bool) depth_test = k->value.i != 0;
        if (const PropertySetKey *k = akey(a, kDepthWrite); k && k->value.kind == MetaValue::Bool) depth_write = k->value.i != 0;
        if (const PropertySetKey *k = akey(a, kConstAlpha); k && k->value.kind == MetaValue::Float && k->value.f >= 0) alpha = k->value.f > 1 ? 1.0f : (float)k->value.f;
        const bool late = drawn_late(a);
        if (layer == e.layer && depth_test == e.depth_test && depth_write == e.depth_write && alpha == e.alpha && late == e.late) return;
        e.late = late;
        e.layer = layer;
        e.depth_test = depth_test;
        e.depth_write = depth_write;
        e.alpha = alpha;
        e.clear = alpha <= 0.001f;
        for (KeptMesh &km : e.meshes)
            for (KeptPart &p : km.parts) {
                const int mode = p.it.set->alpha_mode;
                p.it.layer = layer;
                p.it.depth_test = depth_test;
                p.it.depth_write = depth_write;
                p.it.alpha = p.in.calpha = alpha;
                p.it.blend = mode == 1 || mode == 2 || mode >= 5 || alpha < 1 || late;
                p.settled = false;
            }
    };
    // a model's parts, when it comes into view: their matrices, their pictures
    auto kept_parts = [&](KeptAgent &e, KeptMesh &km) {
        GpuMesh *m = km.m;
        Agent *a = e.a;
        const AgentTex at = agent_tex(a);
        const PropertySetKey *lg = akey(a, kLightingGroups);
        km.ready = true;
        km.tex_names = w_.tex_xform_names;
        km.parts.clear();
        km.parts.reserve(m->data.sets.size());
        km.own.resize(m->data.sets.size() * 2);
        ks->sorted = false;
        for (size_t i = 0; i < m->data.sets.size(); i++) {
            const MeshData::Set &set = m->data.sets[i];
            if (!a->hidden_textures.empty() && !set.diffuse.empty() &&
                std::binary_search(a->hidden_textures.begin(), a->hidden_textures.end(), crc64(lower(set.diffuse)))) continue;
            km.parts.emplace_back();
            KeptPart &p = km.parts.back();
            const Transform &sl = set.local;
            p.on_bone = set.rigid_bone && !m->data.skinned;
            if (p.on_bone || !(sl.rot.x == 0 && sl.rot.y == 0 && sl.rot.z == 0 && sl.rot.w == 1 && sl.trans.x == 0 && sl.trans.y == 0 && sl.trans.z == 0))
                p.own = &km.own[i * 2];
            const bool blend = set.alpha_mode == 1 || set.alpha_mode == 2 || set.alpha_mode >= 5 || e.alpha < 1 || e.late;
            p.it = Item{m, &set, p.own ? p.own : &e.model, p.own ? p.own + 1 : &e.mvp, 0.0f, blend, a, e.layer, e.depth_test, e.depth_write, e.alpha, -1, {}};
            p.it.tex = pick_tex(p.it, at);
            if (p.it.tex.txf) p.swap = p.it.tex.txf->replace;
            p.in = Inst{};
            p.in.it = &p.it;
            p.in.light = -1;
            p.in.tm[0] = p.in.tm[3] = 1;
            p.in.calpha = e.alpha;
            p.in.use_lm = p.it.tex.lt && !set.self_lit;
            p.glows = set.glow > 0;
            p.group = set.lighting_group;
            if (lg && lg->value.kind == MetaValue::Pairs)
                for (size_t k = 0; k + 1 < lg->value.items.size(); k += 2)
                    if ((uint64_t)lg->value.items[k].i == set.diffuse_crc) { p.group = (uint64_t)lg->value.items[k + 1].i; break; }
        }
    };
    // a part's settings for its draw call, from its pictures, matrix and light set (as the collection below finds them, with the reasons)
    auto settle = [&](KeptPart &p) {
        const Item &it = p.it;
        const MeshData::Set &set = *it.set;
        Inst &in = p.in;
        in.dt = it.tex.dt;
        in.lt_bind = it.tex.lt;
        int mode = set.alpha_mode;
        if (mode >= 1 && mode <= 3 && !set.vertex_alpha && !(in.dt && in.dt->alpha)) mode = 0;
        if (it.alpha < 1 && (mode == 0 || mode == 3)) mode = 1;
        in.mode = mode;
        in.ref = (mode == 2 || mode == 3 || !(mode == 0 || mode == 1 || (mode >= 5 && mode <= 9))) ? 0.5f : 0.0f;
        p.gone = it.tex.skip;
        int cull = 0;
        if (!set.double_sided) {
            const float *mm = it.model->m;
            const float det = mm[0] * (mm[5] * mm[10] - mm[6] * mm[9]) - mm[4] * (mm[1] * mm[10] - mm[2] * mm[9]) +
                              mm[8] * (mm[1] * mm[6] - mm[2] * mm[5]);
            cull = det < 0 ? 2 : 1;
            if (set.alpha_mode == 9 && mm[0] > 0 && mm[5] < 0) p.gone = true;   // (the vignette's fourth panel)
        }
        in.state = ((mode + 16) * 4 + (it.depth_test ? 2 : 0) + (it.depth_write ? 1 : 0)) * 4 + cull;
        in.lit = p.pick >= 0;
        in.lm_add = in.lit && in.use_lm;
        in.bumped = (in.lm_add || (in.lit && relief_all())) && !set.bump.empty();
        in.bt = in.bumped && g_relief ? texture(set.bump) : nullptr;
        in.bumped = in.bumped && (in.bt || !g_relief);
        in.effect = (uint32_t)in.state << 8 | (in.ref > 0 ? 1u : 0u) << 7 | (in.lit ? 1u : 0u) << 6 | (in.lm_add ? 1u : 0u) << 5 |
                    (in.bumped ? 1u : 0u) << 4 | (in.use_lm ? 1u : 0u) << 3 | (it.palette >= 0 ? 1u : 0u) << 2;
        const uint64_t layer = (uint64_t)((int64_t)it.layer + 0x40000000), o1 = it.blend ? layer << 32 : layer << 32 | in.effect,
                       o2 = (uint64_t)(in.dt ? in.dt->seq : 0) << 42 | (uint64_t)(in.lt_bind ? in.lt_bind->seq : 0) << 21 | it.m->seq;
        if (o1 != p.order1 || o2 != p.order2) ks->sorted = false;
        p.order1 = o1;
        p.order2 = o2;
        p.settled = true;
    };
    // one agent of the scene; false: it waits for another's pose (`late`)
    auto keep_agent = [&](size_t ai, int phase) {
        Agent *a = s.agents[ai].get();
        const Scene::AgentMark &mark = s.marks[ai];
        std::unique_ptr<KeptAgent> &entry = ks->agents[ai];
        if (a == cam->agent) return true;
        auto hidden_shadow = [&] { return a->parent && a->parent->hidden && a->name == a->parent->name + "_shadow"; };
        if (ks->look[ai] != mark.look) {
            if (!a->hidden && hidden_shadow()) return true;   // (looked at when it is shown)
            keep_look(a, entry, mark.dress);
            ks->look[ai] = mark.look;
            n_made++;
        }
        if (!entry) return true;
        KeptAgent &e = *entry;
        if (e.shadow && hidden_shadow()) return true;
        // where it stands
        const bool moved = e.place != mark.place;
        if (moved) {
            e.redo = true;
            e.on_bone = false;
            int depth = 0;
            for (Agent *x = a; x && x->parent && depth <= 16; x = x->parent, depth++) if (x->attach_node) { e.on_bone = true; break; }
        }
        Agent *pose_agent = a;
        if (e.shares)
            if (const PropertySetKey *sk = akey(a, kShareSkeleton); sk && !sk->value.s.empty())
                if (Agent *sh = w_.find_agent(sk->value.s); sh && sh != a) pose_agent = sh;
        if (e.on_bone || e.shares) {
            if (phase == 0 && must_wait(a, pose_agent)) return false;
            const Transform t = placed(pose_agent);
            if (memcmp(&t, &e.stood, sizeof t) != 0) { e.stood = t; e.redo = true; }
        } else if (moved) {
            e.stood = placed(a);
        }
        e.place = mark.place;
        if (e.clear) return true;
        const bool fresh = e.redo || e.facing;
        e.redo = false;
        if (fresh) {
            Transform t = e.stood;
            if (e.facing) t.rot = normalized(ct.rot * Quat{0, 1, 0, 0});
            e.model = from_transform(t, e.scale);
            n_placed++;
        }
        const float away = to_local(ct, e.stood.trans).z;
        bool any = false, have_mvp = false;
        for (KeptMesh &km : e.meshes) {
            GpuMesh *m = km.m;
            if (fresh) { km.sphere = false; km.moved = true; }
            if (!m->cull_never && !e.always) {
                if (!m->cull_checked) check_cull(m);
                if (!m->cull_never) {
                    const bool rigid = !m->data.skinned && !m->data.sets.empty() && m->data.sets.front().rigid_bone;
                    if (!km.sphere) {
                        const float *mm = e.model.m;
                        const Vec3 c = m->cull_c;
                        km.x = mm[0] * c.x + mm[4] * c.y + mm[8] * c.z + mm[12];
                        km.y = mm[1] * c.x + mm[5] * c.y + mm[9] * c.z + mm[13];
                        km.z = mm[2] * c.x + mm[6] * c.y + mm[10] * c.z + mm[14];
                        float sc = 0;
                        for (int col = 0; col < 3; col++)
                            sc = std::max(sc, std::sqrt(mm[col * 4] * mm[col * 4] + mm[col * 4 + 1] * mm[col * 4 + 1] + mm[col * 4 + 2] * mm[col * 4 + 2]));
                        km.r = rigid ? std::max(m->cull_r, 2.5f) * sc : m->cull_r * sc;
                        km.sphere = true;
                    }
                    if (!sphere_seen(km.x, km.y, km.z, km.r) || (!rigid && !m->data.skinned && !box_seen(e.model.m, m->data.box_min, m->data.box_max))) {
                        stats_.culled++;
                        continue;
                    }
                }
            }
            int pal = -1;
            if (m->data.skinned) {
                if (m->gpu_skin) {
                    palettes_.emplace_back();
                    pal = (int)palettes_.size() - 1;
                    skin(*m, pose_agent, &palettes_.back());
                    if (palettes_.back().empty()) pal = -1;
                } else {
                    skin(*m, pose_agent, nullptr);
                }
                stats_.skinned++;
            }
            stats_.meshes++;
            any = true;
            if (!km.ready || km.tex_names != w_.tex_xform_names) { kept_parts(e, km); km.moved = true; }
            if (!have_mvp) { e.mvp = vp * e.model; have_mvp = true; }
            for (KeptPart &p : km.parts) {
                if (p.own) {
                    const MeshData::Set &set = *p.it.set;
                    if (p.on_bone) {
                        Transform bd;
                        p.own[0] = bone_delta(pose_agent, set.rigid_bone, bd) ? e.model * from_transform(bd, {1, 1, 1}) * from_transform(set.local, {1, 1, 1})
                                                                              : e.model * from_transform(set.local, {1, 1, 1});
                    } else if (km.moved) {
                        p.own[0] = e.model * from_transform(set.local, {1, 1, 1});
                    }
                    p.own[1] = vp * p.own[0];
                }
                bool again = !p.settled || km.moved || p.on_bone || (pal >= 0) != (p.it.palette >= 0);   // (its matrix: which side is seen)
                p.it.palette = pal;
                p.it.depth = away;
                if (const TexXform *x = p.it.tex.txf) {   // what the chores do to its picture
                    if (x->replace != p.swap) {
                        p.swap = x->replace;
                        p.it.tex = pick_tex(p.it, agent_tex(a));
                        p.in.use_lm = p.it.tex.lt && !p.it.set->self_lit;
                        p.lights_at = 0;
                        again = true;
                    }
                    x->matrix(p.in.tm, p.in.to);
                    p.in.calpha = p.it.alpha * x->alpha;
                }
                // its light set
                if (p.lights_at != ks->lights_gen || again) {
                    const Vec3 at = light_origin() ? Vec3{p.it.model->m[12], p.it.model->m[13], p.it.model->m[14]} : light_place(e.stood, *p.it.set);
                    if (p.lights_at != ks->lights_gen || !(at.x == p.at.x && at.y == p.at.y && at.z == p.at.z)) {
                        const int was = p.pick;
                        p.pick = pick_lights(*ks, p, at);
                        p.at = at;
                        p.lights_at = ks->lights_gen;
                        again = again || (was >= 0) != (p.pick >= 0);
                        n_picked++;
                    }
                }
                if (again) settle(p);
                kept_glow = kept_glow || p.glows;
                if (p.gone) continue;
                if (p.pick >= 0) {
                    KeptScene::Pick &k = ks->picks[(size_t)p.pick];
                    if (k.made != ks->picture) {   // (its colours: anew for each picture)
                        k.made = ks->picture;
                        k.block = (int)kept_blocks.size();
                        kept_blocks.emplace_back();
                        lt_pts_.clear();
                        for (int i = 0; i < k.n; i++) lt_pts_.push_back({0.0f, &lights_[(size_t)k.light[i]]});
                        set_lights_pc(light_origin() ? pc_group(k.group, k.lightmapped) : pc_part(k.group, k.lightmapped, k.amb, k.dir, k.dynamic), lt_pts_,
                                      k.own ? &k.ambient : nullptr, kept_blocks.back());
                    }
                    p.in.light = k.block;
                } else {
                    p.in.light = -1;
                }
                (p.it.blend ? now_blended : now_opaque).push_back(&p);
            }
            km.moved = false;
        }
        if (any) stats_.agents++;
        if (any && a->select_ae) kept_sel = true;
        return true;
    };
    for (int phase = 0; phase < 2; phase++) {
    if (phase == 1) {
        if (late.empty()) break;
        // the set-aside agents' pose agents and bone-parents that have no pose yet (not drawn themselves,
        // off screen: LeChuck for the monkey in his hand, Elaine for her rope): queued now, mixed in the
        // batch below - not one by one on this thread when placed (bone_pose -> skin: "anim mix" ~1 ms on
        // the Vita). TOMI_NO_PARENT_QUEUE=1: as before
        static const bool no_queue = getenv("TOMI_NO_PARENT_QUEUE") != nullptr;
        if (!no_queue && jobs_on()) {
            auto queue = [&](Agent *p) {
                const SkeletonData *sk = agent_skeleton(p);
                if (!sk || poses_.count(std::make_pair(p, sk))) return;
                for (GpuMesh *m : agent_gpu_meshes(p)) {
                    if (!m->data.skinned || !m->gpu_skin) continue;
                    palettes_.emplace_back();
                    skin(*m, p, &palettes_.back());
                    break;
                }
            };
            for (Agent *a : late) {
                Agent *pa = a;
                if (const PropertySetKey *sk = akey(a, kShareSkeleton); sk && !sk->value.s.empty())
                    if (Agent *sh = w_.find_agent(sk->value.s); sh && sh != a) pa = sh;
                if (pa != a) queue(pa);
                int depth = 0;
                for (Agent *x = pa; x && x->parent && depth < 16; x = x->parent, depth++)
                    if (x->attach_node) queue(x->parent);
            }
        }
        if (!g_pose_jobs.empty()) {   // the first pass's poses, before the agents that wait on them
            ProfileScope pj("pose jobs mid-list");   // (timed apart: the main thread waits through all of it)
            static const bool whole_here = getenv("TOMI_JOBS_WAIT") != nullptr;
            // only the poses the set-aside agents wait for (each one's pose agent - a shared skeleton -
            // and the parents up its chain that it hangs on by a bone: LeChuck for the monkey in his
            // hand, Elaine for her rope); the rest go with the batch after the list, beside the
            // collection (all of them here kept the main thread waiting ~3 ms: r56f).
            // TOMI_MIDLIST_ALL=1: every pose so far, as before
            static const bool mid_all = getenv("TOMI_MIDLIST_ALL") != nullptr;
            size_t need = g_pose_jobs.size();
            if (!mid_all) {
                std::set<const std::vector<Transform> *> want;
                auto add = [&](Agent *p) {
                    const SkeletonData *sk = agent_skeleton(p);
                    if (!sk) return;
                    auto it = poses_.find(std::make_pair(p, sk));
                    if (it != poses_.end()) want.insert(&it->second);
                };
                for (Agent *a : late) {
                    Agent *pa = a;   // (as the list: "Render Share Skeleton With Agent")
                    if (const PropertySetKey *sk = akey(a, kShareSkeleton); sk && !sk->value.s.empty())
                        if (Agent *sh = w_.find_agent(sk->value.s); sh && sh != a) pa = sh;
                    add(pa);
                    int depth = 0;
                    for (Agent *x = pa; x && x->parent && depth < 16; x = x->parent, depth++)
                        if (x->attach_node) add(x->parent);
                }
                auto mid = std::stable_partition(g_pose_jobs.begin(), g_pose_jobs.end(),
                                                 [&](const PoseJob &j) { return j.out && want.count(j.out); });
                need = (size_t)(mid - g_pose_jobs.begin());
            }
            if (need > 0) {
                if (!whole_here && jobs_on() && need <= JOBS_MAX) {   // (big ones split, as below)
                    build_pieces(false, need);
                    jobs_start(run_combined, nullptr, (int)g_pieces.size());
                    jobs_finish();
                } else {
                    run_all(need, run_pose_job);
                }
            }
            g_pose_jobs.erase(g_pose_jobs.begin(), g_pose_jobs.begin() + (long)need);
        }
    }
    if (kept && phase == 0) {
        for (size_t ai = 0; ai < s.agents.size(); ai++) {
            if (ks->look[ai] == s.marks[ai].look && !ks->agents[ai]) continue;   // (nothing of it is drawn)
            if (!keep_agent(ai, 0)) { late.push_back(s.agents[ai].get()); late_at.push_back(ai); }
        }
    } else if (kept) {
        for (size_t ai : late_at) keep_agent(ai, 1);
    }
    const size_t n_agents = kept ? 0 : phase == 0 ? s.agents.size() : late.size();
    for (size_t ai = 0; ai < n_agents; ai++) {
        uint64_t f0 = fine ? profile_now_us() : 0;
        Agent *a = phase == 0 ? s.agents[ai].get() : late[ai];
        if (a->hidden || a == cam->agent) {
            if (keep_drawn_ && a->hidden && !agent_gpu_meshes(a).empty()) drawn_.push_back("  not drawn (hidden): " + a->name);
            continue;
        }
        // tests: agents whose name contains one of these (lower case) are not drawn - TOMI_SKIP_AGENTS
        // = "a,b", or skip-agents.txt in the data folder (commas or lines; the Vita's GPU tests)
        static const std::vector<std::string> skip_list = [] {
            std::string src;
            if (const char *e = getenv("TOMI_SKIP_AGENTS")) src = e;
            size_t n = 0;
            if (void *b = plat_file_load("skip-agents.txt", &n)) { src += "," + std::string((const char *)b, n); plat_free(b); }
            std::vector<std::string> out;
            std::string cur;
            for (char c : src + ",") {
                if (c == ',' || c == '\n' || c == '\r' || c == ' ') { if (!cur.empty()) out.push_back(lower(cur)); cur.clear(); }
                else cur += c;
            }
            if (!out.empty()) {
                std::string all;
                for (const auto &x : out) all += " " + x;
                plat_log(PLAT_LOG_INFO, "not drawn (skip-agents):%s", all.c_str());
            }
            return out;
        }();
        if (!skip_list.empty()) {
            const std::string nl = lower(a->name);
            bool hit = false;
            for (const auto &x : skip_list) if (nl.find(x) != std::string::npos) { hit = true; break; }
            if (hit) continue;
        }
        // WalkAnimator::SetHidden hides the character's shadow with it
        if (a->parent && a->parent->hidden && a->name == a->parent->name + "_shadow") continue;
        // a script may set the key itself (AgentSetProperty): the original's callback hides the agent
        if (const PropertySetKey *rv = akey(a, kRuntimeVisible); rv && rv->value.kind == MetaValue::Bool && !rv->value.i) {
            if (keep_drawn_ && !agent_gpu_meshes(a).empty()) drawn_.push_back("  not drawn (Runtime: Visible false): " + a->name);
            continue;
        }
        const std::vector<GpuMesh *> &gmeshes = agent_gpu_meshes(a);
        if (gmeshes.empty()) continue;
        // "Render Share Skeleton With Agent": the mesh skinned with that agent's posed skeleton, where
        // that agent stands (the opening's fx_cloudedEyes_monkeyA: the monkey's clouded eyes, posed
        // with the monkey's face)
        Agent *pose_agent = a;
        if (const PropertySetKey *sk = akey(a, kShareSkeleton); sk && !sk->value.s.empty())
            if (Agent *sh = w_.find_agent(sk->value.s); sh && sh != a) pose_agent = sh;
        if (phase == 0 && must_wait(a, pose_agent)) { late.push_back(a); continue; }
        uint64_t f1 = fine ? profile_now_us() : 0;
        if (fine) f_pre += f1 - f0;
        Transform wt = placed(pose_agent);
        const Transform stood = wt;
        if (fine) { uint64_t f2 = profile_now_us(); f_place += f2 - f1; f0 = f2; }
        // debug: TOMI_BONE_LOG=agent:bone[,agent:bone...] - those bones' world positions, each drawn
        // frame, where the agent is drawn (through attachments to a bone: the monkey in LeChuck's hand)
        if (static const char *bl = getenv("TOMI_BONE_LOG"); bl) {
            static const std::vector<std::pair<std::string, std::string>> specs = [] {
                std::vector<std::pair<std::string, std::string>> v;
                std::string all = getenv("TOMI_BONE_LOG"), cur;
                for (char ch : all + ",") {
                    if (ch != ',') { cur += ch; continue; }
                    const size_t c = cur.find(':');
                    if (c != std::string::npos) v.push_back({lower(cur.substr(0, c)), cur.substr(c + 1)});
                    cur.clear();
                }
                return v;
            }();
            for (const auto &sp : specs) {
                if (lower(a->name) != sp.first) continue;
                Transform bt;
                if (bone_pose(a, crc64(sp.second), bt)) {
                    const Transform bw = bt * wt;
                    // and the points 0.3 along its local x, y, z (its orientation)
                    const Vec3 ax = bw.trans + rotate(bw.rot, Vec3{0.3f, 0, 0}), ay = bw.trans + rotate(bw.rot, Vec3{0, 0.3f, 0}),
                               az = bw.trans + rotate(bw.rot, Vec3{0, 0, 0.3f});
                    plat_log(PLAT_LOG_INFO, "bone %s:%s: %.3f %.3f %.3f x %.3f %.3f %.3f y %.3f %.3f %.3f z %.3f %.3f %.3f", a->name.c_str(),
                             sp.second.c_str(), bw.trans.x, bw.trans.y, bw.trans.z, ax.x, ax.y, ax.z, ay.x, ay.y, ay.z, az.x, az.y, az.z);
                } else {
                    plat_log(PLAT_LOG_INFO, "bone %s:%s: not found", a->name.c_str(), sp.second.c_str());
                }
            }
        }
        // "Camera Facing" (RenderObject_Mesh::SetCameraFacing 0x22cd08): the mesh turned to the view
        // camera - the voodoo glow balls and LeChuck's energy (fx_infectedhand_sphere: a dome facing
        // +z whose texture fades to its rim) show as soft glows, not hard-edged spheres seen side-on.
        // The PC's rule (0x7617f0, facing type 0): the camera's world rotation x the constant
        // quaternion at 0x90d114, made at start-up from angle pi/2 about (0, 1, 0) as (sin, cos) of
        // it: (0, 1, 0, 0), half a turn about y. Without that half turn the inventory's combine items
        // (ui_inventory_combine_itemTop / Bottom: camera facing, the inventory camera turned 180 deg)
        // faced away and were culled - an item put on a golden circle vanished (on the Vita).
        // The vignette's two stand-ins for it (the other cull winding, the mirrored u) are off with it
        // (TOMI_VIG_CULLFLIP / TOMI_VIG_UFLIP=1: on), and its skipped panel (ui_vignette_04, axis
        // scale (-1, -1)) is now the one with matrix x > 0, y < 0 (TOMI_VIG_SKIP=mm: as before) - the
        // vignette's corners measure as before.
        // TOMI_CAMFACE=0: off; TOMI_CAMFACE=old: the camera's rotation alone, as before.
        if (const PropertySetKey *k = akey(a, kCameraFacing); k && k->value.kind == MetaValue::Bool && k->value.i) {
            static const char *cf = getenv("TOMI_CAMFACE");
            if (!cf || cf[0] != '0') {
                wt.rot = cf && cf[0] == 'o' ? ct.rot : normalized(ct.rot * Quat{0, 1, 0, 0});
            }
        }
        Vec3 scale{1, 1, 1};
        if (const PropertySetKey *k = akey(a, kAxisScale); k && k->value.items.size() >= 3)
            scale = {(float)k->value.items[0].f, (float)k->value.items[1].f, (float)k->value.items[2].f};
        if (const PropertySetKey *k = akey(a, kGlobalScale); k && k->value.kind == MetaValue::Float && k->value.f > 0)
            scale = scale * (float)k->value.f;
        Mat4 model = from_transform(wt, scale);
        int layer = 0;
        bool dtest = true, dwrite = true;
        if (const PropertySetKey *k = akey(a, kLayer)) layer = (int)k->value.i;
        if (const PropertySetKey *k = akey(a, kDepthTest); k && k->value.kind == MetaValue::Bool) dtest = k->value.i != 0;
        if (const PropertySetKey *k = akey(a, kDepthWrite); k && k->value.kind == MetaValue::Bool) dwrite = k->value.i != 0;
        // "Render Constant Alpha" (kRenderAlpha): the whole agent's opacity; < 0 (the default -1): opaque
        float calpha = 1;
        if (const PropertySetKey *k = akey(a, kConstAlpha); k && k->value.kind == MetaValue::Float && k->value.f >= 0)
            calpha = k->value.f > 1 ? 1.0f : (float)k->value.f;
        if (calpha <= 0.001f) continue;
        const bool late = drawn_late(a);
        Vec3 rel = to_local(ct, wt.trans);
        bool any = false;
        for (GpuMesh *m : gmeshes) {
            // culling (the original's RenderObject_Mesh does it by bounds; the port drew everything):
            // the mesh's box as a sphere, through the agent's matrix, against the view - skinned
            // meshes with 1.5 x the radius (their poses reach past the bind box); meshes with parts
            // moved by a local transform, or without a box, are not culled. TOMI_NO_CULL /
            // no-cull.txt: off.
            static const bool no_cull = [] {
                if (getenv("TOMI_NO_CULL")) return true;
                PlatFile *f = plat_file_open("no-cull.txt");
                if (f) plat_file_close(f);
                return f != nullptr;
            }();
            if (!no_cull && !m->cull_never && !never_left_out(akey(a, kCull))) {
                if (!m->cull_checked) check_cull(m);
                if (!m->cull_never) {
                    const float *mm = model.m;
                    const Vec3 c = m->cull_c;
                    const float wx = mm[0] * c.x + mm[4] * c.y + mm[8] * c.z + mm[12];
                    const float wy = mm[1] * c.x + mm[5] * c.y + mm[9] * c.z + mm[13];
                    const float wz = mm[2] * c.x + mm[6] * c.y + mm[10] * c.z + mm[14];
                    float sc = 0;
                    for (int col = 0; col < 3; col++)
                        sc = std::max(sc, std::sqrt(mm[col * 4] * mm[col * 4] + mm[col * 4 + 1] * mm[col * 4 + 1] + mm[col * 4 + 2] * mm[col * 4 + 2]));
                    // parts moved whole by bones (the monkey's clouded eyes): their bind bounds say little,
                    // a sphere of at least 2.5 m round their agent instead (never culled, they posed
                    // the monkey - and LeChuck - in every shot of the opening)
                    const bool rigid = !m->data.skinned && !m->data.sets.empty() && m->data.sets.front().rigid_bone;
                    const float r = rigid ? std::max(m->cull_r, 2.5f) * sc : m->cull_r * sc;
                    if (!sphere_in_view(vp.m, wx, wy, wz, r)) {
                        stats_.culled++;
                        if (keep_drawn_) drawn_.push_back("  not drawn (culled, sphere): " + a->name + ": " + m->data.name);
                        continue;
                    }
                    // then the box itself for meshes that keep to it (not skinned, not moved by a
                    // bone): the real game culls by the box - the opening's far rain spheres
                    // fx_sphererain5 / 6 (~140 m off, their sphere reaching into the view) are not drawn
                    // there (3 rain draws at 25 s, oracle tracerain.txt; the port drew 5 - the rain twice
                    // as bright). TOMI_CULL_SPHERE=1: the sphere only, as before.
                    static const bool sphere_only = getenv("TOMI_CULL_SPHERE") != nullptr;
                    if (!sphere_only && !rigid && !m->data.skinned && !box_in_view(vp.m, mm, m->data.box_min, m->data.box_max)) {
                        stats_.culled++;
                        if (keep_drawn_) drawn_.push_back("  not drawn (culled, box): " + a->name + ": " + m->data.name);
                        continue;
                    }
                }
            }
            uint64_t f3 = fine ? profile_now_us() : 0;
            if (fine) f_cull += f3 - f0;
            int pal = -1;
            if (m->data.skinned) {
                if (m->gpu_skin) {
                    palettes_.emplace_back();
                    pal = (int)palettes_.size() - 1;
                    skin(*m, pose_agent, &palettes_.back());
                    if (palettes_.back().empty()) pal = -1;
                } else {
                    skin(*m, pose_agent, nullptr);
                }
                stats_.skinned++;
            }
            uint64_t f4 = fine ? profile_now_us() : 0;
            stats_.meshes++;
            any = true;
            if (keep_drawn_) {   // (a debug list: off unless asked) - with the box's extent on screen
                float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
                const Vec3 &b0 = m->data.box_min, &b1 = m->data.box_max;
                for (int k = 0; k < 8; k++) {
                    const float x = k & 1 ? b1.x : b0.x, y = k & 2 ? b1.y : b0.y, z = k & 4 ? b1.z : b0.z;
                    const float *mm = model.m, *v = vp.m;
                    const float wx = mm[0] * x + mm[4] * y + mm[8] * z + mm[12], wy = mm[1] * x + mm[5] * y + mm[9] * z + mm[13],
                                wz = mm[2] * x + mm[6] * y + mm[10] * z + mm[14];
                    const float cw = v[3] * wx + v[7] * wy + v[11] * wz + v[15];
                    const float c[3] = {v[0] * wx + v[4] * wy + v[8] * wz + v[12], v[1] * wx + v[5] * wy + v[9] * wz + v[13],
                                        v[2] * wx + v[6] * wy + v[10] * wz + v[14]};
                    for (int i = 0; i < 3; i++) {
                        const float n = cw > 1e-6f ? c[i] / cw : (c[i] > 0 ? 1e9f : -1e9f);
                        lo[i] = std::min(lo[i], n);
                        hi[i] = std::max(hi[i], n);
                    }
                }
                char b[160];
                snprintf(b, sizeof b, " (screen x %.2f..%.2f y %.2f..%.2f depth %.3f..%.3f)", lo[0], hi[0], lo[1], hi[1], lo[2], hi[2]);
                std::string tris = " parts";   // each part's triangles and alpha mode (to match the oracle's prim= counts)
                for (const auto &ps : m->data.sets) tris += " " + std::to_string(ps.count / 3) + "/m" + std::to_string(ps.alpha_mode);
                drawn_.push_back(a->name + ": " + m->data.name + b + tris);
            }
            // most parts sit at their mesh's origin (identity local transform): their matrices are the
            // mesh's, multiplied once for the mesh instead of twice per part (TOMI_PART_MATRICES=1: per part)
            static const bool per_part = getenv("TOMI_PART_MATRICES") != nullptr;
            const Mat4 *mesh_model = nullptr, *mesh_mvp = nullptr;
            const AgentTex a_tex = tex_at_collect ? AgentTex{} : agent_tex(a);
            bool rigid = false;   // (a part on a bone: bone_delta poses - this thread's)
            for (const auto &set : m->data.sets) if (set.rigid_bone && !m->data.skinned) { rigid = true; break; }
            if (parts_cores && !rigid && !tex_at_collect) {   // its parts made on the helper cores (below)
                part_jobs.push_back({items.size(), m, a, model, rel.z, layer, dtest, dwrite, calpha, pal, a_tex, stood, late});
                items.resize(items.size() + m->data.sets.size());
            } else
            for (const auto &set : m->data.sets) {
                // a texture an animation keys invisible (Agent::hidden_textures): its parts left out
                if (!a->hidden_textures.empty() && !set.diffuse.empty() &&
                    std::binary_search(a->hidden_textures.begin(), a->hidden_textures.end(), crc64(lower(set.diffuse))))
                    continue;
                const Transform &sl = set.local;
                const bool ident = !per_part && sl.rot.x == 0 && sl.rot.y == 0 && sl.rot.z == 0 && sl.rot.w == 1 &&
                                   sl.trans.x == 0 && sl.trans.y == 0 && sl.trans.z == 0;
                bool blend = set.alpha_mode == 1 || set.alpha_mode == 2 || set.alpha_mode >= 5 || calpha < 1 || late;
                if (ident && !(set.rigid_bone && !m->data.skinned)) {
                    if (!mesh_mvp) { mesh_model = mats.add(model); mesh_mvp = mats.add(vp * model); }
                    items.push_back({m, &set, mesh_model, mesh_mvp, rel.z, blend, a, layer, dtest, dwrite, calpha, pal, {}});
                    items.back().ball = light_place(stood, set);
                    if (!tex_at_collect) items.back().tex = pick_tex(items.back(), a_tex);
                    continue;
                }
                Mat4 sm = model * from_transform(set.local, {1, 1, 1});
                if (set.rigid_bone && !m->data.skinned) {   // a part that follows one bone of the (shared) skeleton whole
                    Transform bd;
                    if (bone_delta(pose_agent, set.rigid_bone, bd)) sm = model * from_transform(bd, {1, 1, 1}) * from_transform(set.local, {1, 1, 1});
                }
                items.push_back({m, &set, mats.add(sm), mats.add(vp * sm), rel.z, blend, a, layer, dtest, dwrite, calpha, pal, {}});
                items.back().ball = light_origin() ? Vec3{sm.m[12], sm.m[13], sm.m[14]} : light_place(stood, set);
                if (!tex_at_collect) items.back().tex = pick_tex(items.back(), a_tex);
            }
            if (fine) { f0 = profile_now_us(); f_parts += f0 - f4; }
        }
        if (any) stats_.agents++;
    }
    }
    if (kept && n_made > 100) plat_log(PLAT_LOG_DEBUG, "the drawing's list: %u of %zu agents of %s looked at again", n_made, s.agents.size(), s.name.c_str());
    if (fine && kept) {
        static unsigned n = 0, made = 0, placed_n = 0, picked = 0;
        made += n_made; placed_n += n_placed; picked += n_picked;
        if (++n % 60 == 0) {
            plat_log(PLAT_LOG_INFO, "kept list (last 60 scenes): agents looked at again %u, placed again %u, parts lit again %u; light sets %zu", made, placed_n, picked, ks->picks.size());
            made = placed_n = picked = 0;
        }
    }
    if (fine && !kept) {
        profile_add("dl agent setup", f_pre);   // up to the placement: visibility, keys, meshes
        profile_add("dl placement", f_place);   // placed(): world transforms, bone-attached parents posed
        profile_add("dl agent+cull", f_cull);   // the agent's matrix and keys, each mesh's view test
        profile_add("dl parts", f_parts);       // per part: matrices, the item
    }
    if (!part_jobs.empty()) {
        const uint64_t pc0 = profile_now_us();
        struct PartCtx { std::vector<PartJob> *jobs; std::vector<Item> *items; const Mat4 *vp; decltype(pick_tex) *pick; int pieces; std::vector<Mat4> *mats; };
        const int pieces = jobs_on() ? 6 : 1;
        static std::vector<Mat4> part_mats;   // (two for each item)
        part_mats.resize(items.size() * 2);
        PartCtx ctx{&part_jobs, &items, &vp, &pick_tex, pieces, &part_mats};
        auto run_parts = [](void *c, int piece) {
            PartCtx &x = *(PartCtx *)c;
            static const bool per_part = getenv("TOMI_PART_MATRICES") != nullptr;
            for (const PartJob &j : *x.jobs) {
                if ((int)(((uintptr_t)j.m >> 4) % (uintptr_t)x.pieces) != piece) continue;   // (a mesh: one core)
                size_t k = j.base;
                const Mat4 *mesh_mvp = nullptr;
                for (const auto &set : j.m->data.sets) {
                    Mat4 *mm = &(*x.mats)[k * 2];
                    Item &out = (*x.items)[k++];   // (left empty - m null - when not drawn)
                    if (!j.a->hidden_textures.empty() && !set.diffuse.empty() &&
                        std::binary_search(j.a->hidden_textures.begin(), j.a->hidden_textures.end(), crc64(lower(set.diffuse))))
                        continue;
                    const Transform &sl = set.local;
                    const bool ident = !per_part && sl.rot.x == 0 && sl.rot.y == 0 && sl.rot.z == 0 && sl.rot.w == 1 &&
                                       sl.trans.x == 0 && sl.trans.y == 0 && sl.trans.z == 0;
                    const bool blend = set.alpha_mode == 1 || set.alpha_mode == 2 || set.alpha_mode >= 5 || j.calpha < 1 || j.late;
                    if (ident) {
                        if (!mesh_mvp) { *mm = *x.vp * j.model; mesh_mvp = mm; }
                        out = Item{j.m, &set, &j.model, mesh_mvp, j.depth, blend, j.a, j.layer, j.dtest, j.dwrite, j.calpha, j.pal, {}};
                    } else {
                        mm[0] = j.model * from_transform(set.local, {1, 1, 1});
                        mm[1] = *x.vp * mm[0];
                        out = Item{j.m, &set, mm, mm + 1, j.depth, blend, j.a, j.layer, j.dtest, j.dwrite, j.calpha, j.pal, {}};
                    }
                    out.ball = light_origin() ? Vec3{out.model->m[12], out.model->m[13], out.model->m[14]} : light_place(j.stood, set);
                    out.tex = (*x.pick)(out, j.at, true);
                }
            }
        };
        jobs_start(run_parts, &ctx, pieces);
        jobs_finish();
        // what had to load: on this thread; then the empty slots out (the order kept)
        for (const PartJob &j : part_jobs)
            for (size_t k = j.base; k < j.base + j.m->data.sets.size(); k++)
                if (items[k].m && items[k].tex.pending) items[k].tex = pick_tex(items[k], j.at);
        items.erase(std::remove_if(items.begin(), items.end(), [](const Item &it) { return it.m == nullptr; }), items.end());
        profile_add("dl parts (cores)", profile_now_us() - pc0);
    }
    // the poses, then the palettes, over the cores: started now and finished before the GPU work
    // (the collection below needs neither - only the submit reads the palettes). TOMI_JOBS_WAIT=1:
    // finished here, as before.
    static const bool jobs_wait_here = getenv("TOMI_JOBS_WAIT") != nullptr;
    bool jobs_running = false;
    if (!g_pose_jobs.empty() || !g_pal_jobs.empty()) {
        ProfileScope pj("pose jobs");
        g_palettes = &palettes_;
        const size_t n = g_pose_jobs.size() + g_pal_jobs.size();
        if (!jobs_wait_here && n <= JOBS_MAX && jobs_on()) {
            build_pieces(true);
            jobs_start(run_combined, nullptr, (int)g_pieces.size());
            jobs_running = true;
            g_pose_pieces += (unsigned)g_pieces.size();
            g_pose_batches++;
        } else {
            run_all(g_pose_jobs.size(), run_pose_job);
            run_all(g_pal_jobs.size(), run_pal_job);
            g_pose_jobs.clear();
            g_pal_jobs.clear();
        }
    }
    if (getenv("TOMI_DEPTH_LIST")) {   // debug: parts with a layer or depth settings off the default, once per agent
        static std::set<std::string> seen;
        for (const Item &it : items)
            if ((it.layer != 0 || !it.depth_test || !it.depth_write) && seen.insert(s.name + "/" + it.agent->name).second)
                plat_log(PLAT_LOG_INFO, "depth item %s/%s layer %d test %d write %d blend %d mode %d", s.name.c_str(), it.agent->name.c_str(),
                         it.layer, it.depth_test, it.depth_write, it.blend, it.set->alpha_mode);
    }
    // The real game (oracle draw trace, tests/oracle/tracesky.txt) draws every opaque part first
    // (the ocean sky dome, layer -101, then the rest), and the blended ones last - the stars,
    // the water-transition band and the cloud domes (layer -100) come after the rock island, so
    // the nearer cloud domes (obj_skydomeClouds3 / 4, scaled to ~150 / 127 m) veil it.
    // TOMI_LAYER_STRICT=1: layer first, as before.
    static const bool layer_strict = getenv("TOMI_LAYER_STRICT") != nullptr;
    // Within a layer the blended ones come in the order their agents were made, not back to front (oracle draw traces of 17 places,
    // 2026-12-26: of 5703 pairs 5 the other way round with this, 901 with that): a referenced scene's agents before the scene's own.
    // TOMI_BLEND_BY_DEPTH=1 / blend-by-depth.txt: back to front, as before
    static const bool by_depth = getenv("TOMI_BLEND_BY_DEPTH") != nullptr || data_switch("blend-by-depth.txt");
    // (sorted as pointers: an item is ~170 bytes, moving them was a third of the list's time)
    if (items.size() > items_peak) items_peak = items.size();
    std::vector<const Item *> order;
    order.reserve(items.size());
    for (const Item &it : items) order.push_back(&it);
    auto item_before = [](const Item *xp, const Item *yp) {
        const Item &x = *xp, &y = *yp;
        if (!layer_strict && x.blend != y.blend) return !x.blend;
        if (x.layer != y.layer) return x.layer < y.layer;
        if (x.blend != y.blend) return !x.blend;
        if (x.blend) return by_depth ? x.depth > y.depth : x.agent->made < y.agent->made;
        return x.m != y.m ? x.m->seq < y.m->seq : x.set < y.set;   // opaque: grouped by mesh
    };
    std::stable_sort(order.begin(), order.end(), item_before);
    profile_add("draw items", profile_now_us() - t_items);
    uint64_t t_calls = profile_now_us();
    // the GL state the last item left (only changes are sent)
    const GpuMesh *last_mesh = nullptr;
    bool last_gs = false;
    int last_state = -1;
    unsigned last_tex0 = ~0u, last_tex1 = ~0u;
    float last_ref = -1, last_alpha = -1, last_lm = -1;

    // glow (render/glow.h): with glowing parts in view, the draw loop runs twice more over them -
    // their colour onto the cleared target (pass 1), then their glow intensity as alpha (pass 2).
    // TOMI_GLOW=0: off. The Vita: the lite glow (glow.h: no screen copies - with them the full
    // glow took the opening's title card to 6 fps with black bands, 2026-12-12; without any glow
    // LeChuck's voodoo swirl was hard thin rings, the green rings were reported as wrong);
    // glow-on.txt in the data folder: the full glow, glow-off.txt: none. The PC: the full glow,
    // TOMI_GLOW_LITE=1 the lite one (to see the Vita's).
#ifdef __vita__
    static const bool glow_full = data_switch("glow-on.txt");
    static const bool glow_off = [] {
        const bool off = data_switch("glow-off.txt");
        plat_log(PLAT_LOG_INFO, "glow %s", off ? "off (glow-off.txt)" : glow_full ? "full (glow-on.txt)"
                                                  : "lite (glow-on.txt: full, glow-off.txt: none)");
        return off;
    }();
#else
    static const bool glow_full = !getenv("TOMI_GLOW_LITE");
    static const bool glow_off = getenv("TOMI_GLOW") && getenv("TOMI_GLOW")[0] == '0';
#endif
    bool any_glow = !glow_off && kept_glow;
    if (!glow_off)
        for (const Item &it : items) if (it.set->glow > 0) { any_glow = true; break; }
    // the selection dim (World::select_dim, render/glow.h): the same passes, the selectable agents'
    // parts writing alpha 1 into the glow picture - on the Vita too, glow or not (only while the
    // hotspot key is held). Their colour pass is not needed: fx_dimselection reads the alpha alone.
    // Once a frame: only the scene with selectable agents (the drawn scenes each run these passes -
    // the overlay and interface scenes after it would darken the picture again, to black).
    float select_dim = w_.select_dim > 0 ? std::min(w_.select_dim, 1.0f) : 0.0f;
    if (select_dim > 0) {
        bool any_sel = kept_sel;
        for (const Item &it : items) if (it.agent && it.agent->select_ae) { any_sel = true; break; }
        if (!any_sel) select_dim = 0;
    }
    if (select_dim > 0) any_glow = true;
    auto in_glow = [&](const Item &it) {
        // under the dim the mask is the selectable agents' alone: the glowing parts (LeChuck's storm
        // swirl) wrote their glow into it too and stayed bright, the real game dims them with the sky
        // (oracle dimshot.txt). TOMI_DIM_WITH_GLOW=1: with them, as before.
        static const bool dim_with_glow = getenv("TOMI_DIM_WITH_GLOW") != nullptr;
        if (!glow_off && it.set->glow > 0 && (select_dim <= 0 || dim_with_glow)) return true;
        return select_dim > 0 && it.agent && it.agent->select_ae;
    };
    int passes = 1;
    // ---- collect (the original's render instances, docs/renderer-original.md): everything a draw
    // needs is resolved once here - textures (overrides included), blend / depth state, texture
    // transform, lights, bump map - and an effect key made of the shader switches it uses ----
    struct LKey {   // what a light set depends on (set_lights) - sig: the scene's lights' values
        Agent *a; uint64_t group, tex; int lightmapped; float x, y, z, r; uint64_t sig;
        bool operator<(const LKey &o) const {
            if (a != o.a) return a < o.a;
            if (group != o.group) return group < o.group;
            if (tex != o.tex) return tex < o.tex;
            if (lightmapped != o.lightmapped) return lightmapped < o.lightmapped;
            if (x != o.x) return x < o.x;
            if (y != o.y) return y < o.y;
            if (z != o.z) return z < o.z;
            return r < o.r;
        }
    };
    const uint64_t t_collect = profile_now_us();
    // (the draw records, light blocks and the light-key table keep their storage between frames;
    // the key table is a flat hash table - a tree with a new node per key every frame before)
    static std::vector<Inst> insts;
    insts.clear();
    insts.reserve(order.size());
    // The light sets stay from frame to frame (and scene to scene): each key carries a fingerprint of
    // the drawn scene's lights (lk_sig), so a light that changes - or another scene - only adds keys;
    // the table starts again when half full. Worked out anew each frame, they were 3.6 ms of the
    // beach's 20.6 ms drawing on the Vita (2026-12-21, fine-timers "dc lights+key").
    // TOMI_LIGHTS_PER_FRAME=1: anew every frame, as before.
    static std::vector<LightBlock> all_blocks;
    std::vector<LightBlock> &blocks = kept ? kept_blocks : all_blocks;
    static std::vector<std::pair<LKey, int>> lk_tab;   // (-1: no lights for it)
    static std::vector<uint32_t> lk_used;
    static uint32_t lk_gen = 0;
    static size_t lk_count = 0;
    static const bool lights_per_frame = getenv("TOMI_LIGHTS_PER_FRAME") != nullptr;
    if (!kept) {
        size_t cap = 256;
        while (cap < order.size() * 4) cap <<= 1;
        const bool grow = lk_tab.size() < cap;
        if (grow) { lk_tab.resize(cap); lk_used.assign(cap, 0); lk_gen = 0; }
        if (grow || lights_per_frame || lk_count * 2 > lk_tab.size()) {
            if (++lk_gen == 0) { std::fill(lk_used.begin(), lk_used.end(), 0u); lk_gen = 1; }
            blocks.clear();
            lk_count = 0;
        }
    }
    uint64_t lk_sig = 0x84222325cbf29ce4ull;
    if (!kept) {
        auto mix = [&](uint64_t v) { lk_sig = (lk_sig ^ v) * 0x100000001b3ull; };
        auto mixf = [&](float f) { f += 0.0f; uint32_t u; memcpy(&u, &f, 4); mix(u); };
        mix(lights_.size());
        mix(light_radius_distances_ ? 1 : 0);
        for (const Light &l : lights_) {
            mix((uint64_t)l.type); mix(l.on_lightmap ? 1 : 0);
            mixf(l.color.x); mixf(l.color.y); mixf(l.color.z);
            mixf(l.pos.x); mixf(l.pos.y); mixf(l.pos.z);
            mixf(l.dir.x); mixf(l.dir.y); mixf(l.dir.z);
            mixf(l.min_dist); mixf(l.inv_range); mixf(l.reach); mixf(l.wrap_scale); mixf(l.wrap_bias);
            for (uint64_t g : l.groups) mix(g);
        }
    }
    auto lk_find = [&](const LKey &k) -> std::pair<LKey, int> * {   // the key's slot (new: second -2)
        auto fb = [](float f) { f += 0.0f; uint32_t u; memcpy(&u, &f, 4); return (uint64_t)u; };   // (-0 as 0)
        uint64_t h = (uint64_t)(uintptr_t)k.a;
        auto mixh = [&](uint64_t v) { h = (h ^ v) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; };
        mixh(k.group); mixh(k.tex); mixh((uint64_t)k.lightmapped); mixh(fb(k.x)); mixh(fb(k.y)); mixh(fb(k.z)); mixh(fb(k.r)); mixh(k.sig);
        const size_t mask = lk_tab.size() - 1;
        for (size_t i = (size_t)h & mask;; i = (i + 1) & mask) {
            auto &e = lk_tab[i];
            if (lk_used[i] != lk_gen) { lk_used[i] = lk_gen; e.first = k; e.second = -2; lk_count++; return &e; }
            const LKey &o = e.first;
            if (o.a == k.a && o.group == k.group && o.tex == k.tex && o.lightmapped == k.lightmapped &&
                o.x == k.x && o.y == k.y && o.z == k.z && o.r == k.r && o.sig == k.sig) return &e;
        }
    };
    static const char *env_lights = getenv("TOMI_LIGHTS");
    static const bool no_lights = env_lights && env_lights[0] == '0';
    static const bool unlit_add = getenv("TOMI_UNLIT_ADDITIVE") != nullptr;
    static const bool no_bump_lm = getenv("TOMI_NO_BUMP_LM") != nullptr;
    uint64_t lights_us = 0;
    uint64_t c_tex = 0, c_state = 0, c_tail = 0;   // (fine-timers.txt: the preparation's parts)
    for (const Item *itp : order) {
        const uint64_t c0 = fine ? profile_now_us() : 0;
        const Item &it = *itp;
        const MeshData::Set &set = *it.set;
        // texture overrides: the scripts' (ShaderOverrideTexture / ShaderOverrideAllTextures), then
        // the agent's "Render Texture Overrides" (Renderable::kPropKeyTextureOverrides,
        // Map<String, String>: mesh texture -> texture; the menu's language flags)
        size_t set_index = (size_t)(it.set - it.m->data.sets.data());
        const TexPick tp = tex_at_collect ? pick_tex(it, agent_tex(it.agent)) : it.tex;
        if (tp.skip) continue;
        const GpuTexture *dt = tp.dt, *lt = tp.lt;
        const TexXform *txf = tp.txf;
        const uint64_t c1 = fine ? profile_now_us() : 0;
        if (fine) c_tex += c1 - c0;
        Inst in{};
        in.it = &it;
        in.dt = dt;
        in.lt_bind = lt;
        // RenderTriangleSetFX: modes 1-3 count only when there is alpha (vertex or texture)
        int mode = set.alpha_mode;
        if (mode >= 1 && mode <= 3 && !set.vertex_alpha && !(dt && dt->alpha)) mode = 0;
        if (it.alpha < 1 && (mode == 0 || mode == 3)) mode = 1;   // faded: blended
        in.mode = mode;
        in.ref = (mode == 2 || mode == 3 || !(mode == 0 || mode == 1 || (mode >= 5 && mode <= 9))) ? 0.5f : 0.0f;
        // culling: none for double-sided parts; the other winding for mirrored ones (a negative scale -
        // obj_skydomeClouds3's x -1: the real game's trace has the opposite cull mode there)
        static const bool cull_off = getenv("TOMI_CULL") && getenv("TOMI_CULL")[0] == 'o';
        int cull = 0;
        if (!set.double_sided && !cull_off) {
            const float *mm = it.model->m;
            const float det = mm[0] * (mm[5] * mm[10] - mm[6] * mm[9]) - mm[4] * (mm[1] * mm[10] - mm[2] * mm[9]) +
                              mm[8] * (mm[1] * mm[6] - mm[2] * mm[5]);
            cull = det < 0 ? 2 : 1;
            // the vignette panels (mode 9, ui_vignette only): the real game's matrices for them
            // (oracle tracerain.txt, "trace 2700 2": each panel's local x to the screen's right and its
            // local z towards the camera) turn each panel 180 deg about its own y against the port's -
            // the mirrored texture (u_flip_u) is half of that, the other half is that the camera
            // sees the panel's FRONT: the other winding. Culled as the port had them, the vignette had
            // been invisible since the culling went in (real: the outer corners 15-30 levels darker).
            // TOMI_VIGNETTE_OLD_CULL=1: as before.
            static const bool vig_old = getenv("TOMI_VIGNETTE_OLD_CULL") != nullptr;
            static const int vig_cf = getenv("TOMI_VIG_CULLFLIP") ? atoi(getenv("TOMI_VIG_CULLFLIP")) : 0;
            if (set.alpha_mode == 9 && !vig_old && vig_cf) cull = cull == 1 ? 2 : 1;
            // ... and the panel mirrored in both x and y (ui_vignette_04, axis scale (-1, -1)) the real
            // game draws with its x-mirrored twin's matrix (ui_vignette_02's, top right) and the
            // unmirrored winding, so nothing of it shows: the bottom-right corner is never darkened
            // (the same trace; measured over the opening's 55 paired frames: real/port brightness there
            // 1.00, the other corners 0.36 - 0.64). Not drawn here.
            static const char *vig_skip = getenv("TOMI_VIG_SKIP") ? getenv("TOMI_VIG_SKIP") : "x";
            if (set.alpha_mode == 9 && !vig_old) {
                bool skip = false;
                if (vig_skip[0] == 'm') skip = mm[0] < 0 && mm[5] < 0;
                else if (vig_skip[0] == 'x') skip = mm[0] > 0 && mm[5] < 0;
                if (skip) continue;
            }
            if (static const char *cl = getenv("TOMI_CULL_LOG"); cl && lower(it.agent->name).find(cl) != std::string::npos)   // debug
                plat_log(PLAT_LOG_INFO, "cull %s: det %.3f -> state %d; model x (%.2f %.2f %.2f) y (%.2f %.2f %.2f) t (%.2f %.2f %.2f)", it.agent->name.c_str(),
                         det, cull, mm[0], mm[1], mm[2], mm[4], mm[5], mm[6], mm[12], mm[13], mm[14]);
        }
        in.state = ((mode + 16) * 4 + (it.depth_test ? 2 : 0) + (it.depth_write ? 1 : 0)) * 4 + cull;
        // the diffuse texture's transform, keyed by chores (the rain's scroll and tiling)
        float tex_alpha = 1;
        in.tm[0] = 1; in.tm[1] = 0; in.tm[2] = 0; in.tm[3] = 1; in.to[0] = in.to[1] = 0;
        if (txf) { txf->matrix(in.tm, in.to); tex_alpha = txf->alpha; }
        if (static const char *fo = getenv("TOMI_TEX_FORCE_V"); fo && it.agent) {   // debug: <agent part>:<v offset>
            const char *c = strchr(fo, ':');
            if (c && lower(it.agent->name).find(std::string(fo, c)) != std::string::npos) in.to[1] = (float)atof(c + 1);
        }
        in.calpha = it.alpha * tex_alpha;
        if (static const char *il = getenv("TOMI_ITEM_LOG"); il && lower(it.agent->name).find(il) != std::string::npos) {
            // debug: a named agent's draw items - place, alphas, texture transform, vertex alpha
            static std::set<std::string> seen;
            if (seen.insert(it.agent->name + "/" + std::to_string(set_index)).second) {
                double va = 0;
                for (float a : it.m->data.alpha) va += a;
                if (!it.m->data.alpha.empty()) va /= (double)it.m->data.alpha.size();
                std::string first;
                for (size_t k = (size_t)std::max(set.min_vert, 0); k < it.m->data.alpha.size() && k < (size_t)std::max(set.min_vert, 0) + 24; k++)
                    first += " " + std::to_string(it.m->data.alpha[k]).substr(0, 5);
                plat_log(PLAT_LOG_INFO, "item %s: first vertex alphas%s", it.agent->name.c_str(), first.c_str());
                {   // vertex alpha by the vertex's model-space height (ten bands, bottom first)
                    const auto &P = it.m->data.pos, &A = it.m->data.alpha;
                    const size_t nv = std::min(P.size() / 3, A.size());
                    float lo = 1e30f, hi = -1e30f;
                    for (size_t k = 0; k < nv; k++) { lo = std::min(lo, P[k * 3 + 1]); hi = std::max(hi, P[k * 3 + 1]); }
                    double s[10] = {0}; int c[10] = {0};
                    for (size_t k = 0; k < nv && hi > lo; k++) {
                        const int b = std::min(9, (int)((P[k * 3 + 1] - lo) / (hi - lo) * 10));
                        s[b] += A[k]; c[b]++;
                    }
                    std::string bands;
                    for (int b = 0; b < 10; b++) bands += " " + std::to_string(c[b] ? s[b] / c[b] : -1.0).substr(0, 4);
                    plat_log(PLAT_LOG_INFO, "item %s: y %.2f .. %.2f, vertex alpha by height%s", it.agent->name.c_str(), lo, hi, bands.c_str());
                }
                if (it.agent->props) {   // its texture overrides and the property set they come from
                    const PropertySet *own = nullptr;
                    if (const PropertySetKey *k = it.agent->props->find(crc64("Render Texture Overrides"), w_.props(), &own))
                        for (size_t i = 0; i + 1 < k->value.items.size(); i += 2)
                            plat_log(PLAT_LOG_INFO, "item %s: override %s -> %s (from %s)", it.agent->name.c_str(), k->value.items[i].s.c_str(),
                                     k->value.items[i + 1].s.c_str(), own ? own->name.c_str() : "?");
                }
                plat_log(PLAT_LOG_INFO, "item %s set %d: pos %.2f %.2f %.2f alpha %.3f tex alpha %.3f mode %d tex %s m %.3f %.3f %.3f %.3f o %.3f %.3f vertex alpha mean %.3f lit %d",
                         it.agent->name.c_str(), (int)set_index, it.model->m[12], it.model->m[13], it.model->m[14], it.alpha, tex_alpha,
                         set.alpha_mode, set.diffuse.c_str(), in.tm[0], in.tm[1], in.tm[2], in.tm[3], in.to[0], in.to[1], va, set.self_lit ? 1 : 0);
                // the model-view-projection by rows of the D3D constants (c0 - c3: the columns here)
                for (int r = 0; r < 4; r++)
                    plat_log(PLAT_LOG_INFO, "item %s mvp c%d %g %g %g %g", it.agent->name.c_str(), r, it.mvp->m[r * 4], it.mvp->m[r * 4 + 1],
                             it.mvp->m[r * 4 + 2], it.mvp->m[r * 4 + 3]);
            }
        }
        static const char *nolm = getenv("TOMI_SKIP_LM");
        if (nolm && lower(it.agent->name).find(lower(nolm)) != std::string::npos)
            lt = nullptr;   // debug: these agents' parts drawn without their lightmap (still bound)
        in.use_lm = lt && !set.self_lit;
        // the scene's lights (on by default for both data sets; TOMI_LIGHTS=0: off - the iPad data
        // had them off: its opening then showed the sky domes' sunset textures unlit, a bright
        // sunset where the original is a dark night). One block per distinct light set a frame.
        const uint64_t c2 = fine ? profile_now_us() : 0;
        if (fine) c_state += c2 - c1;
        in.light = -1;
        const bool lightmapped = lt && !set.self_lit;
        const bool additive = set.alpha_mode == 5 || set.alpha_mode == 8 || set.alpha_mode == 9;
        const bool pc_lm = lightmapped && meta_pc_layouts() && !tt_env_light_ipad();   // the PC: lightmap + lights
        if (!no_lights && !lights_.empty() && !(unlit_add && additive) && (!lightmapped || pc_lm)) {
            const uint64_t t_l = profile_now_us();
            const bool own = set.own_ambient_key && !lightmapped;
            const Vec3 centre = meta_pc_layouts() ? it.ball : Vec3{it.model->m[12], it.model->m[13], it.model->m[14]};
            LKey lk{it.agent, set.lighting_group, own ? set.diffuse_crc ^ set.own_ambient_key : set.diffuse_crc, lightmapped ? 1 : 0,
                    centre.x, centre.y, centre.z, set.ball_r, lk_sig};
            auto *f = lk_find(lk);
            if (f->second == -2) {
                LightBlock b{};
                int idx = -1;
                if (set_lights(it.agent, set.lighting_group, set.diffuse_crc, centre, set.ball_r, lightmapped,
                               own ? &set.own_ambient : nullptr, b)) {
                    idx = (int)blocks.size();
                    blocks.push_back(b);
                }
                f->second = idx;
            }
            in.light = f->second;
            in.lit = in.light >= 0;
            in.lm_add = in.lit && lightmapped;
            lights_us += profile_now_us() - t_l;
        }
        // the bump (normal) map: the part's mhBumpMap; its depth sMaterialBumpDepth = (h, h, 1),
        // h = mfBumpHeight x 2.6 (traced on six parts, heights 0.06 - 3)
        in.bumped = (in.lm_add || (in.lit && relief_all())) && !set.bump.empty() && !no_bump_lm;
        in.bt = in.bumped && g_relief ? texture(set.bump) : nullptr;
        in.bumped = in.bumped && (in.bt || !g_relief);
        // the effect: the shader switches this draw uses (the original sorts and batches by its effect)
        in.effect = (uint32_t)in.state << 8 | (in.ref > 0 ? 1u : 0u) << 7 | (in.lit ? 1u : 0u) << 6 | (in.lm_add ? 1u : 0u) << 5 |
                    (in.bumped ? 1u : 0u) << 4 | (in.use_lm ? 1u : 0u) << 3 | (it.palette >= 0 ? 1u : 0u) << 2;
        insts.push_back(in);
        if (fine) c_tail += profile_now_us() - c2;   // (lights included: "lights" alone too)
    }
    profile_add("lights", lights_us);
    if (fine) {
        profile_add("dc textures", c_tex);      // overrides, swaps, the part's textures
        profile_add("dc state", c_state);       // blend mode, cull side, texture transform, debug
        profile_add("dc lights+key", c_tail);   // light set, bump map, effect key, the record
    }
    // ---- sort: the groups as before (opaque first, layers, blended back to front); opaque draws
    // within a layer by effect, then textures, then mesh (RenderInstSort: layer, effect, state) ----
    // (sorted as pointers, like the items: an Inst is ~110 bytes)
    std::vector<const Inst *> iorder;
    iorder.reserve(insts.size());
    for (const Inst &in : insts) iorder.push_back(&in);
    static const bool by_name = getenv("TOMI_STABLE_ORDER") != nullptr;
    auto inst_before = [](const Inst *pp, const Inst *qp) {
        const Inst &p = *pp, &q = *qp;
        const Item &x = *p.it, &y = *q.it;
        if (!layer_strict && x.blend != y.blend) return !x.blend;
        if (x.layer != y.layer) return x.layer < y.layer;
        if (x.blend != y.blend) return !x.blend;
        if (x.blend) return by_depth ? x.depth > y.depth : x.agent->made < y.agent->made;
        if (p.effect != q.effect) return p.effect < q.effect;
        // tests: TOMI_STABLE_ORDER=1 - by names, not by which picture was loaded first or where a model
        // lies in memory: two builds' frames are then the same to the last pixel (parts at the same
        // depth: the one drawn first wins)
        if (by_name) {
            if (int c = x.m->data.name.compare(y.m->data.name)) return c < 0;
            const auto xs = x.set - x.m->data.sets.data(), ys = y.set - y.m->data.sets.data();
            if (xs != ys) return xs < ys;
            return x.agent->name < y.agent->name;
        }
        const unsigned pt0 = p.dt ? p.dt->seq : 0, qt0 = q.dt ? q.dt->seq : 0;
        if (pt0 != qt0) return pt0 < qt0;
        const unsigned pt1 = p.lt_bind ? p.lt_bind->seq : 0, qt1 = q.lt_bind ? q.lt_bind->seq : 0;
        if (pt1 != qt1) return pt1 < qt1;
        return x.m != y.m ? x.m->seq < y.m->seq : x.set < y.set;
    };
    std::stable_sort(iorder.begin(), iorder.end(), inst_before);
    if (kept) {
        // the same order (of two alike the one that the list has first): the opaque parts' stays while the same ones are in view
        const bool as_last = ks->sorted && !by_name;
        if (!as_last || now_opaque != ks->opaque) {
            struct Key { uint64_t a, b; const MeshData::Set *set; uint32_t at; KeptPart *p; };
            static std::vector<Key> keys;
            keys.clear();
            for (size_t i = 0; i < now_opaque.size(); i++) keys.push_back({now_opaque[i]->order1, now_opaque[i]->order2, now_opaque[i]->it.set, (uint32_t)i, now_opaque[i]});
            std::sort(keys.begin(), keys.end(), [](const Key &x, const Key &y) {
                return x.a != y.a ? x.a < y.a : x.b != y.b ? x.b < y.b : x.set != y.set ? x.set < y.set : x.at < y.at;
            });
            ks->opaque_order.clear();
            for (const Key &k : keys) ks->opaque_order.push_back(k.p);
            ks->opaque.swap(now_opaque);
        }
        // the see-through ones: as their agents were made (by_depth: from the back to the front, for where the camera is now - nearly as they were)
        auto before = [](const KeptScene::At &x, const KeptScene::At &y) { return x.layer != y.layer ? x.layer < y.layer : x.depth != y.depth ? x.depth > y.depth : x.at < y.at; };
        auto depth_of = [](const KeptPart *p) { const float d = by_depth ? p->it.depth : -(float)p->it.agent->made; return d == d ? d : 0.0f; };   // (not a number: it has no place in an order)
        std::vector<KeptScene::At> &bl = ks->blended;
        if (!as_last || now_blended != ks->blended_list) {
            bl.clear();
            for (size_t i = 0; i < now_blended.size(); i++) bl.push_back({now_blended[i]->order1, depth_of(now_blended[i]), (uint32_t)i, now_blended[i]});
            std::sort(bl.begin(), bl.end(), before);
            ks->blended_list.swap(now_blended);
        } else {
            for (KeptScene::At &x : bl) x.depth = depth_of(x.p);
            for (size_t i = 1; i < bl.size(); i++) {
                if (!before(bl[i], bl[i - 1])) continue;
                const KeptScene::At x = bl[i];
                size_t j = i;
                do { bl[j] = bl[j - 1]; j--; } while (j > 0 && before(x, bl[j - 1]));
                bl[j] = x;
            }
        }
        ks->sorted = true;
        iorder.reserve(ks->opaque_order.size() + bl.size());
        if (by_name) {   // (as the two sorts above)
            for (const KeptPart *p : ks->opaque) iorder.push_back(&p->in);
            for (const KeptPart *p : ks->blended_list) iorder.push_back(&p->in);
            std::stable_sort(iorder.begin(), iorder.end(), [&](const Inst *x, const Inst *y) { return item_before(x->it, y->it); });
            std::stable_sort(iorder.begin(), iorder.end(), inst_before);
        } else {
            for (const KeptPart *p : ks->opaque_order) iorder.push_back(&p->in);
            for (const KeptScene::At &x : bl) iorder.push_back(&x.p->in);
        }
    }
    // "Render 3D Alpha": a see-through model goes into the depth first, all of it and without colour, then its colours - a ghost's
    // mouth does not show through the back of his head (RenderObject_Mesh::GetNeedLocalPreZPass 0x224488: faded, or a part of the
    // model is blended; the order from the PC's draws, 2026-12-26). "Render Depth Write Alpha", or 3D Alpha at an opacity of just 0
    // or 1: the colour writes depth too (GetZWriteAlpha 0x2226c0). TOMI_NO_3D_ALPHA=1 / no-3d-alpha.txt: neither, as before
    enum : uint8_t { kAsItIs, kDepthOnly, kDepthToo };
    std::vector<uint8_t> how_list;   // (beside iorder; empty: all as they are)
    if (!no_3d) {
        std::vector<const Inst *> with;
        size_t first = 0;
        while (first < iorder.size() && !iorder[first]->it->blend) first++;
        for (size_t i = first; i < iorder.size();) {
            const Item &x = *iorder[i]->it;
            size_t end = i + 1;
            while (end < iorder.size() && iorder[end]->it->agent == x.agent && iorder[end]->it->blend && iorder[end]->it->layer == x.layer) end++;
            auto on = [&](AgentKey w) { const PropertySetKey *k = akey(x.agent, w); return k && k->value.kind == MetaValue::Bool && k->value.i != 0; };
            const bool ours = x.agent && x.depth_test, solid = ours && on(k3DAlpha);
            const PropertySetKey *ca = solid ? akey(x.agent, kConstAlpha) : nullptr;
            const bool whole = ca && ca->value.kind == MetaValue::Float && (ca->value.f == 0 || ca->value.f == 1);
            bool ahead = solid && x.depth_write && x.alpha < 1;
            for (size_t k = i; solid && x.depth_write && !ahead && k < end; k++) ahead = iorder[k]->it->set->alpha_mode == 1;
            const uint8_t colour = whole || (ours && on(kDepthWriteAlpha)) ? kDepthToo : kAsItIs;
            if ((ahead || colour != kAsItIs) && how_list.empty()) {
                with.assign(iorder.begin(), iorder.begin() + (ptrdiff_t)i);
                how_list.assign(i, kAsItIs);
            }
            if (!how_list.empty())
                for (int n = ahead ? 0 : 1; n < 2; n++) {
                    with.insert(with.end(), iorder.begin() + (ptrdiff_t)i, iorder.begin() + (ptrdiff_t)end);
                    how_list.insert(how_list.end(), end - i, n == 0 ? (uint8_t)kDepthOnly : colour);
                }
            i = end;
        }
        if (!how_list.empty()) iorder.swap(with);
    }
    auto how_at = [&](size_t i) { return how_list.empty() ? (uint8_t)kAsItIs : how_list[i]; };
    static const bool list_blended = getenv("TOMI_LIST_BLENDED") != nullptr;   // debug: the see-through parts in the order they are drawn
    if (list_blended)
        for (const Inst *in : iorder)
            if (in->it->blend) plat_log(PLAT_LOG_INFO, "blended %s/%s layer %d depth %.3f tris %u", s.name.c_str(), in->it->agent->name.c_str(), in->it->layer, in->it->depth, (unsigned)in->it->set->count / 3);
    profile_add("draw collect", profile_now_us() - t_collect);
    if (jobs_running) {   // (the poses and palettes, started before the collection)
        ProfileScope pj("pose jobs");
        jobs_finish();
        g_pose_jobs.clear();
        g_pal_jobs.clear();
    }
    note_bones(s);
    gl_begin();
    const uint64_t t_submit = profile_now_us();
    if (fine) gxd::profile_begin();   // (our vitaGL's own draw timers: "vgl ...")
    uint64_t s_draws = 0;   // (fine-timers.txt: the glDrawElements calls alone)
    // ---- draw in runs: state and switches only when they change, per draw what differs ----
    int last_light = -2;
    float last_tm[6] = {NAN, NAN, NAN, NAN, NAN, NAN}, last_scr[4] = {NAN, NAN, NAN, NAN};
    // parts with relief where the shaders show none (the Vita): their light map weaker by as much as the relief makes it on average; at full
    // strength De Singe's lab was a sixth too bright. TOMI_NO_RELIEF_FACTOR=1 / no-relief-factor.txt: as before
    static const bool relief_factor = !g_relief && !getenv("TOMI_NO_RELIEF_FACTOR") && !data_switch("no-relief-factor.txt");
    float last_lit = -1, last_lm_add = -1, last_bump = -1, last_skin = -1, last_refl = -1;
    bool last_spec_on = false;            // (the specular values: per program, reset with them)
    float last_spec_a = -1;
    const MeshData::Set *last_spec_set = nullptr;
    // which parts get specular (the real deck's trace, oracle spectrace_deck.txt: the colour passes
    // of parts without a lightmap and with a specular colour use normalmap3lights_spc, those with
    // colour 0 plain normalmap3lights, lightmapped ones the lgt variants without specular): lit by
    // the scene's lights, no lightmap, a specular colour or map (TOMI_NO_SPEC=1: none)
    static const bool no_spec = getenv("TOMI_NO_SPEC") != nullptr || data_switch("no-spec.txt");   // (no-spec.txt: the Vita)
    auto spec_on = [&](const MeshData::Set &s, const Inst &in) {
        // (lightmapped: only then; the Vita: not at all unless spec-lm.txt is in the data folder - on
        // Flotsam's beach that specular cost ~22 ms of the GPU frame, 18.9 -> 27.9 fps without it)
#ifdef __vita__
        static const bool lm_spec = data_switch("spec-lm.txt");
#else
        static const bool lm_spec = true;
#endif
        const bool vnd = lm_spec && in.light >= 0 && blocks[(size_t)in.light].vnd > 0.5f;
        // the Vita: on skinned meshes (the characters) only unless spec-all.txt - Flotsam's buildings
        // are not lightmapped in the port (their HDR lightmaps are not read yet) and took the
        // specular as lit parts: the beach's GPU frame stayed ~38 ms with the rule above alone
#ifdef __vita__
        static const bool spec_all = data_switch("spec-all.txt");
        if (!spec_all && in.it->palette < 0) return false;
#endif
        return !no_spec && in.lit && ((!in.use_lm && !in.lm_add) || vnd) &&
               (!s.spec_map.empty() || s.spec_color[0] > 0 || s.spec_color[1] > 0 || s.spec_color[2] > 0);
    };
    float last_mvp[16], last_model[16];   // the matrices the current program holds (have_last_mat)
    bool have_last_mat = false;
    // The Vita (default; rain-full.txt / TOMI_RAIN_FULL: off) and rain-half.txt / TOMI_RAIN_HALF
    // elsewhere (the PC keeps the full rain: its pictures are compared with the real game's):
    // the rain spheres' draws (fx_sphererain.d3dmesh) are made first,
    // in a half-size target (pass -1), and added at their place among the others (half_layer.h) - a
    // quarter of their pixels for the Vita's GPU; what stands in front of the rain does not hide it
#ifdef __vita__
    static const bool rain_half_default = true;   // (2026-12-16: the deck 42 -> 47 fps, no difference seen)
#else
    static const bool rain_half_default = false;
#endif
    static const bool rain_half = !(data_switch("rain-full.txt") || getenv("TOMI_RAIN_FULL")) &&
                                  (rain_half_default || data_switch("rain-half.txt") || getenv("TOMI_RAIN_HALF"));
    int first_pass = 0;
    bool half_added = false;
    if (rain_half)
        for (const Inst *inp : iorder) {
            GpuMesh &m = *inp->it->m;
            if (m.rain < 0) m.rain = m.data.name == "fx_sphererain.d3dmesh" ? 1 : 0;
            if (m.rain) first_pass = -1;
        }
    auto reset_after_other_program = [&] {   // (another program, blending, depth, attribute 0 used)
        if (bound) use_variant(cur_variant_);
        last_state = -1;
        last_ref = last_alpha = last_lm = -1;
        for (float &x : last_tm) x = NAN; last_scr[0] = NAN;
        last_lit = last_lm_add = last_bump = last_skin = last_refl = -1;
        last_spec_on = true; last_spec_set = nullptr;
        have_last_mat = false;
        last_light = -2;
        last_tex0 = last_tex1 = ~0u;
        last_mesh = nullptr;
    };
    // A text with a "Text Render Layer" is drawn among the parts, before the first see-through part of a higher layer.
    // The dark sheets ("Text Background", render/text.cpp) need it, -1 and -30: under the inventory's and the menu's own
    // pictures. So does the menu (nowhere else in the chapter a part lies above words): on the Save & Load page the "story so
    // far" (0) lies under ui_menu_content_backgroundStorySoFarOverlay (1), the page's own picture once more with a hole
    // in its vertex alpha, which covers every line outside the text's box; and while a page slides in,
    // ui_menu_content_foreground (15) covers the whole page and then fades. All texts were drawn last: a long story ran
    // over the Save and Load buttons and out over the wooden frame, and a page's words stood on the empty paper before
    // its buttons came. TOMI_TEXT_ALL_LAST=1: as before.
    layered_texts_.clear();
    texts_done_.clear();
    size_t text_next = 0;
    bool text_in_depth = false;   // (one of them has "Text World Space Z": it is hidden by what stands in front of it)
    static const bool text_all_last = getenv("TOMI_TEXT_ALL_LAST") != nullptr;
    if (!text_all_last && !dof) {
        for (Agent *a : text_agents(s)) {
            if (a->hidden) continue;
            const PropertySetKey *tl = key(w_, a, "Text Render Layer");
            if (!tl) continue;
            layered_texts_.push_back({(int)tl->value.i, a});
            const PropertySetKey *wz = key(w_, a, "Text World Space Z");
            text_in_depth |= wz && wz->value.i;
        }
        std::stable_sort(layered_texts_.begin(), layered_texts_.end(), [](const auto &p, const auto &q) { return p.first < q.first; });
    }
    for (int pass = first_pass; pass < passes; pass++) {
    if (pass == -1) {
        if (!half_) half_ = std::make_unique<HalfLayer>();
        if (!half_->begin()) { first_pass = 0; continue; }   // (not available: the rain drawn as usual)
        reset_after_other_program();
    }
    if (pass == 0 && first_pass < 0) {   // (back to the picture: its depth cleared again - nothing drawn yet)
        half_->finish();
        glDepthMask(GL_TRUE);
        glClear(GL_DEPTH_BUFFER_BIT);
        reset_after_other_program();
    }
    if (pass == 0 && any_glow) passes = 3;
    if (pass == 1) {
        if (!glow_) glow_ = std::make_unique<Glow>();
        if (!glow_->begin(!glow_full && select_dim <= 0)) { passes = 1; break; }   // (the dim: the full one)
        have_last_mat = false;
        last_state = -1;
        last_ref = last_alpha = last_lm = -1;
    }
    for (size_t ix = 0; ix < iorder.size(); ix++) {
        const Inst &in = *iorder[ix];
        const Item &it = *in.it;
        const uint8_t how = pass == 0 ? how_at(ix) : (uint8_t)kAsItIs;
        if (pass != 0 && how_at(ix) == kDepthOnly) continue;
        if (pass > 0 && !in_glow(it)) continue;
        if (pass == 1 && select_dim > 0) continue;   // (the colour: unused under the dim)
        if (pass == -1 && it.m->rain != 1) continue;   // (the half-size pass: the rain only)
        if (pass == 0 && first_pass < 0 && it.m->rain == 1) {   // (the rain: added once, where it comes)
            if (!half_added) { half_->add(); half_added = true; reset_after_other_program(); }
            continue;
        }
        if (pass == 0 && text_next < layered_texts_.size() && it.blend && it.layer > layered_texts_[text_next].first) {
            std::vector<Agent *> now;
            for (; text_next < layered_texts_.size() && it.layer > layered_texts_[text_next].first; text_next++) now.push_back(layered_texts_[text_next].second);
            texts_done_.insert(texts_done_.end(), now.begin(), now.end());
            for (int k = 3; k < 8; k++) glDisableVertexAttribArray((GLuint)k);
            text_depth_ok_ = true;
            text_near_ = n;
            text_far_ = f;
            draw_texts(s, *cam, vw, vh, &now);
            for (int k = 0; k < 5; k++) glEnableVertexAttribArray((GLuint)k);
            glEnableVertexAttribArray((GLuint)A_TAN);
            skin_attribs_ = false;
            reset_after_other_program();
        }
        const MeshData::Set &set = *it.set;
        const int mode = in.mode;
        const bool shiny = spec_on(set, in);
        {   // the shader variant: main for cutouts and the glow / depth-of-field passes, else the
            // one without discard, and the plain one for draws without a lightmap or bump map
            int v = 0;
            const bool plain_ok = !in.use_lm && !in.lm_add && !in.bumped && set.env.empty() && !shiny;
            if (pass <= 0 && !dof && in.ref <= 0) v = plain_ok ? 2 : 1;
            if (pass <= 0 && !dof && in.ref > 0 && plain_ok && it.palette < 0) v = 9 - 3;   // (a cutout, plain: 9 below)
            if (it.palette < 0) v += 3;   // (not skinned: the variant without the palette)
            else if (it.m->data.bones.size() <= (size_t)small_bones_) v += 6;   // (few bones: the small palette)
            if (!bound || variants_[v].id != variants_[cur_variant_].id) {
                begin_variant(v);
                last_state = -1;
                last_ref = last_alpha = last_lm = -1;
                for (float &x : last_tm) x = NAN; last_scr[0] = NAN;
                last_lit = last_lm_add = last_bump = last_skin = -1;
                last_refl = -1;
                last_spec_on = bound || variants_[v].id != variants_[0].id; last_spec_set = nullptr;   // (the first of a picture: off, begin_variant)
                have_last_mat = false;
                last_light = -2;
                last_tex0 = last_tex1 = ~0u;
                bound = true;
            } else {
                cur_variant_ = v;
            }
        }
        if (in.state != last_state) {
            last_state = in.state;
            glDepthMask(GL_TRUE);
            if (it.depth_test) glEnable(GL_DEPTH_TEST);
            else glDisable(GL_DEPTH_TEST);
            // mode 9 - used by one mesh, ui_vignette (fx_overlay.scene's four corner panels): the real
            // game's frames (oracle, tests/oracle/shot_sky.txt) darken the screen's outer corners, the
            // edge itself darkest; the panels' data (identical there: no rotation, the same axis
            // scales, mesh, uv and texture - its alpha highest at u = 0, v = 0) put u = 0 at each
            // panel's inner edge. Matched by measurement: the texture's u mirrored, and the white
            // panels subtracted (screen - texture x alpha) - how the original gets there not found.
            static const bool mode5_one = getenv("TOMI_MODE5_ONE") != nullptr;
            glBlendEquation(mode == 9 ? GL_FUNC_REVERSE_SUBTRACT : GL_FUNC_ADD);
            static const int vig_uf = getenv("TOMI_VIG_UFLIP") ? atoi(getenv("TOMI_VIG_UFLIP")) : 0;
            glUniform1f(u_flip_u_, mode == 9 && vig_uf ? 1.0f : 0.0f);
            switch (mode) {
            case 0: glDisable(GL_BLEND); break;
            case 1: glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); break;
            case 2: glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); break;
            case 3: glDisable(GL_BLEND); break;
            case 5:   // additive, weighted by alpha: the PC shader's alpha (texture x vertex alpha, the
                      // vertex stream holding "Render Constant Alpha": RenderObject_Mesh::SetAlphaStream)
                      // is what fades the voodoo glow balls (keyed 0 -> 1 -> 0); TOMI_MODE5_ONE=1: ONE, ONE
                glEnable(GL_BLEND);
                glBlendFunc(mode5_one ? GL_ONE : GL_SRC_ALPHA, GL_ONE);
                glDepthMask(GL_FALSE);
                break;
            case 6: glEnable(GL_BLEND); glBlendFunc(GL_DST_COLOR, GL_ZERO); glDepthMask(GL_FALSE); break;
            case 7: glEnable(GL_BLEND); glBlendFunc(GL_ZERO, GL_ONE_MINUS_SRC_COLOR); glDepthMask(GL_FALSE); break;
            case 8: case 9: glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE); glDepthMask(GL_FALSE); break;
            default: glDisable(GL_BLEND); break;
            }
            if (!it.depth_write) glDepthMask(GL_FALSE);
            if (pass < 0) glDisable(GL_DEPTH_TEST);   // (the half-size target has no depth)
            if (in.state & 3) {
                static const char *cm = getenv("TOMI_CULL");
                static const GLenum front = cm && cm[0] == 'c' && cm[1] == 'w' ? GL_CW : GL_CCW;
                glEnable(GL_CULL_FACE);
                glFrontFace((in.state & 3) == 1 ? front : (front == GL_CW ? GL_CCW : GL_CW));
            } else {
                glDisable(GL_CULL_FACE);
            }
        }
        // (ui_menu_textblocker, ui_menu_textblocker2: planes nobody can see, above and below the wooden frame, in front of
        // the "story so far" - only their depth can matter: it hides the lines that would run out over the frame)
        if (pass == 0 && text_in_depth && it.blend && it.depth_write && it.depth_test && set.vertex_alpha) {
            if (it.m->unseen < 0) {
                it.m->unseen = it.m->data.alpha.empty() ? 0 : 1;
                for (float a : it.m->data.alpha) if (a > 0) { it.m->unseen = 0; break; }
            }
            if (it.m->unseen == 1) { glDepthMask(GL_TRUE); last_state = -1; }
        }
        if (in.ref != last_ref) { glUniform1f(u_alpha_ref_, in.ref); last_ref = in.ref; }
        if (memcmp(last_tm, in.tm, sizeof in.tm) != 0 || last_tm[4] != in.to[0] || last_tm[5] != in.to[1]) {
            glUniform4f(u_tex_m_, in.tm[0], in.tm[1], in.tm[2], in.tm[3]);
            glUniform2f(u_tex_o_, in.to[0], in.to[1]);
            memcpy(last_tm, in.tm, sizeof in.tm);
            last_tm[4] = in.to[0];
            last_tm[5] = in.to[1];
        }
        if (in.calpha != last_alpha) { glUniform1f(u_const_alpha_, in.calpha); last_alpha = in.calpha; }
        // a picture that lies on the screen, about the model's centre (mUVGenMode 1: Stan's coat, the filling of chapter 5's rips):
        // T3EffectTexturesInterface::SetScreenSpaceUVMode 0x3fa734 and the PC's FX_ScreenSpaceUV (vs f6ec0e30, ps 78e6e94b; the numbers
        // of the real game's draw, 2026-12-26). At the corners here, not per pixel. TOMI_NO_SCREEN_UV=1 / no-screen-uv.txt: not
        {
            static const bool no_scr = getenv("TOMI_NO_SCREEN_UV") != nullptr || data_switch("no-screen-uv.txt");
            float scr[4] = {0, 0, 0, 0};
            const float *c = it.mvp->m + 12;   // (the model's centre as the camera sees it)
            if (set.screen_uv != 0 && !no_scr && c[3] > 0.001f) {
                const float k = (1 - set.screen_uv) * (set.screen_zoom ? -c[3] : 1.0f);
                scr[0] = k;
                scr[1] = k * (float)fb_h / (float)fb_w;
                scr[2] = c[0] / c[3] * scr[0];
                scr[3] = c[1] / c[3] * scr[1];
            }
            if (memcmp(scr, last_scr, sizeof scr) != 0) { glUniform4fv(u_scr_, 1, scr); memcpy(last_scr, scr, sizeof scr); }
        }
        // the matrices only when they differ from what this program holds (a mesh's identity parts
        // share its matrices, and run after one another); TOMI_MATRIX_EVERY_DRAW=1: every draw
        static const bool mat_every = getenv("TOMI_MATRIX_EVERY_DRAW") != nullptr;
        if (mat_every || !have_last_mat || memcmp(last_mvp, it.mvp->m, sizeof last_mvp) != 0) {
            glUniformMatrix4fv(u_mvp_, 1, GL_FALSE, it.mvp->m);
            memcpy(last_mvp, it.mvp->m, sizeof last_mvp);
        }
        if (mat_every || !have_last_mat || memcmp(last_model, it.model->m, sizeof last_model) != 0) {
            glUniformMatrix4fv(u_model_, 1, GL_FALSE, it.model->m);
            memcpy(last_model, it.model->m, sizeof last_model);
        }
        have_last_mat = true;
        if (dof) {
            bool opaque = !it.blend;
            glUniform1f(u_dof_out_, opaque ? 1.0f : 0.0f);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, opaque ? GL_TRUE : GL_FALSE);
        }
        if (pass == 1) {   // glow colour: as drawn, RGB only
            glUniform1f(u_dof_out_, 0.0f);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
        } else if (pass == 2) {   // glow alpha: the intensity over the part's triangles, depth tested
            glUniform1f(u_dof_out_, 0.0f);
            glDisable(GL_BLEND);
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
            glDepthMask(GL_FALSE);
            glUniform1f(u_alpha_ref_, -1.0f);
            last_ref = -2;
            last_state = -1;
            glUniform1f(u_glow_out_, select_dim > 0 && it.agent && it.agent->select_ae ? 1.0f : set.glow);
        }
        unsigned t1 = in.lt_bind ? in.lt_bind->id : white_, t0 = in.dt ? in.dt->id : white_;
        if (t1 != last_tex1) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, t1); glActiveTexture(GL_TEXTURE0); last_tex1 = t1; }
        const float use_lm = in.use_lm ? 1.0f : 0.0f;
        if (use_lm != last_lm) { glUniform1f(u_use_lm_, use_lm); last_lm = use_lm; }
        if (t0 != last_tex0) { glBindTexture(GL_TEXTURE_2D, t0); last_tex0 = t0; }
        const float lit = in.lit ? 1.0f : 0.0f, lm_add = in.lm_add ? 1.0f : 0.0f, bump = in.bt || (in.bumped && relief_factor) ? 1.0f : 0.0f;
        if (lit != last_lit) { glUniform1f(u_lit_, lit); last_lit = lit; }
        if (lm_add != last_lm_add) { glUniform1f(u_lm_add_, lm_add); last_lm_add = lm_add; }
        if (in.light >= 0 && in.light != last_light) {
            upload_lights(blocks[(size_t)in.light], last_light >= 0 ? &blocks[(size_t)last_light] : nullptr);
            last_light = in.light;
        }
        if (bump != last_bump) { glUniform1f(u_lm_bump_, bump); last_bump = bump; }
        // the reflection map (mhEnvMap: the monkey coffin, Le Flay's sword, the tar puddle), not in
        // the glow's passes; TOMI_NO_ENV=1: none
        {
            static const bool no_env = getenv("TOMI_NO_ENV") != nullptr || data_switch("no-env.txt");   // (no-env.txt: the Vita)
            const bool mirror = !no_env && pass <= 0 && !set.env.empty() && set.reflectivity > 0;
            if (mirror && !in.env_known) { in.env = texture(set.env); in.env_known = true; }
            const GpuTexture *et = mirror ? in.env : nullptr;
            const float refl = et ? set.reflectivity : 0.0f;
            if (et) {
                glActiveTexture(GL_TEXTURE3);
                glBindTexture(GL_TEXTURE_2D, et->id);
                glActiveTexture(GL_TEXTURE0);
            }
            if (refl != last_refl) { glUniform1f(u_refl_, refl); last_refl = refl; }
        }
        // specular (normalmap3lights_spc / _scm_spc), lit parts only, not in the glow's passes
        {
            const bool on = pass <= 0 && shiny;
            if (on && !in.shine_known) {
                in.shine = set.spec_map.empty() ? nullptr : texture(set.spec_map);
                in.fit = specular_fit(set.eccentricity);
                in.shine_known = true;
            }
            const GpuTexture *smt = on ? in.shine : nullptr;
            const float a = on ? in.fit : 0.0f;
            if (on != last_spec_on || (on && (a != last_spec_a || &set != last_spec_set))) {
                glUniform4f(u_spec_, a, 1.0f - a, set.spec_strength, on ? 1.0f : 0.0f);
                if (on) {
                    glUniform4f(u_spec_col_, set.spec_color[0], set.spec_color[1], set.spec_color[2], set.spec_on_alpha);
                    glUniform1f(u_spec_map_, smt ? 1.0f : 0.0f);
                }
                last_spec_on = on; last_spec_a = a; last_spec_set = &set;
            }
            if (smt) {
                glActiveTexture(GL_TEXTURE4);
                glBindTexture(GL_TEXTURE_2D, smt->id);
                glActiveTexture(GL_TEXTURE0);
            }
        }
        if (in.bt) {
            glActiveTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_2D, in.bt->id);
            glActiveTexture(GL_TEXTURE0);
            static const float depth_k = getenv("TOMI_BUMP_K") ? (float)atof(getenv("TOMI_BUMP_K")) : 2.6f;
            glUniform3f(u_bump_depth_, set.bump_height * depth_k, set.bump_height * depth_k, 1.0f);
        }
        GpuMesh &m = *it.m;
        const int sizes[7] = {3, 3, 2, 2, 1, 3, 3};
        bool gs = it.palette >= 0;
        bool same_mesh = &m == last_mesh && gs == last_gs;   // (its buffers are still bound)
        if (!same_mesh)
            for (int k = 0; k < (gs ? 7 : 5); k++) {
                glBindBuffer(GL_ARRAY_BUFFER, m.vbo[k]);
                glVertexAttribPointer((GLuint)k, sizes[k], GL_FLOAT, GL_FALSE, 0, nullptr);
            }
        if (!same_mesh) {
            glBindBuffer(GL_ARRAY_BUFFER, m.vbo[7]);
            glVertexAttribPointer((GLuint)A_TAN, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
        }
        if (gs != skin_attribs_) {
            for (int k = 5; k < 7; k++) { if (gs) glEnableVertexAttribArray((GLuint)k); else glDisableVertexAttribArray((GLuint)k); }
            skin_attribs_ = gs;
        }
        const float skin_on = gs ? 1.0f : 0.0f;
        if (skin_on != last_skin) { glUniform1f(u_skin_, skin_on); last_skin = skin_on; }
        if (gs) {
            // the palette goes up only when this program does not hold it already: a skinned
            // mesh's parts are drawn one after another with the same one (LeChuck: 15 parts, up to
            // 2 x 160 vectors each time). Uniform values stay with their program, so the last
            // upload is kept per program (variants may share one). TOMI_PALETTE_EVERY_DRAW=1: as before.
            static const bool every = getenv("TOMI_PALETTE_EVERY_DRAW") != nullptr;
            const unsigned prog = variants_[cur_variant_].id;
            int slot = -1;
            for (int k = 0; k < 6; k++) if (pal_prog_[k] == prog) slot = k;
            if (slot < 0)
                for (int k = 0; k < 6; k++) if (pal_prog_[k] == 0) { slot = k; pal_prog_[k] = prog; break; }
            if (every || slot < 0 || pal_last_[slot] != it.palette) {
                const std::vector<float> &pl = palettes_[(size_t)it.palette];
                int nb = (int)it.m->data.bones.size();
                glUniform4fv(u_bq_, nb, pl.data());
                glUniform4fv(u_bt_, nb, pl.data() + (size_t)skin_bones_ * 4);
                if (slot >= 0) pal_last_[slot] = it.palette;
                stats_.palette_uploads++;
            }
        }
        if (!same_mesh) glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
        last_mesh = &m;
        last_gs = gs;
        // The parts that come next and would be drawn with all the same, their triangles right behind these: in the same call (at the
        // docks 120 of 470). TOMI_DRAW_EACH=1 / draw-each.txt: each part in a call of its own, as before
        int count = set.count, lo = set.min_vert, hi = set.max_vert;
        static const bool each = getenv("TOMI_DRAW_EACH") != nullptr || data_switch("draw-each.txt");
        while (!each && ix + 1 < iorder.size() && how_at(ix + 1) == how_at(ix)) {
            const Inst &nx = *iorder[ix + 1];
            const Item &ni = *nx.it;
            const MeshData::Set &ns = *ni.set;
            if (ni.m != it.m || ns.alike != set.alike || ns.start != set.start + count || ni.agent != it.agent || ni.layer != it.layer || ni.palette != it.palette ||
                nx.state != in.state || nx.effect != in.effect || nx.light != in.light || nx.dt != in.dt || nx.lt_bind != in.lt_bind || nx.bt != in.bt ||
                nx.calpha != in.calpha || memcmp(nx.tm, in.tm, sizeof in.tm) != 0 || memcmp(nx.to, in.to, sizeof in.to) != 0 ||
                (ni.model != it.model && memcmp(ni.model, it.model, sizeof(Mat4)) != 0) || (ni.mvp != it.mvp && memcmp(ni.mvp, it.mvp, sizeof(Mat4)) != 0)) break;
            count += ns.count;
            lo = std::min(lo, ns.min_vert);
            hi = std::max(hi, ns.max_vert);
            stats_.sets++;
            ix++;
        }
        const uint64_t s0 = fine ? profile_now_us() : 0;
        auto draw = [&] {
#ifdef __vita__
            // with its vertex range: vitaGL scanned every index of a draw for the highest one whenever an
            // attribute of the program had no buffer behind it (custom_shaders.c "Detecting highest index")
            static const bool no_range = data_switch("draw-no-range.txt");
            if (!no_range) { glDrawRangeElements(GL_TRIANGLES, (GLuint)lo, (GLuint)hi, count, GL_UNSIGNED_SHORT, (const void *)(size_t)(set.start * 2)); return; }
#endif
            glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_SHORT, (const void *)(size_t)(set.start * 2));
        };
        if (how == kDepthOnly) glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        if (how != kAsItIs) glDepthMask(GL_TRUE);
        draw();
        if (how == kDepthOnly) glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, dof ? GL_FALSE : GL_TRUE);
        if (how != kAsItIs) last_state = -1;
        if (last_scr[0] != 0) {   // (only for that part: the programs draw other things too)
            for (float &x : last_scr) x = 0;
            glUniform4fv(u_scr_, 1, last_scr);
        }
        if (fine) s_draws += profile_now_us() - s0;
        stats_.sets++;
        stats_.triangles += count / 3;
    }
    }
    if (bound) glUniform1f(u_glow_out_, 0.0f);
    if (fine) gxd::profile_end();
    profile_add("draw submit", profile_now_us() - t_submit);
    if (fine) profile_add("ds draw calls", s_draws);   // the rest of "draw submit": state, uniforms, binds
    profile_add("draw calls", profile_now_us() - t_calls);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    for (int k = 0; k < 8; k++) glDisableVertexAttribArray((GLuint)k);
    skin_attribs_ = false;
    if (passes == 3) {
        const uint64_t t_g = profile_now_us();
        glow_->end(select_dim);
        profile_add("glow", profile_now_us() - t_g);
        use_variant(0);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);   // (mode 9 subtracts: not for what is drawn next)
    glUseProgram(0);
    if (dof) {
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glUniform1f(u_dof_out_, 0.0f);
        dof_->end((fb_w - vw) / 2, (fb_h - vh) / 2, vw, vh, dp);
    }
    {
        int vw = fb_w, vh = fb_w * w_.viewport_h / w_.viewport_w;
        if (vh > fb_h) { vh = fb_h; vw = fb_h * w_.viewport_w / w_.viewport_h; }
        text_depth_ok_ = gl_begun && !dof;
        text_near_ = n;
        text_far_ = f;
        draw_texts(s, *cam, vw, vh);
    }
    if (pose_check_on() && !poses_.empty()) {
        static long drawn = 0;
        pose_check(*cam, ct, ++drawn, clock_);
    }
    return true;
}

}  // namespace tt
