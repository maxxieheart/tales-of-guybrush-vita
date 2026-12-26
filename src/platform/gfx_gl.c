/* Shared OpenGL drawing path (PC OpenGL 1.x / Vita vitaGL). See gfx_gl.h. */
#include "gfx_gl.h"
#include "platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __vita__
#include <vitaGL.h>
#include <psp2/gxm.h>
#ifdef TOMI_VITAGL_HOOKS
#include "dxt_store.h"
/* tools/vita/vitagl_tomi.patch (our vitaGL: build it again with tools/vita/build_vitagl.sh when these are missing) */
void *vglTomiTextureMemory(GLuint tex, int dxt, int w, int h, int levels, uint32_t size);
int vglTomiRefused(int *answer);
#endif
#else
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>   /* GL/gl.h on Windows needs APIENTRY / WINGDIAPI */
#endif
#include <GL/gl.h>
#endif

#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

void gfx_gl_begin_frame(int fb_w, int fb_h, float r, float g, float b)
{
    gfx_gl_drawing = 1;
    glViewport(0, 0, fb_w, fb_h);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(r, g, b, 1.0f);
    glClearDepth(1.0);
    glDepthMask(GL_TRUE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void gfx_gl_set_2d(int fb_w, int fb_h, int logical_w, int logical_h)
{
    int vw = fb_w, vh = fb_w * logical_h / logical_w;
    if (vh > fb_h) { vh = fb_h; vw = fb_h * logical_w / logical_h; }
    glViewport((fb_w - vw) / 2, (fb_h - vh) / 2, vw, vh);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, logical_w, logical_h, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

int gfx_gl_drawing;

/* On the Vita vitaGL has the graphics chip copy a picture (sceGxmTransferCopy), and a copy made while the chip draws was
   thought to come out wrong (r34, 2026-12-15; the docks on 2026-12-23). The docks' pictures had another reason, found the
   same day: see gfx_gl_texture_dxt, which no longer goes this way. For the others the wait stays: first the drawing done,
   and at an upload's end the copies done before anything is drawn. loose-uploads.txt in the data folder: without it. */
static void upload_begin(void)
{
#ifdef __vita__
    static int loose = -1, waits;
    if (loose < 0) {
        PlatFile *f = plat_file_open("loose-uploads.txt");
        if (f) plat_file_close(f);
        loose = f != NULL;
        if (loose) plat_log(PLAT_LOG_INFO, "loose-uploads.txt: pictures handed over while the graphics chip draws");
    }
    if (!gfx_gl_drawing || loose) return;
    plat_video_sync();
    if (++waits % 200 == 1) plat_log(PLAT_LOG_DEBUG, "pictures: waited for the graphics chip before an upload (%d times so far)", waits);
#endif
}

static void upload_end(void)
{
#ifdef __vita__
    sceGxmTransferFinish();
#ifdef TOMI_VITAGL_HOOKS
    /* (a copy the chip refuses leaves the picture's memory as it was: another picture's noise) */
    static int seen;
    int answer = 0;
    const int refused = vglTomiRefused(&answer);
    if (refused != seen && seen < 20)
        plat_log(PLAT_LOG_WARN, "pictures: the graphics chip refused %d copies (answer 0x%08x)", refused - seen, (unsigned)answer);
    seen = refused;
#endif
#endif
}

unsigned gfx_gl_texture_rgba(int w, int h, const uint8_t *rgba)
{
    GLuint tex = 0;
    upload_begin();
    glGenTextures(1, &tex);
    if (!tex) return 0;
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
#ifndef __vita__   /* vitaGL: GL_UNPACK_ALIGNMENT is an unknown enum (GL_INVALID_ENUM); rows are packed */
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
#endif
#ifdef __vita__
    /* vitaGL: textures with a side under 16 pixels damage its memory pool (see
       the earlier ports) - the 1 x 1 colours included: made bigger by whole-pixel copies (the same picture, the same coordinates) */
    if (rgba && (w < 16 || h < 16)) {
        int fx = w < 16 ? (16 + w - 1) / w : 1, fy = h < 16 ? (16 + h - 1) / h : 1;
        uint8_t *big = (uint8_t *)malloc((size_t)w * fx * h * fy * 4);
        if (big) {
            for (int y = 0; y < h * fy; y++)
                for (int x = 0; x < w * fx; x++)
                    memcpy(big + ((size_t)y * w * fx + x) * 4, rgba + ((size_t)(y / fy) * w + x / fx) * 4, 4);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w * fx, h * fy, 0, GL_RGBA, GL_UNSIGNED_BYTE, big);
            upload_end();
            free(big);
            return tex;
        }
    }
#endif
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    upload_end();
    return tex;
}

void gfx_gl_texture_free(unsigned tex)
{
    GLuint t = tex;
    if (t) glDeleteTextures(1, &t);
}

void gfx_gl_draw_quad(unsigned tex, const GfxVertex2D v[4])
{
    if (tex) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    } else {
        glDisable(GL_TEXTURE_2D);
    }
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_FLOAT, sizeof v[0], &v[0].x);
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof v[0], v[0].rgba);
    if (tex) {
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glTexCoordPointer(2, GL_FLOAT, sizeof v[0], &v[0].u);
    }
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    if (tex) glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
}

void gfx_gl_read_pixel(int x, int y, uint8_t rgba[4])
{
#ifndef __vita__
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
#endif
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
}

/* ---- textures with mip levels (the game's .d3dtx pictures) ----------------------------- */

#ifndef GL_COMPRESSED_RGBA_PVRTC_4BPPV1_IMG
#define GL_COMPRESSED_RGBA_PVRTC_4BPPV1_IMG 0x8C02
#define GL_COMPRESSED_RGBA_PVRTC_2BPPV1_IMG 0x8C03
#endif

/* The PC release samples its textures anisotropically: mag / min filter 3 (anisotropic), mip
 * filter linear, max anisotropy 4 (oracle glowpost.txt, the voodoo swirl's draws). Without it the
 * swirl's thin rings, seen edge-on, blurred into a band. GL_EXT_texture_filter_anisotropic when the
 * driver has it; TOMI_ANISO=n: another maximum (1: off). */
static float aniso_level(void)
{
    static float level = -1;
    if (level < 0) {
        const char *ext = (const char *)glGetString(GL_EXTENSIONS);
        const char *env = getenv("TOMI_ANISO");
        float want = env ? (float)atof(env) : 4.0f, most = 1;
        level = 1;
        if (ext && strstr(ext, "GL_EXT_texture_filter_anisotropic") && want > 1) {
            glGetFloatv(0x84FF /* GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT */, &most);
            level = want < most ? want : most;
        }
    }
    return level;
}

static GLuint new_texture(int nlevels)
{
    GLuint tex = 0;
    glGenTextures(1, &tex);
    if (!tex) return 0;
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, nlevels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    if (nlevels > 1 && aniso_level() > 1)
        glTexParameterf(GL_TEXTURE_2D, 0x84FE /* GL_TEXTURE_MAX_ANISOTROPY_EXT */, aniso_level());
#ifndef __vita__
    {   /* debug: TOMI_LOD_BIAS=b - the textures' level-of-detail bias (the PC game's is 0) */
        const char *lb = getenv("TOMI_LOD_BIAS");
        if (lb && nlevels > 1) glTexParameterf(GL_TEXTURE_2D, 0x8501 /* GL_TEXTURE_LOD_BIAS */, (float)atof(lb));
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
#endif
#ifndef __vita__
    /* where the chain ends (desktop GL wants it down to 1 x 1 otherwise). vitaGL does not know this
       setting (GL_INVALID_ENUM, which the next upload's error check then reported: "DXT5 upload ...
       GL error 0x500" in every Vita log since r12); it takes the mip count from the levels uploaded,
       which stop at 4 x 4 there (gfx_gl_texture_dxt) */
    glTexParameteri(GL_TEXTURE_2D, 0x813D /* GL_TEXTURE_MAX_LEVEL */, nlevels - 1);
#endif
    return tex;
}

unsigned gfx_gl_texture_mips(int w, int h, int nlevels, const uint8_t *const *levels)
{
    if (nlevels < 1) return 0;
#ifdef __vita__
    /* vitaGL: textures with a side under 16 pixels (see gfx_gl_texture_rgba): the first level only */
    if (w < 16 || h < 16) return gfx_gl_texture_rgba(w, h, levels[0]);
    {   /* (and no level under 16 x 16: an earlier port's rule - such uploads damage vitaGL's memory pool,
           seen later as a crash when textures are freed; this game began freeing them at location
           changes on 2026-12-17 and crashed at its first one) */
        int keep = 1, lw = w / 2, lh = h / 2;
        while (keep < nlevels && lw >= 16 && lh >= 16) { keep++; lw /= 2; lh /= 2; }
        nlevels = keep;
    }
#endif
    upload_begin();
    GLuint tex = new_texture(nlevels);
    if (!tex) return 0;
    for (int m = 0; m < nlevels; m++) {
#ifdef __vita__
        if (m > 0) sceGxmTransferFinish();   /* (the level before may still be in flight: see gfx_gl_texture_dxt) */
#endif
        glTexImage2D(GL_TEXTURE_2D, m, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, levels[m]);
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    upload_end();
    return tex;
}

unsigned gfx_gl_texture_pvrtc(int w, int h, int bpp, int nlevels, const uint8_t *const *levels, const int *sizes)
{
#ifdef __vita__
    if (nlevels < 1) return 0;
    upload_begin();
    GLuint tex = new_texture(nlevels);
    if (!tex) return 0;
    GLenum fmt = bpp == 2 ? GL_COMPRESSED_RGBA_PVRTC_2BPPV1_IMG : GL_COMPRESSED_RGBA_PVRTC_4BPPV1_IMG;
    for (int m = 0; m < nlevels; m++) {
        if (m > 0) sceGxmTransferFinish();   /* (see gfx_gl_texture_dxt) */
        glCompressedTexImage2D(GL_TEXTURE_2D, m, fmt, w, h, 0, sizes[m], levels[m]);
        GLenum err = glGetError();
        if (err != GL_NO_ERROR) {
            static int shown;
            if (shown++ < 20) plat_log(PLAT_LOG_WARN, "PVRTC upload %dx%d %d bpp level %d: GL error 0x%x", w, h, bpp, m, err);
        }
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    upload_end();
    return tex;
#else
    (void)w; (void)h; (void)bpp; (void)nlevels; (void)levels; (void)sizes;
    return 0;   /* desktop GL has no PVRTC: the caller decodes to RGBA8 */
#endif
}

int gfx_gl_pvrtc_off;   /* the game program: pvrtc-off.txt in the data folder (compare the two paths) */

/* DXT1 / 3 / 5 (the PC build's DDS pictures; dxt = 1, 3 or 5) uploaded as they are: on the Vita
   (vitaGL reads S3TC). Elsewhere 0 and the caller decodes to RGBA8. */
unsigned gfx_gl_texture_dxt(int w, int h, int dxt, int nlevels, const uint8_t *const *levels, const int *sizes)
{
#ifdef __vita__
    if (nlevels < 1) return 0;
    /* vitaGL traps (found on the real Vita):
       - a side under 16 pixels damages its memory pool (a crash later in glDeleteTextures): not
         taken here - 0, and the caller decodes the picture to RGBA, which is enlarged;
       - levels under 4 x 4 are copied by a GPU transfer 0 blocks wide, damaging it too: the chain
         stops at its last level of at least 4 x 4;
       - each further level re-allocates the texture's memory while the GPU may still be writing
         the level before: wait for the transfers first (sceGxmTransferFinish). */
    if (w < 16 || h < 16) return 0;
    {
        /* dxt-mips-16.txt in the data folder (or TOMI_DXT_MIPS_16=1): the chain stops at its last
           level of at least 16 x 16, as the RGBA chains do (gfx_gl_texture_mips) - a test for the
           docks' jungle backdrop drawn as blue blocks of noise (the Vita, 573ffdf5) */
        static int min16 = -1;
        if (min16 < 0) {
            PlatFile *f = plat_file_open("dxt-mips-16.txt");
            if (f) plat_file_close(f);
            min16 = f != NULL || getenv("TOMI_DXT_MIPS_16") != NULL;
            if (min16) plat_log(PLAT_LOG_INFO, "dxt-mips-16.txt: compressed pictures' mip levels stop at 16 x 16");
        }
        const int least = min16 ? 16 : 4;
        int keep = 1, lw = w / 2, lh = h / 2;
        while (keep < nlevels && lw >= least && lh >= least) { keep++; lw /= 2; lh /= 2; }
        nlevels = keep;
    }
#ifdef TOMI_VITAGL_HOOKS
    /* The processor puts all levels into the picture's memory itself, in one piece (dxt_store.h). glCompressedTexImage2D
       has the graphics chip copy each level out of a buffer, and the chip refuses DXT3 / DXT5 data that does not start at
       a multiple of 16 bytes there. Each DXT1 picture with a 4 x 4 level (8 bytes) moved everything after it by 8, so
       about every second DXT5 picture kept what its memory had held before: at the docks the clouds showed the beach's
       red wood (2026-12-23). It also asked for the memory again for each level. Nothing to wait for here: nobody reads
       this memory yet. chip-uploads.txt in the data folder: by the graphics chip, as before. */
    static int by_chip = -1;
    if (by_chip < 0) {
        PlatFile *f = plat_file_open("chip-uploads.txt");
        if (f) plat_file_close(f);
        by_chip = f != NULL;
        plat_log(PLAT_LOG_INFO, by_chip ? "chip-uploads.txt: compressed pictures copied by the graphics chip"
                                        : "compressed pictures: put into their memory by the processor");
    }
    int whole = dxt_store_fits(w, h);
    for (int m = 0, lw = w, lh = h; m < nlevels; m++, lw = lw > 1 ? lw / 2 : 1, lh = lh > 1 ? lh / 2 : 1)
        if (!levels[m] || (size_t)sizes[m] < dxt_level_size(lw, lh, dxt)) whole = 0;
    if (!by_chip && whole) {
        GLuint t = new_texture(nlevels);
        if (!t) return 0;
        uint8_t *mem = (uint8_t *)vglTomiTextureMemory(t, dxt, w, h, nlevels, (uint32_t)dxt_chain_size(w, h, dxt, nlevels));
        if (mem) dxt_store(mem, w, h, dxt, nlevels, levels);
        else {
            static int shown;
            if (shown++ < 20) plat_log(PLAT_LOG_WARN, "no memory for a DXT%d picture of %dx%d", dxt, w, h);
        }
        return t;
    }
#endif
    upload_begin();
    GLuint tex = new_texture(nlevels);
    if (!tex) return 0;
    GLenum fmt = dxt == 1 ? 0x83F1 /* GL_COMPRESSED_RGBA_S3TC_DXT1_EXT */
               : dxt == 3 ? 0x83F2 /* DXT3 */ : 0x83F3 /* DXT5 */;
    for (int m = 0; m < nlevels; m++) {
        if (m > 0) sceGxmTransferFinish();
        glCompressedTexImage2D(GL_TEXTURE_2D, m, fmt, w, h, 0, sizes[m], levels[m]);
        GLenum err = glGetError();
        if (err != GL_NO_ERROR) {
            static int shown;
            if (shown++ < 20) plat_log(PLAT_LOG_WARN, "DXT%d upload %dx%d level %d: GL error 0x%x", dxt, w, h, m, err);
        }
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    upload_end();
    return tex;
#else
    (void)w; (void)h; (void)dxt; (void)nlevels; (void)levels; (void)sizes;
    return 0;
#endif
}

int gfx_gl_has_pvrtc(void)
{
#ifdef __vita__
    return !gfx_gl_pvrtc_off;
#else
    return 0;
#endif
}

const char *gfx_gl_describe(void)
{
    static char buf[256];
    const char *ven = (const char *)glGetString(GL_VENDOR);
    const char *ren = (const char *)glGetString(GL_RENDERER);
    const char *ver = (const char *)glGetString(GL_VERSION);
    snprintf(buf, sizeof buf, "%s / %s / %s", ven ? ven : "?", ren ? ren : "?", ver ? ver : "?");
    return buf;
}
