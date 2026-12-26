// See gxm_direct.h.
#include "render/gxm_direct.h"

#include <cstdint>
#include <cstdio>

#include "profile.h"
#include "platform.h"

#ifdef __vita__
#include <psp2/gxm.h>
#include <vitaGL.h>

// tools/vita/vitagl_tomi.patch (our vitaGL: CMakeLists.txt defines TOMI_VITAGL_HOOKS when it links it;
// with the SDK's vitaGL available() is false). (Weak references did not pull tomi_hooks.o out of the
// archive: vglTomiContext stayed null.)
#ifdef TOMI_VITAGL_HOOKS
extern "C" {
GLboolean vglTomiProgramInfo(GLuint prog, const SceGxmProgram **vgxp, const SceGxmProgram **fgxp,
                             SceGxmShaderPatcherId *vid, SceGxmShaderPatcherId *fid);
int vglTomiAttribReg(GLuint prog, GLuint index);
SceGxmContext *vglTomiContext(void);
void vglTomiProfile(int on);
void vglTomiProfileTake(uint32_t *out);
}
#endif
#endif

namespace tt {
namespace gxd {

#ifdef TOMI_VITAGL_HOOKS
bool available() { return vglTomiContext() != nullptr; }

bool read_program(unsigned prog, const std::vector<std::string> &uniforms, int attributes, ProgInfo &out) {
    out = ProgInfo{};
    if (!available()) return false;
    const SceGxmProgram *vg = nullptr, *fg = nullptr;
    SceGxmShaderPatcherId vid = nullptr, fid = nullptr;
    if (!vglTomiProgramInfo(prog, &vg, &fg, &vid, &fid)) return false;
    out.vgxp = vg;
    out.fgxp = fg;
    out.vid = (void *)vid;
    out.fid = (void *)fid;
    out.vbuf_bytes = sceGxmProgramGetDefaultUniformBufferSize(vg);
    out.fbuf_bytes = sceGxmProgramGetDefaultUniformBufferSize(fg);
    for (const std::string &n : uniforms) {
        ProgInfo::Param p;
        p.name = n;
        const SceGxmProgramParameter *pv = sceGxmProgramFindParameterByName(vg, n.c_str());
        const SceGxmProgramParameter *pf = sceGxmProgramFindParameterByName(fg, n.c_str());
        if (pv && sceGxmProgramParameterGetCategory(pv) != SCE_GXM_PARAMETER_CATEGORY_UNIFORM) pv = nullptr;
        if (pf && sceGxmProgramParameterGetCategory(pf) == SCE_GXM_PARAMETER_CATEGORY_SAMPLER) {
            out.samplers.push_back({n, (int)sceGxmProgramParameterGetResourceIndex(pf)});
            pf = nullptr;
        } else if (pf && sceGxmProgramParameterGetCategory(pf) != SCE_GXM_PARAMETER_CATEGORY_UNIFORM) {
            pf = nullptr;
        }
        p.v = pv;
        p.f = pf;
        if (pv) p.v_index = (int)sceGxmProgramParameterGetResourceIndex(pv);
        if (pf) p.f_index = (int)sceGxmProgramParameterGetResourceIndex(pf);
        const SceGxmProgramParameter *any = pv ? pv : pf;
        if (any) {
            p.components = (int)sceGxmProgramParameterGetComponentCount(any);
            p.array = (int)sceGxmProgramParameterGetArraySize(any);
        }
        out.params.push_back(p);
    }
    for (int i = 0; i < attributes; i++) out.attr_reg.push_back(vglTomiAttribReg(prog, (GLuint)i));
    out.ok = true;
    return true;
}

// (source/tomi_prof.h's order)
enum { TP_WHOLE, TP_FRAG, TP_TEX, TP_ATTR, TP_VPROG, TP_UNIF, TP_STREAM, TP_DRAW, TP_VBYTES, TP_FBYTES, TP_COUNT, TP_VUPLOADS, TP_NUM };

void profile_begin() {
    uint32_t junk[TP_NUM];
    vglTomiProfileTake(junk);   // (anything from draws outside the stretch)
    vglTomiProfile(1);
}

void profile_end() {
    vglTomiProfile(0);
    uint32_t t[TP_NUM];
    vglTomiProfileTake(t);
    profile_add("vgl draw whole", t[TP_WHOLE]);
    profile_add("vgl frag prog", t[TP_FRAG]);
    profile_add("vgl textures", t[TP_TEX]);
    profile_add("vgl attributes", t[TP_ATTR]);
    profile_add("vgl vertex prog", t[TP_VPROG]);
    profile_add("vgl uniforms", t[TP_UNIF]);
    profile_add("vgl streams", t[TP_STREAM]);
    profile_add("vgl gxm draw", t[TP_DRAW]);
    static uint64_t n = 0, draws = 0, vb = 0, fb = 0, vup = 0;
    n++;
    draws += t[TP_COUNT];
    vb += t[TP_VBYTES];
    fb += t[TP_FBYTES];
    vup += t[TP_VUPLOADS];
    if (n == 300) {
        plat_log(PLAT_LOG_INFO, "vgl per stretch: %.0f draws, %.0f vertex uniform uploads, %.0f + %.0f uniform bytes",
                 draws / 300.0, vup / 300.0, vb / 300.0, fb / 300.0);
        n = draws = vb = fb = vup = 0;
    }
}

#else   // (the SDK's vitaGL, or the PC)

bool available() { return false; }
bool read_program(unsigned, const std::vector<std::string> &, int, ProgInfo &out) { out = ProgInfo{}; return false; }
void profile_begin() {}
void profile_end() {}

#endif

std::string describe(const ProgInfo &p) {
    if (!p.ok) return "not read";
    char b[160];
    snprintf(b, sizeof b, "buffers %u / %u bytes; attributes", p.vbuf_bytes, p.fbuf_bytes);
    std::string s = b;
    for (int r : p.attr_reg) s += " " + std::to_string(r);
    s += "; values";
    int used = 0;
    for (const auto &q : p.params) {
        if (q.v_index < 0 && q.f_index < 0) continue;
        used++;
        snprintf(b, sizeof b, " %s(v%d f%d %dx%d)", q.name.c_str(), q.v_index, q.f_index, q.components, q.array);
        s += b;
    }
    s += " (" + std::to_string(used) + " used); samplers";
    for (const auto &sm : p.samplers) s += " " + sm.first + "=" + std::to_string(sm.second);
    return s;
}

}  // namespace gxd
}  // namespace tt
