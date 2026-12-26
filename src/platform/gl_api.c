/* See gl_api.h. */
#include "gl_api.h"
#include "platform.h"

#ifndef __vita__
#define GL_API_DEFINE(type, name) type gl_api_##name;
GL_API_FUNCTIONS(GL_API_DEFINE)
#undef GL_API_DEFINE

int gl_api_load(void *(*getproc)(const char *name))
{
    int missing = 0;
#define GL_API_LOAD(type, name) \
    if (!(gl_api_##name = (type)getproc(#name))) { plat_log(PLAT_LOG_ERROR, "OpenGL: no %s", #name); missing++; }
    GL_API_FUNCTIONS(GL_API_LOAD)
#undef GL_API_LOAD
    return missing ? -1 : 0;
}
#endif

#ifdef __vita__
/* The Vita: each shader compiled once, then kept in <data>/shader_cache/<fingerprint>.gxp - the
   runtime compiler (libshacccg) took ~25 s of every start (2026-12-17: 16 s the night before,
   before the highlight shaders and the extra variants). The fingerprint is the source's (and the
   type's): a changed shader gets a new file. no-shader-cache.txt in the data folder: always compile. */
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_cache_skip;   /* a program of kept shaders did not link: compile this one from source */
static int cache_off(void)
{
    static int off = -1;
    if (g_cache_skip) return 1;
    if (off < 0) {
        char path[512];
        /* off unless shader-cache-own.txt: vglGetShaderBinary crashed the real Vita's start; vitaGL's own
           cache (HAVE_SHADER_CACHE, our build in tmp/vitagl - CMakeLists.txt) keeps them instead */
        snprintf(path, sizeof path, "%s/shader-cache-own.txt", plat_shared_data_root());
        SceIoStat st;
        off = sceIoGetstat(path, &st) < 0;
        /* a start that died while keeping a shader leaves this marker: the cache stays off */
        snprintf(path, sizeof path, "%s/shader_cache/storing.txt", plat_shared_data_root());
        if (!off && sceIoGetstat(path, &st) >= 0) {
            off = 1;
            plat_log(PLAT_LOG_WARN, "shaders: an earlier start stopped while keeping a shader - the cache is off (delete %s to try again)", path);
        }
    }
    return off;
}

static void cache_path(GLenum type, const char *src, char *out, size_t size)
{
    uint64_t h = 1469598103934665603ULL;   /* FNV-1a 64 */
    h = (h ^ (uint64_t)(type == GL_VERTEX_SHADER ? 'v' : 'f')) * 1099511628211ULL;
    for (const unsigned char *c = (const unsigned char *)src; *c; c++) h = (h ^ *c) * 1099511628211ULL;
    snprintf(out, size, "%s/shader_cache/%c%016llx.gxp", plat_shared_data_root(), type == GL_VERTEX_SHADER ? 'v' : 'f',
             (unsigned long long)h);
}

/* the kept binary into shader s; 0 when there is none (or it is unreadable) */
static int cache_load(GLuint s, const char *path)
{
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) return 0;
    SceOff size = sceIoLseek(fd, 0, SCE_SEEK_END);
    sceIoLseek(fd, 0, SCE_SEEK_SET);
    int ok = 0;
    if (size > 16 && size < 4 * 1024 * 1024) {
        void *buf = malloc((size_t)size);
        if (buf && sceIoRead(fd, buf, (SceSize)size) == (int)size && !memcmp(buf, "GXP", 3)) {
            glShaderBinary(1, &s, 0, buf, (GLsizei)size);
            ok = 1;
        }
        free(buf);
    }
    sceIoClose(fd);
    return ok;
}

static void cache_store(GLuint s, const char *path)
{
    static char buf[1024 * 1024];
    static int marked;
    char dir[512], tmp[560];
    snprintf(dir, sizeof dir, "%s/shader_cache", plat_shared_data_root());
    sceIoMkdir(dir, 0777);   /* fails harmlessly when it is there */
    if (!marked) {   /* (the first keep: a marker until it is done - see cache_off) */
        marked = 1;
        snprintf(tmp, sizeof tmp, "%s/storing.txt", dir);
        SceUID m = sceIoOpen(tmp, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
        if (m >= 0) sceIoClose(m);
    }
    GLsizei len = 0;
    vglGetShaderBinary(s, (GLsizei)sizeof buf, &len, buf);
    if (marked == 1) { marked = 2; snprintf(tmp, sizeof tmp, "%s/storing.txt", dir); sceIoRemove(tmp); }
    if (len <= 16 || len >= (GLsizei)sizeof buf || memcmp(buf, "GXP", 3)) return;
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    SceUID fd = sceIoOpen(tmp, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0) return;
    int good = sceIoWrite(fd, buf, (SceSize)len) == len;
    sceIoClose(fd);
    if (good) { sceIoRemove(path); sceIoRename(tmp, path); }
    else sceIoRemove(tmp);
}
#endif

static GLuint compile(GLenum type, const char *src, const char *what)
{
#ifdef __vita__
    char cpath[600];
    const int use_cache = !cache_off();
    GLuint s = glCreateShader(type);
    /* (the same shader for the source when there is no kept one: one made and deleted unused
       crashed the start, 2026-12-17) */
    if (use_cache) {
        cache_path(type, src, cpath, sizeof cpath);
        SceIoStat st;
        if (sceIoGetstat(cpath, &st) >= 0 && cache_load(s, cpath)) return s;
    }
    const char *parts[1] = { src };
    int n = 1;
#else
    const char *parts[3] = { "#version 100\n", type == GL_FRAGMENT_SHADER ? "precision mediump float;\n" : "", src };
    int n = 3;
    GLuint s = glCreateShader(type);
#endif
    glShaderSource(s, n, parts, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = "";
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        plat_log(PLAT_LOG_ERROR, "%s: %s shader does not compile: %s", what,
                 type == GL_VERTEX_SHADER ? "vertex" : "fragment", log);
        glDeleteShader(s);
        return 0;
    }
#ifdef __vita__
    if (use_cache) cache_store(s, cpath);
#endif
    return s;
}

unsigned gl_api_program(const char *vs_src, const char *fs_src, const char *const *attribs, const char *what)
{
    GLuint vs = compile(GL_VERTEX_SHADER, vs_src, what), fs = compile(GL_FRAGMENT_SHADER, fs_src, what);
    if (!vs || !fs) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    for (int i = 0; attribs && attribs[i]; i++) glBindAttribLocation(p, (GLuint)i, attribs[i]);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024] = "";
        glGetProgramInfoLog(p, sizeof log, NULL, log);
        plat_log(PLAT_LOG_ERROR, "%s: program does not link: %s", what, log);
        glDeleteProgram(p);
#ifdef __vita__
        if (!g_cache_skip && !cache_off()) {   /* kept shaders: drop them, compile from source once */
            char path[600];
            cache_path(GL_VERTEX_SHADER, vs_src, path, sizeof path); sceIoRemove(path);
            cache_path(GL_FRAGMENT_SHADER, fs_src, path, sizeof path); sceIoRemove(path);
            plat_log(PLAT_LOG_INFO, "%s: kept shaders dropped, compiling from source", what);
            g_cache_skip = 1;
            unsigned q = gl_api_program(vs_src, fs_src, attribs, what);
            g_cache_skip = 0;
            return q;
        }
#endif
        return 0;
    }
    return p;
}

/* programs kept for the whole run, by their sources */
static struct { const char *vs, *fs; unsigned prog; } shared[64];
static int nshared;

unsigned gl_api_program_shared(const char *vs, const char *fs, const char *const *attribs, const char *what)
{
    for (int i = 0; i < nshared; i++)
        if (shared[i].vs == vs && shared[i].fs == fs) return shared[i].prog;
    unsigned p = gl_api_program(vs, fs, attribs, what);
    if (p && nshared < 64) { shared[nshared].vs = vs; shared[nshared].fs = fs; shared[nshared].prog = p; nshared++; }
    return p;
}

void gl_api_free_shared(void)
{
    for (int i = 0; i < nshared; i++) glDeleteProgram(shared[i].prog);
    nshared = 0;
}
