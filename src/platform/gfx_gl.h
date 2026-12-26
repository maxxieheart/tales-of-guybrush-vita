/* The one OpenGL drawing path shared by the PC (OpenGL 1.x through SDL2) and the Vita
   (vitaGL). Only fixed-function GL that both support: client-side vertex arrays,
   glDrawArrays, RGBA8 textures, glOrtho; the 3D scene renderer (src/engine/render) adds its
   shaders through gl_api.h. The window / context comes from platform.h (plat_video_*). */
#ifndef TOMI_GFX_GL_H
#define TOMI_GFX_GL_H

#include <stdint.h>


/* One vertex of a 2D draw: position in the current ortho space, texture coordinate,
   colour (bytes R, G, B, A; multiplied with the texture). */
typedef struct { float x, y, u, v; uint8_t rgba[4]; } GfxVertex2D;

/* Start a frame: viewport = whole back buffer, clear colour + depth. */
void gfx_gl_begin_frame(int fb_w, int fb_h, float r, float g, float b);

/* 2D drawing in a logical w x h space (origin top left), letterboxed into the back
   buffer with the logical aspect ratio; depth test off, alpha blending on. */
void gfx_gl_set_2d(int fb_w, int fb_h, int logical_w, int logical_h);

/* A w x h RGBA8 texture (rows top to bottom), linear filtering, repeat. 0 = failed. */
unsigned gfx_gl_texture_rgba(int w, int h, const uint8_t *rgba);
void     gfx_gl_texture_free(unsigned tex);

/* A w x h RGBA8 texture with nlevels mip levels (level m is max(w >> m, 1) x max(h >> m, 1)),
   trilinear filtering, repeat. 0 = failed. */
unsigned gfx_gl_texture_mips(int w, int h, int nlevels, const uint8_t *const *levels);
/* A PVRTC texture (bpp 2 or 4, with alpha) uploaded as it is, levels of sizes[m] bytes. Only where
   the GPU reads PVRTC (the Vita: gfx_gl_has_pvrtc); elsewhere 0 and the caller decodes to RGBA8. */
unsigned gfx_gl_texture_pvrtc(int w, int h, int bpp, int nlevels, const uint8_t *const *levels, const int *sizes);
int      gfx_gl_has_pvrtc(void);
/* DXT1 / 3 / 5 (dxt = 1, 3, 5: the PC build's pictures) as they are, where the GPU reads them (the
   Vita: compressed textures are kept when gfx_gl_has_pvrtc); elsewhere 0. */
unsigned gfx_gl_texture_dxt(int w, int h, int dxt, int nlevels, const uint8_t *const *levels, const int *sizes);
extern int gfx_gl_pvrtc_off;   /* 1: PVRTC decoded to RGBA8 here too */

/* 1: the graphics chip may have drawing to do - set as a frame's drawing begins (gfx_gl_begin_frame, the scene
   renderer's gl_begin), 0 again after plat_video_sync. A picture is handed over only at 0: see upload_begin in
   gfx_gl.c (the Vita). */
extern int gfx_gl_drawing;

/* A quad: 4 vertices in strip order (top left, top right, bottom left, bottom right).
   tex 0 = untextured (vertex colour only). */
void gfx_gl_draw_quad(unsigned tex, const GfxVertex2D v[4]);

/* Read one pixel of the back buffer (GL coordinates: origin bottom left). */
void gfx_gl_read_pixel(int x, int y, uint8_t rgba[4]);

const char *gfx_gl_describe(void);   /* "vendor / renderer / version" */

#endif
