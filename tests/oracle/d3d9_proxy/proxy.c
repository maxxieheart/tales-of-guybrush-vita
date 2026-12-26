/* tomi-vita oracle: a proxy d3d9.dll for the Windows build of Tales of Monkey Island
 * chapter 1 (MonkeyIsland101.exe, GOG, built 2011-01-21) that logs every call the game's Lua
 * scripts make into the engine's script API. docs/verification.md section 2, docs/oracle-howto.md.
 *
 * Placed next to the exe it is loaded instead of the system d3d9.dll. In DllMain (before the
 * exe's static constructors run) it
 *   - replaces LuaFunctionRegObject's constructor (0x512c50) so every (collection, fn, name)
 *     registration gets a logging thunk in place of fn;
 *   - fixes the C runtime's _time64 (0x7b1a49), so os.time() / math.randomseed(os.time()) give
 *     the same numbers on every run;
 *   - counts frames through IDirect3DDevice9::Present;
 *   - with "timing" in the auto script: logs every 60 frames the game's own work per frame (from
 *     the previous Present's return to the next Present, so without the 60 fps cap's sleep),
 *     the time inside Present, and the draw calls per frame.
 * Each thunk writes the call (name, arguments, calling script file:line) and its results to
 * tomi_oracle_<date>_<time>.log next to the exe. If the exe is not the expected build nothing
 * is patched (the log says so) and the game runs as without the DLL.
 *
 * Addresses are for image base 0x400000 (the exe is not ASLR-enabled; offsets are rebased on
 * GetModuleHandle(NULL) anyway). How they were found: docs/verification.md.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EXE_BASE 0x400000u
#define RVA(va) ((va) - EXE_BASE)

/* --- addresses: in MonkeyIsland101.exe, and in MonkeyIsland102.exe to 105.exe (the same in all four; found by
 * matching the functions' code, each found once) ------------------------------------------------ */
static int g_later;   /* the program is one of chapters 2 to 5 */
#define A_(ch1, later) (g_later ? (later) : (ch1))
#define A_REG_CTOR     A_(0x512c50u, 0x513140u)   /* LuaFunctionRegObject::LuaFunctionRegObject(coll&, fn, name) */
#define A_TIME64       A_(0x7b1a49u, 0x7b2909u)   /* CRT _time64 */
#define A_GETTOP       A_(0x5ae240u, 0x5af890u)
#define A_TYPE         A_(0x5ae400u, 0x5afa50u)
#define A_TONUMBER     A_(0x5ae5d0u, 0x5afc20u)
#define A_TOBOOLEAN    A_(0x5ae650u, 0x5afca0u)
#define A_TOLSTRING    A_(0x5ae680u, 0x5afcd0u)
#define A_GETSTACK     A_(0x6673e0u, 0x668550u)
#define A_GETINFO      A_(0x6681d0u, 0x669340u)

/* the constructor's 26 bytes (checked before patching) */
static const unsigned char reg_ctor_code[] = {
    0x8b,0x54,0x24,0x08, 0x8b,0xc1, 0x8b,0x4c,0x24,0x0c, 0x89,0x08, 0x8b,0x4c,0x24,0x04,
    0x89,0x50,0x04, 0x8b,0x11, 0x89,0x50,0x08, 0x89,0x01 };
static const unsigned char time64_code[] = { 0x8b,0xff,0x55,0x8b,0xec,0x51,0x51,0x8d,0x45,0xf8 };
static const unsigned char gettop_code[] = {
    0x8b,0x4c,0x24,0x04, 0x8b,0x41,0x08, 0x2b,0x41,0x0c, 0xc1,0xf8,0x03, 0xc3 };

/* --- Lua 5.1 (float lua_Number), called inside the exe ------------------------------------- */
typedef struct lua_State lua_State;
typedef int (*lua_CFunction)(lua_State *);
typedef struct lua_Debug {          /* stock 5.1 layout, 0x64 bytes */
    int event; const char *name, *namewhat, *what, *source;
    int currentline, nups, linedefined, lastlinedefined;
    char short_src[60];
    int i_ci;
} lua_Debug;

static int   (*p_gettop)(lua_State *);
static int   (*p_type)(lua_State *, int);
static float (*p_tonumber)(lua_State *, int);
static int   (*p_toboolean)(lua_State *, int);
static const char *(*p_tolstring)(lua_State *, int, size_t *);
static int   (*p_getstack)(lua_State *, int, lua_Debug *);
static int   (*p_getinfo)(lua_State *, const char *, lua_Debug *);
/* naming agent tables (agent:<name>): lua_next 0x5af290 (from luaB_next 0x793940), lua_touserdata
 * 0x5ae790 (full userdata: block + 0x18); a script object's table holds one full userdata whose
 * first word is the ScriptObject (GetScriptObject 0x5183b0); ScriptObject +0x30 the object,
 * +0x34 its MetaClassDescription - Agent's is the global at 0x9257ec (GetAgentObject 0x6799e0);
 * Agent +0x30 its name, an MSVC std::string (inline below 16 bytes, length +0x40, capacity
 * +0x44; AgentGetName 0x6cc720). Read only, no allocation: the game is not disturbed. */
#define A_NEXT         A_(0x5af290u, 0x5b08e0u)
#define A_TOUSERDATA   A_(0x5ae790u, 0x5afde0u)
#define A_AGENT_DESC   A_(0x9257ecu, 0x9267d4u)
static int   (*p_next)(lua_State *, int);
static void *(*p_touserdata)(lua_State *, int);
static void  (*p_settop)(lua_State *, int);
static int   (*p_loadbuffer)(lua_State *, const char *, size_t, const char *);
static int   (*p_pcall)(lua_State *, int, int, int);
#define A_SETTOP       A_(0x5ae250u, 0x5af8a0u)
#define A_LOADBUFFER   A_(0x5afc50u, 0x5b12a0u)   /* luaL_loadbuffer (from luaB_loadstring 0x793a70) */
#define A_PCALL        A_(0x5aefd0u, 0x5b0620u)   /* lua_pcall (from luaB_pcall 0x793dc0) */

/* --- background mode: tomi_oracle_auto.txt next to the exe ---------------------------------
 * (or the file named by the environment variable TOMI_ORACLE_AUTO, as tools/run_oracle.cmd sets
 * it). Without one the DLL only logs. With it:
 *   offscreen            the game runs windowed, its window far off the screen, never takes
 *                        focus, the mouse cursor and global keyboard state are left alone;
 *   shot <frame>         saves the frame drawn at that frame number (the back buffer just before
 *                        Present) as shot_<frame>.bmp in TOMI_ORACLE_SHOTDIR (else next to the
 *                        exe): the real game's picture, to compare with the port's;
 *   <frame> <lua chunk>  runs the chunk once between frames on/after that frame, on the Lua
 *                        main thread (e.g. "1200 ThreadStart(Game_New)": engine calls that need
 *                        a script thread must go through ThreadStart).
 * Lines starting with '#' are comments. */
#define MAX_AUTO 512
static struct { unsigned long frame; char code[512]; } g_auto[MAX_AUTO];
static int g_nauto, g_iauto, g_in_auto, g_offscreen;
#define MAX_SHOTS 64
static unsigned long g_shots[MAX_SHOTS];
static int g_nshots;
static HWND g_game_wnd, g_user_fg;   /* the game's window; the window the user last had in front */
/* The chunks run from the frame hook (an idle menu makes no script calls at all) on the Lua
 * main thread, G(L)->mainthread. g_G is the global block of the state last seen in an API call;
 * lua_close (hooked) clears it, so a closed state is never used. Lua 5.1 layout (checked in
 * lua_close 0x668820): L->l_G at +0x10, G->mainthread at +0x64. */
#define A_CLOSE        A_(0x668820u, 0x669990u)
static const unsigned char close_code[] = { 0x8b,0x44,0x24,0x04, 0x8b,0x48,0x10, 0x56, 0x8b,0x71,0x64 };
static void *volatile g_G;
static void (*g_close_tramp)(lua_State *);
#define OFF_X (-6000)
#define OFF_Y (-6000)

/* --- state ---------------------------------------------------------------------------------- */
#define MAX_FN 1024
typedef struct RegObj { const char *name; lua_CFunction fn; struct RegObj *next; } RegObj;

static unsigned char *g_base;
static int        g_active;            /* patches applied */
static FILE      *g_log;
static CRITICAL_SECTION g_cs;
static lua_CFunction g_orig[MAX_FN];
static const char   *g_name[MAX_FN];
static int        g_nfn;
static unsigned char *g_thunks;
static unsigned long g_seq;
static unsigned long g_frame;
static void      *g_frames[256];       /* stack addresses of the API calls in progress */
static int        g_depth;
static lua_State *g_threads[4096];
static int        g_nthreads;
static LARGE_INTEGER g_t0, g_freq;
static long long  g_fixed_time = 1262347200;   /* 2010-01-01 12:00:00 UTC; TOMI_ORACLE_TIME overrides */
static char       g_dir[MAX_PATH];

static void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logf_(const char *fmt, ...)
{
    va_list ap;
    if (!g_log) return;
    va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
}

static int thread_id(lua_State *L)
{
    int i;
    for (i = 0; i < g_nthreads; i++) if (g_threads[i] == L) return i;
    if (g_nthreads < (int)(sizeof g_threads / sizeof *g_threads)) { g_threads[g_nthreads] = L; return g_nthreads++; }
    return -1;
}

/* the agent behind the table at stack index i (> 0), or 0; copies its name into buf */
static int agent_name(lua_State *L, int i, char *buf, size_t size)
{
    int top = p_gettop(L), found = 0;
    unsigned char *so = NULL;
    p_settop(L, top + 1);                 /* pushes nil: the first key */
    while (p_next(L, i)) {                /* key at -2, value at -1 */
        if (p_type(L, -1) == 7) {
            void **ud = (void **)p_touserdata(L, -1);
            if (ud && !IsBadReadPtr(ud, sizeof *ud)) so = (unsigned char *)*ud;
            break;
        }
        p_settop(L, -2);                  /* pop the value, keep the key */
    }
    p_settop(L, top);
    if (so && !IsBadReadPtr(so, 0x38) &&
        *(unsigned char **)(so + 0x34) == g_base + RVA(A_AGENT_DESC)) {
        unsigned char *a = *(unsigned char **)(so + 0x30);
        if (a && !IsBadReadPtr(a + 0x30, 0x18)) {
            size_t n = *(size_t *)(a + 0x40), cap = *(size_t *)(a + 0x44);
            const char *s = cap >= 16 ? *(const char **)(a + 0x30) : (const char *)(a + 0x30);
            if (n < size && s && !IsBadReadPtr(s, n)) {
                memcpy(buf, s, n);
                buf[n] = 0;
                found = 1;
            }
        }
    }
    return found;
}

static double elapsed_ms(void)
{
    LARGE_INTEGER t; QueryPerformanceCounter(&t);
    return (double)(t.QuadPart - g_t0.QuadPart) * 1000.0 / (double)g_freq.QuadPart;
}

/* one Lua value, read without changing the stack (no lua_tolstring on numbers: it converts) */
static void put_value(lua_State *L, int i)
{
    int t = p_type(L, i);
    switch (t) {
    case -1: fputs("none", g_log); break;
    case 0:  fputs("nil", g_log); break;
    case 1:  fputs(p_toboolean(L, i) ? "true" : "false", g_log); break;
    case 2:  fputs("lightuserdata", g_log); break;
    case 3:  fprintf(g_log, "%.9g", (double)p_tonumber(L, i)); break;
    case 4: {
        size_t n = 0, k; const char *s = p_tolstring(L, i, &n);
        fputc('"', g_log);
        for (k = 0; s && k < n && k < 300; k++) {
            unsigned char c = (unsigned char)s[k];
            if (c == '"' || c == '\\') { fputc('\\', g_log); fputc(c, g_log); }
            else if (c == '\n') fputs("\\n", g_log);
            else if (c == '\t') fputs("\\t", g_log);
            else if (c == '\r') fputs("\\r", g_log);
            else if (c < 32 || c == 127) fprintf(g_log, "\\x%02x", c);
            else fputc(c, g_log);
        }
        if (n > 300) fprintf(g_log, "...(%u)", (unsigned)n);
        fputc('"', g_log);
        break; }
    case 5: {
        char nm[256];
        if (agent_name(L, i, nm, sizeof nm)) fprintf(g_log, "agent:%s", nm);
        else fputs("table", g_log);
        break; }
    case 6:  fputs("function", g_log); break;
    case 7:  fputs("userdata", g_log); break;
    case 8:  fputs("thread", g_log); break;
    default: fprintf(g_log, "type%d", t); break;
    }
}

/* a list of agents (SceneGetAgents' result) as " {name name ...}", in the table's order */
static void put_agent_list(lua_State *L, int i)
{
    int top = p_gettop(L), n = 0;
    char nm[256];
    fputs(" {", g_log);
    p_settop(L, top + 1);                 /* nil: the first key */
    while (p_next(L, i)) {
        if (n++) fputc(' ', g_log);
        if (agent_name(L, top + 2, nm, sizeof nm)) fputs(nm, g_log);
        else fputc('?', g_log);
        p_settop(L, top + 1);             /* pop the value, keep the key */
    }
    p_settop(L, top);
    fputc('}', g_log);
}

static void put_range(lua_State *L, int from, int to)
{
    int i;
    for (i = from; i <= to; i++) { if (i > from) fputs(", ", g_log); put_value(L, i); }
}

/* the calling script's file:line (level 1 = the function that called this C function) */
static void put_where(lua_State *L)
{
    lua_Debug ar;
    memset(&ar, 0, sizeof ar);
    if (p_getstack(L, 1, &ar) && p_getinfo(L, "Sl", &ar)) {
        ar.short_src[sizeof ar.short_src - 1] = 0;
        fprintf(g_log, "%s:%d", ar.short_src, ar.currentline);
    } else fputs("?", g_log);
}

/* Called by every thunk: log, call the real function, log its results.
 * Line format (tab-separated):
 *   >  seq  frame  ms  thread  depth  name  file:line  args
 *   <  seq  frame  ms  thread  depth  name  nres|yield  results
 * A call that raises a Lua error (longjmp / exception) has no '<' line. */
/* run the next background-mode chunk on this thread, leaving its stack as it was */
static void run_auto(lua_State *L)
{
    const char *c = g_auto[g_iauto].code;
    int top = p_gettop(L), r;
    g_in_auto = 1;
    logf_("# auto frame %lu: %s\n", g_frame, c);
    if (g_log) fflush(g_log);
    r = p_loadbuffer(L, c, strlen(c), "=oracle_auto");
    if (r == 0) r = p_pcall(L, 0, 0, 0);
    if (r != 0) {
        const char *m = p_type(L, -1) == 4 ? p_tolstring(L, -1, NULL) : "?";
        logf_("# auto error %d: %s\n", r, m ? m : "?");
    }
    p_settop(L, top);
    logf_("# auto done\n");
    if (g_log) fflush(g_log);
    g_iauto++;
    g_in_auto = 0;
}

int __cdecl tomi_oracle_call(int idx, lua_State *L)
{
    unsigned long seq; int top, n, tid, depth;
    void *sp = __builtin_frame_address(0);
    if (!g_log) return g_orig[idx](L);
    g_G = *(void **)((char *)L + 0x10);           /* L->l_G: the live Lua state's global block */
    EnterCriticalSection(&g_cs);
    /* calls whose frames lie at or below ours have left by an error (longjmp / throw):
     * drop them, so the depth stays right (coroutines share the one C stack in Lua 5.1) */
    while (g_depth > 0 && (char *)g_frames[g_depth - 1] <= (char *)sp) g_depth--;
    seq = ++g_seq; tid = thread_id(L); depth = g_depth;
    if (g_depth < (int)(sizeof g_frames / sizeof *g_frames)) g_frames[g_depth++] = sp;
    top = p_gettop(L);
    fprintf(g_log, ">\t%lu\t%lu\t%.1f\t%d\t%d\t%s\t", seq, g_frame, elapsed_ms(), tid, depth, g_name[idx]);
    put_where(L);
    fputc('\t', g_log);
    put_range(L, 1, top);
    fputc('\n', g_log);
    LeaveCriticalSection(&g_cs);

    n = g_orig[idx](L);

    EnterCriticalSection(&g_cs);
    if (!g_log) { LeaveCriticalSection(&g_cs); return n; }
    g_depth = depth;
    fprintf(g_log, "<\t%lu\t%lu\t%.1f\t%d\t%d\t%s\t", seq, g_frame, elapsed_ms(), tid, depth, g_name[idx]);
    if (n < 0) fputs("yield", g_log);
    else {
        top = p_gettop(L);
        fprintf(g_log, "%d\t", n);
        put_range(L, top - n + 1 > 1 ? top - n + 1 : 1, top);
        if (n == 1 && top >= 1 && p_type(L, top) == 5 && !strcmp(g_name[idx], "SceneGetAgents"))
            put_agent_list(L, top);
    }
    fputc('\n', g_log);
    LeaveCriticalSection(&g_cs);
    return n;
}

/* thunk i:  push [esp+4] ; push i ; mov eax, tomi_oracle_call ; call eax ; add esp, 8 ; ret */
#define THUNK_SIZE 32
static lua_CFunction make_thunk(int i)
{
    unsigned char *t = g_thunks + i * THUNK_SIZE;
    unsigned int f = (unsigned int)(UINT_PTR)tomi_oracle_call;
    t[0] = 0xff; t[1] = 0x74; t[2] = 0x24; t[3] = 0x04;
    t[4] = 0x68; memcpy(t + 5, &i, 4);
    t[9] = 0xb8; memcpy(t + 10, &f, 4);
    t[14] = 0xff; t[15] = 0xd0;
    t[16] = 0x83; t[17] = 0xc4; t[18] = 0x08;
    t[19] = 0xc3;
    return (lua_CFunction)(void *)t;
}

/* replacement for LuaFunctionRegObject's constructor (MSVC __thiscall, callee pops 12) */
static RegObj *__attribute__((thiscall)) reg_hook(RegObj *self, RegObj **coll, lua_CFunction fn, const char *name)
{
    lua_CFunction use = fn;
    if (g_nfn < MAX_FN) {
        g_orig[g_nfn] = fn; g_name[g_nfn] = name;
        use = make_thunk(g_nfn);
        logf_("#reg\t%d\t%s\t%08x\n", g_nfn, name,
              (unsigned)((unsigned char *)fn - g_base) + EXE_BASE);
        g_nfn++;
    } else logf_("# too many registrations, %s not wrapped\n", name);
    self->name = name;
    self->fn = use;
    self->next = *coll;
    *coll = self;
    return self;
}

/* lua_close: forget the state, then the original (its first 7 bytes run from a trampoline) */
static void __cdecl close_hook(lua_State *L)
{
    g_G = NULL;
    logf_("# lua_close at frame %lu\n", g_frame);
    g_close_tramp(L);
}

static int make_close_hook(unsigned char *at)
{
    unsigned char *t = VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    int rel;
    if (!t) return 0;
    memcpy(t, at, 7);                         /* mov eax,[esp+4] ; mov ecx,[eax+0x10] */
    t[7] = 0xe9; rel = (int)((at + 7) - (t + 12)); memcpy(t + 8, &rel, 4);
    g_close_tramp = (void (*)(lua_State *))(void *)t;
    return 1;
}

/* replacement for _time64 */
static long long __cdecl time64_hook(long long *t)
{
    if (t) *t = g_fixed_time;
    return g_fixed_time;
}

static int patch_jmp(unsigned char *at, void *to)
{
    DWORD old;
    int rel = (int)((unsigned char *)to - (at + 5));
    if (!VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &old)) return 0;
    at[0] = 0xe9; memcpy(at + 1, &rel, 4);
    VirtualProtect(at, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, 5);
    return 1;
}

/* --- frame counter: IDirect3D9::CreateDevice -> IDirect3DDevice9::Present ------------------ */
typedef HRESULT (WINAPI *Present_t)(void *, const RECT *, const RECT *, HWND, const void *);
typedef HRESULT (WINAPI *CreateDevice_t)(void *, UINT, int, HWND, DWORD, void *, void **);
static Present_t g_present;
static CreateDevice_t g_create_device;

/* --- screenshots: the back buffer -> a system-memory surface -> a 24-bit BMP -----------------
 * IDirect3DDevice9 vtable: 18 GetBackBuffer, 28 CreateRenderTarget, 32 GetRenderTargetData,
 * 34 StretchRect, 36 CreateOffscreenPlainSurface; IDirect3DSurface9: 2 Release, 12 GetDesc,
 * 13 LockRect, 14 UnlockRect. A multisampled back buffer is first resolved into a plain render
 * target (StretchRect). Formats X8R8G8B8 / A8R8G8B8 (bytes B, G, R, x) only. */
typedef HRESULT (WINAPI *GetBackBuffer_t)(void *, UINT, UINT, int, void **);
typedef HRESULT (WINAPI *CreateRT_t)(void *, UINT, UINT, int, int, DWORD, BOOL, void **, void *);
typedef HRESULT (WINAPI *GetRTData_t)(void *, void *, void *);
typedef HRESULT (WINAPI *StretchRect_t)(void *, void *, const RECT *, void *, const RECT *, int);
typedef HRESULT (WINAPI *CreateOffscreen_t)(void *, UINT, UINT, int, int, void **, void *);
typedef ULONG (WINAPI *Release_t)(void *);
typedef HRESULT (WINAPI *GetDesc_t)(void *, void *);
typedef struct { INT Pitch; void *pBits; } LockedRect;
typedef HRESULT (WINAPI *LockRect_t)(void *, LockedRect *, const RECT *, DWORD);
typedef HRESULT (WINAPI *UnlockRect_t)(void *);
#define VT(obj, i) ((*(void ***)(obj))[i])

static void release_(void *o) { if (o) ((Release_t)VT(o, 2))(o); }

/* a surface (render target or back buffer) -> <shot dir>\<name>.bmp; X8R8G8B8 / A8R8G8B8 only */
static void save_surface(void *dev, void *bb, const char *name)
{
    void *rt = NULL, *sys = NULL, *src;
    DWORD d[8];
    LockedRect lr;
    char path[MAX_PATH + 64];
    const char *dir = getenv("TOMI_ORACLE_SHOTDIR");
    HRESULT hr;
    ((GetDesc_t)VT(bb, 12))(bb, d);   /* Format, Type, Usage, Pool, MultiSampleType, Quality, W, H */
    src = bb;
    if (d[4]) {   /* multisampled: resolve first */
        hr = ((CreateRT_t)VT(dev, 28))(dev, d[6], d[7], (int)d[0], 0, 0, FALSE, &rt, NULL);
        if (SUCCEEDED(hr)) hr = ((StretchRect_t)VT(dev, 34))(dev, bb, NULL, rt, NULL, 0);
        if (FAILED(hr)) { logf_("# shot %lu: resolve %08lx\n", g_frame, (unsigned long)hr); goto done; }
        src = rt;
    }
    hr = ((CreateOffscreen_t)VT(dev, 36))(dev, d[6], d[7], (int)d[0], 2 /* SYSTEMMEM */, &sys, NULL);
    if (SUCCEEDED(hr)) hr = ((GetRTData_t)VT(dev, 32))(dev, src, sys);
    if (FAILED(hr)) { logf_("# shot %lu: copy %08lx (format %lu)\n", g_frame, (unsigned long)hr, d[0]); goto done; }
    if (d[0] != 21 && d[0] != 22) { logf_("# shot %lu: format %lu not handled\n", g_frame, d[0]); goto done; }
    hr = ((LockRect_t)VT(sys, 13))(sys, &lr, NULL, 0x10 /* READONLY */);
    if (FAILED(hr)) { logf_("# shot %lu: lock %08lx\n", g_frame, (unsigned long)hr); goto done; }
    snprintf(path, sizeof path, "%s%s%s.bmp", dir && *dir ? dir : g_dir, dir && *dir ? "\\" : "", name);
    {
        FILE *f = fopen(path, "wb");
        UINT w = d[6], h = d[7], row = (w * 3 + 3) & ~3u, y, x;
        if (f) {
            unsigned char hd[54] = {'B', 'M'};
            unsigned char *line = malloc(row);
            DWORD size = 54 + row * h;
            memcpy(hd + 2, &size, 4); hd[10] = 54; hd[14] = 40;
            memcpy(hd + 18, &w, 4); memcpy(hd + 22, &h, 4); hd[26] = 1; hd[28] = 24;
            fwrite(hd, 1, 54, f);
            for (y = 0; y < h && line; y++) {   /* BMP rows bottom to top */
                const unsigned char *p = (const unsigned char *)lr.pBits + (size_t)(h - 1 - y) * lr.Pitch;
                memset(line, 0, row);
                for (x = 0; x < w; x++) { line[x * 3] = p[x * 4]; line[x * 3 + 1] = p[x * 4 + 1]; line[x * 3 + 2] = p[x * 4 + 2]; }
                fwrite(line, 1, row, f);
            }
            free(line);
            fclose(f);
            logf_("# shot %lu: %ux%u -> %s\n", g_frame, w, h, path);
        } else {
            logf_("# shot %lu: cannot write %s\n", g_frame, path);
        }
    }
    ((UnlockRect_t)VT(sys, 14))(sys);
done:
    release_(sys);
    release_(rt);
}

static void save_shot(void *dev)
{
    void *bb = NULL;
    char name[64];
    HRESULT hr = ((GetBackBuffer_t)VT(dev, 18))(dev, 0, 0, 0, &bb);
    if (FAILED(hr) || !bb) { logf_("# shot %lu: GetBackBuffer %08lx\n", g_frame, (unsigned long)hr); return; }
    snprintf(name, sizeof name, "shot_%lu", g_frame);
    save_surface(dev, bb, name);
    release_(bb);
}

/* --- "timing": per-frame work, Present time and draw calls, summed over 60 frames --------- */
static int g_timing;
static unsigned long g_draws;
static LARGE_INTEGER g_after_present;
static double g_t_work, g_t_work_max, g_t_pres, g_t_pres_max;
static unsigned long g_t_draws, g_t_draws_max, g_t_n;
static double qpc_ms(LARGE_INTEGER a, LARGE_INTEGER b) { return (double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)g_freq.QuadPart; }
static void timing_frame(double work, double pres)
{
    g_t_work += work; if (work > g_t_work_max) g_t_work_max = work;
    g_t_pres += pres; if (pres > g_t_pres_max) g_t_pres_max = pres;
    g_t_draws += g_draws; if (g_draws > g_t_draws_max) g_t_draws_max = g_draws;
    g_draws = 0;
    if (++g_t_n == 60) {
        logf_("# timing frame %lu: work avg %.2f max %.2f ms, present avg %.2f max %.2f ms, draws avg %lu max %lu\n",
              g_frame, g_t_work / 60.0, g_t_work_max, g_t_pres / 60.0, g_t_pres_max, g_t_draws / 60, g_t_draws_max);
        g_t_work = g_t_work_max = g_t_pres = g_t_pres_max = 0; g_t_draws = g_t_draws_max = g_t_n = 0;
    }
}

static HRESULT WINAPI present_hook(void *dev, const RECT *a, const RECT *b, HWND w, const void *r)
{
    LARGE_INTEGER t_enter;
    double t_work = 0;
    QueryPerformanceCounter(&t_enter);
    if (g_timing && g_after_present.QuadPart) t_work = qpc_ms(g_after_present, t_enter);
    {
        int i;
        for (i = 0; i < g_nshots; i++)
            if (g_shots[i] == g_frame + 1) save_shot(dev);   /* the frame this Present shows */
    }
    EnterCriticalSection(&g_cs);
    g_frame++;
    if (g_log && (g_frame % 60) == 0) fflush(g_log);
    LeaveCriticalSection(&g_cs);
    if (g_offscreen) {
        /* never keep the user's focus: if the game's window got in front (D3D can activate
         * its focus window), give it back at once */
        static LARGE_INTEGER last;
        LARGE_INTEGER now;
        HWND fg = GetForegroundWindow();
        if (fg && fg != g_game_wnd) g_user_fg = fg;
        else if (fg && fg == g_game_wnd && g_user_fg && IsWindow(g_user_fg)) {
            SetForegroundWindow(g_user_fg);
            logf_("# frame %lu: focus given back\n", g_frame);
        }
        /* the next scripted chunk, between frames (no Lua code is running then: any API call
         * still on our list lies below this stack frame, i.e. was left by an error) */
        if (g_iauto < g_nauto && !g_in_auto && g_frame >= g_auto[g_iauto].frame && g_G) {
            char *sp = __builtin_frame_address(0);
            int d = g_depth;
            while (d > 0 && (char *)g_frames[d - 1] <= sp) d--;
            if (d == 0) {
                lua_State *ms = *(lua_State **)((char *)g_G + 0x64);
                if (ms && *(void **)((char *)ms + 0x10) == g_G) run_auto(ms);
                else { logf_("# auto: no main thread, skipped\n"); g_iauto++; }
            }
        }
        /* at most 60 frames a second (vsync is off in this mode) */
        QueryPerformanceCounter(&now);
        if (last.QuadPart) {
            double ms = (double)(now.QuadPart - last.QuadPart) * 1000.0 / (double)g_freq.QuadPart;
            if (ms < 16.0) Sleep((DWORD)(16.6 - ms));
        }
        QueryPerformanceCounter(&last);
    }
    {
        static int bad;
        LARGE_INTEGER t0, t1;
        HRESULT hr;
        QueryPerformanceCounter(&t0);
        hr = g_present(dev, a, b, w, r);
        QueryPerformanceCounter(&t1);
        if (hr != 0 && bad < 20) { bad++; logf_("# Present frame %lu: hr %08lx\n", g_frame, (unsigned long)hr); }
        if (g_timing) {
            if (g_after_present.QuadPart) timing_frame(t_work, qpc_ms(t0, t1));
            g_after_present = t1;
        }
        return hr;
    }
}

static void patch_vtbl(void **vt, int idx, void *fn, void **orig)
{
    DWORD old;
    if (*orig) return;
    if (!VirtualProtect(&vt[idx], sizeof(void *), PAGE_READWRITE, &old)) return;
    *orig = vt[idx]; vt[idx] = fn;
    VirtualProtect(&vt[idx], sizeof(void *), old, &old);
}

/* D3DPRESENT_PARAMETERS: force windowed (background mode) */
static void force_windowed(void *pp)
{
    DWORD *p = pp;
    if (!p) return;
    p[8] = TRUE;      /* Windowed */
    p[12] = 0;        /* FullScreen_RefreshRateInHz */
    p[13] = 0x80000000u;  /* PresentationInterval IMMEDIATE: an off-screen window has no monitor
                           * whose vertical sync Present could wait for */
}

typedef HRESULT (WINAPI *Reset_t)(void *, void *);
static Reset_t g_reset;
static HRESULT WINAPI reset_hook(void *dev, void *pp)
{
    if (g_offscreen) force_windowed(pp);
    logf_("# Reset at frame %lu\n", g_frame);
    return g_reset(dev, pp);
}

/* --- draw trace: "trace <frame> <prim counts...>" -----------------------------------------
 * On that frame every draw call is logged ("#D": primitive count, vertices, the shaders by a CRC
 * of their bytecode, render target, blend / depth / fog render states). Draws whose primitive
 * count is in the list also log the vertex and pixel shader constants set so far ("#C") and save
 * both shaders' bytecode as sh_<crc>.bin in the shot folder (disassemble with tmp/d3ddis.py).
 * IDirect3DDevice9 vtable: 37 SetRenderTarget, 57 SetRenderState, 81 DrawPrimitive,
 * 82 DrawIndexedPrimitive, 91 CreateVertexShader, 92 SetVertexShader, 94
 * SetVertexShaderConstantF, 106 CreatePixelShader, 107 SetPixelShader, 109 SetPixelShaderConstantF. */
static unsigned long g_trace_frame, g_trace_step;   /* "tracestep <n>": again every n frames */
static unsigned g_trace_prims[32];
static int g_ntrace_prims, g_trace_draw;
static int g_snaps[64], g_nsnaps;
static UINT g_draw_min;   /* the indexed draw's first vertex (base + min index) */   /* "snap <draw numbers...>": render target 0 saved before these draws */
static float g_vsc[256][4], g_psc[224][4];
static DWORD g_rs[256];
static void *g_cur_vs, *g_cur_ps, *g_cur_rt;
#define MAX_SH 1024
static struct { void *obj; unsigned crc, len; DWORD *code; int saved; } g_sh[MAX_SH];
static int g_nsh;
static unsigned crc32_(const unsigned char *b, unsigned n)
{
    unsigned c = 0xffffffffu, i, k;
    for (i = 0; i < n; i++) { c ^= b[i]; for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1))); }
    return ~c;
}
static int sh_find(void *o) { int i; for (i = 0; i < g_nsh; i++) if (g_sh[i].obj == o) return i; return -1; }
static unsigned sh_crc(void *o) { int i = sh_find(o); return i < 0 ? 0 : g_sh[i].crc; }
static void sh_add(void *o, const DWORD *code)
{
    unsigned n = 1;
    if (!o || !code || g_nsh >= MAX_SH) return;
    while (n < 65536 && code[n] != 0x0000FFFFu) n++;
    n++;
    g_sh[g_nsh].obj = o; g_sh[g_nsh].len = n * 4; g_sh[g_nsh].crc = crc32_((const unsigned char *)code, n * 4);
    g_sh[g_nsh].code = malloc(n * 4);
    if (g_sh[g_nsh].code) memcpy(g_sh[g_nsh].code, code, n * 4);
    g_sh[g_nsh].saved = 0;
    g_nsh++;
}
static void sh_save(void *o)
{
    int i = sh_find(o);
    char path[MAX_PATH];
    const char *dir = getenv("TOMI_ORACLE_SHOTDIR");
    FILE *f;
    if (i < 0 || g_sh[i].saved || !g_sh[i].code) return;
    snprintf(path, sizeof path, "%s\\sh_%08x.bin", dir ? dir : ".", g_sh[i].crc);
    f = fopen(path, "wb");
    if (f) { fwrite(g_sh[i].code, 1, g_sh[i].len, f); fclose(f); }
    g_sh[i].saved = 1;
}
static int tracing(void)
{
    static unsigned long last;
    const unsigned long f = g_frame + 1;
    if (!g_trace_frame || (f != g_trace_frame && !(g_trace_step && f > g_trace_frame && (f - g_trace_frame) % g_trace_step == 0))) return 0;
    if (f != last) { last = f; g_trace_draw = 0; }
    return 1;
}

typedef HRESULT (WINAPI *SetRS_t)(void *, DWORD, DWORD);
typedef HRESULT (WINAPI *SetRT_t)(void *, DWORD, void *);
typedef HRESULT (WINAPI *DrawP_t)(void *, int, UINT, UINT);
typedef HRESULT (WINAPI *DrawIP_t)(void *, int, INT, UINT, UINT, UINT, UINT);
typedef HRESULT (WINAPI *CreateSh_t)(void *, const DWORD *, void **);
typedef HRESULT (WINAPI *SetSh_t)(void *, void *);
typedef HRESULT (WINAPI *SetConst_t)(void *, UINT, const float *, UINT);
static SetRS_t g_setrs; static SetRT_t g_setrt; static DrawP_t g_drawp; static DrawIP_t g_drawip;
typedef HRESULT (WINAPI *Clear_t)(void *, DWORD, const void *, DWORD, DWORD, float, DWORD);
static Clear_t g_clear;
static CreateSh_t g_cvs, g_cps; static SetSh_t g_svs, g_sps; static SetConst_t g_svc, g_spc;

typedef HRESULT (WINAPI *GetRS_t)(void *, DWORD, DWORD *);
typedef HRESULT (WINAPI *GetObj_t)(void *, void **);
typedef HRESULT (WINAPI *GetRT_t)(void *, DWORD, void **);
typedef HRESULT (WINAPI *GetConst_t)(void *, UINT, float *, UINT);
typedef HRESULT (WINAPI *GetFunc_t)(void *, void *, UINT *);
static void *g_dev;
/* the device's own state at the draw (the effects may set it through state blocks) */
static void query_state(void)
{
    static const int st[] = {7, 14, 15, 19, 20, 22, 23, 24, 27, 28, 168, 171, 206, 207, 208};
    int i;
    void *o = NULL;
    if (!g_dev) return;
    for (i = 0; i < (int)(sizeof st / sizeof st[0]); i++) ((GetRS_t)VT(g_dev, 58))(g_dev, st[i], &g_rs[st[i]]);
    if (SUCCEEDED(((GetObj_t)VT(g_dev, 93))(g_dev, &o)) && o) { if (sh_find(o) < 0) {
        UINT n = 0; ((GetFunc_t)VT(o, 4))(o, NULL, &n);
        if (n && n < 262144) { DWORD *b = malloc(n); if (b && SUCCEEDED(((GetFunc_t)VT(o, 4))(o, b, &n))) sh_add(o, b); free(b); } }
        g_cur_vs = o; release_(o); }
    o = NULL;
    if (SUCCEEDED(((GetObj_t)VT(g_dev, 108))(g_dev, &o)) && o) { if (sh_find(o) < 0) {
        UINT n = 0; ((GetFunc_t)VT(o, 4))(o, NULL, &n);
        if (n && n < 262144) { DWORD *b = malloc(n); if (b && SUCCEEDED(((GetFunc_t)VT(o, 4))(o, b, &n))) sh_add(o, b); free(b); } }
        g_cur_ps = o; release_(o); }
    o = NULL;
    if (SUCCEEDED(((GetRT_t)VT(g_dev, 38))(g_dev, 0, &o)) && o) { g_cur_rt = o; release_(o); }
    ((GetConst_t)VT(g_dev, 95))(g_dev, 0, &g_vsc[0][0], 256);
    ((GetConst_t)VT(g_dev, 110))(g_dev, 0, &g_psc[0][0], 224);
}

static void trace_draw(unsigned prim, unsigned verts, int indexed)
{
    int i, want = 0;
    if (!tracing()) return;
    query_state();
    for (i = 0; i < g_nsnaps; i++)
        if (g_snaps[i] == g_trace_draw && g_cur_rt) {
            char name[64];
            DWORD d[8];
            ((GetDesc_t)VT(g_cur_rt, 12))(g_cur_rt, d);
            logf_("#S before draw %d: rt %p format %lu %lux%lu ms %lu\n", g_trace_draw, g_cur_rt, d[0], d[6], d[7], d[4]);
            snprintf(name, sizeof name, "rt_%lu_%d", g_frame + 1, g_trace_draw);
            save_surface(g_dev, g_cur_rt, name);
        }
    for (i = 0; i < g_ntrace_prims; i++) if (g_trace_prims[i] == prim) want = 1;
    logf_("#D %lu n=%d prim=%u verts=%u idx=%d vs=%08x ps=%08x rt=%p ab=%lu sb=%lu db=%lu op=%lu z=%lu zw=%lu zf=%lu fog=%lu at=%lu aref=%lu cw=%lx sepa=%lu sba=%lu dba=%lu cull=%lu\n",
          g_frame + 1, g_trace_draw++, prim, verts, indexed, sh_crc(g_cur_vs), sh_crc(g_cur_ps), g_cur_rt,
          g_rs[27], g_rs[19], g_rs[20], g_rs[171], g_rs[7], g_rs[14], g_rs[23], g_rs[28], g_rs[15], g_rs[24], g_rs[168],
          g_rs[206], g_rs[207], g_rs[208], g_rs[22]);
    if (!want) return;
    for (i = 0; i < 256; i++)
        if (g_vsc[i][0] != 0 || g_vsc[i][1] != 0 || g_vsc[i][2] != 0 || g_vsc[i][3] != 0)
            logf_("#C vs c%d %g %g %g %g\n", i, g_vsc[i][0], g_vsc[i][1], g_vsc[i][2], g_vsc[i][3]);
    for (i = 0; i < 224; i++)
        if (g_psc[i][0] != 0 || g_psc[i][1] != 0 || g_psc[i][2] != 0 || g_psc[i][3] != 0)
            logf_("#C ps c%d %g %g %g %g\n", i, g_psc[i][0], g_psc[i][1], g_psc[i][2], g_psc[i][3]);
    sh_save(g_cur_vs); sh_save(g_cur_ps);
    /* the vertex layout ("#V": stream, offset, type, usage, usage index) and, per element, its
     * values for the first 6 vertices of the draw's range read from the locked vertex buffer */
    {
        typedef HRESULT (WINAPI *GetDecl_t)(void *, void **);
        typedef HRESULT (WINAPI *GetElems_t)(void *, void *, UINT *);
        typedef HRESULT (WINAPI *GetSS_t)(void *, UINT, void **, UINT *, UINT *);
        typedef HRESULT (WINAPI *LockVB_t)(void *, UINT, UINT, void **, DWORD);
        typedef HRESULT (WINAPI *UnlockVB_t)(void *);
        typedef struct { WORD stream, offset; BYTE type, method, usage, index; } Elem;
        void *decl = NULL;
        Elem el[32];
        UINT ne = 32, k;
        if (SUCCEEDED(((GetDecl_t)VT(g_dev, 88))(g_dev, &decl)) && decl &&
            SUCCEEDED(((GetElems_t)VT(decl, 4))(decl, el, &ne))) {
            for (k = 0; k < ne && el[k].stream != 0xff; k++) {
                void *vb = NULL;
                UINT off = 0, stride = 0, v;
                char vals[2048];
                int at = 0;
                vals[0] = 0;
                if (SUCCEEDED(((GetSS_t)VT(g_dev, 101))(g_dev, el[k].stream, &vb, &off, &stride)) && vb) {
                    unsigned char *data = NULL;
                    if (SUCCEEDED(((LockVB_t)VT(vb, 11))(vb, 0, 0, (void **)&data, 0x10)) && data) {
                        for (v = 0; v < 24 && at < 1900; v++) {
                            const unsigned char *e = data + off + (size_t)(g_draw_min + v) * stride + el[k].offset;
                            if (el[k].type <= 3) {   /* FLOAT1 - FLOAT4 */
                                int c;
                                at += snprintf(vals + at, sizeof vals - at, " (");
                                for (c = 0; c <= el[k].type; c++) { float f; memcpy(&f, e + c * 4, 4); at += snprintf(vals + at, sizeof vals - at, "%s%g", c ? " " : "", f); }
                                at += snprintf(vals + at, sizeof vals - at, ")");
                            } else {
                                at += snprintf(vals + at, sizeof vals - at, " [%02x %02x %02x %02x]", e[0], e[1], e[2], e[3]);
                            }
                        }
                        ((UnlockVB_t)VT(vb, 12))(vb);
                    } else {
                        snprintf(vals, sizeof vals, " (not lockable)");
                    }
                    release_(vb);
                }
                logf_("#V draw %d stream %u offset %u type %u usage %u index %u stride %u:%s\n", g_trace_draw - 1,
                      el[k].stream, el[k].offset, el[k].type, el[k].usage, el[k].index, stride, vals);
            }
        }
        release_(decl);
    }
    /* the textures on stages 0 - 3, level 0 as locked (managed pool only): tex_<draw>_<stage>.bin,
     * a 16-byte header (format, width, height, pitch) then pitch x rows bytes (rows: height, or
     * height / 4 for DXT) */
    {
        typedef HRESULT (WINAPI *GetTex_t)(void *, DWORD, void **);
        typedef HRESULT (WINAPI *GetLD_t)(void *, UINT, DWORD *);
        typedef HRESULT (WINAPI *LockT_t)(void *, UINT, LockedRect *, const RECT *, DWORD);
        typedef HRESULT (WINAPI *UnlockT_t)(void *, UINT);
        int st;
        for (st = 0; st < 4; st++) {
            void *t = NULL;
            DWORD desc[8];
            LockedRect lr;
            if (FAILED(((GetTex_t)VT(g_dev, 64))(g_dev, st, &t)) || !t) continue;
            if (SUCCEEDED(((GetLD_t)VT(t, 17))(t, 0, desc)) && SUCCEEDED(((LockT_t)VT(t, 19))(t, 0, &lr, NULL, 0x10 /* READONLY */))) {
                char path[MAX_PATH];
                const char *dir = getenv("TOMI_ORACLE_SHOTDIR");
                DWORD fmt = desc[0], w = desc[6], h = desc[7];
                int dxt = fmt == 0x31545844u || fmt == 0x33545844u || fmt == 0x35545844u;
                DWORD rows = dxt ? (h + 3) / 4 : h, hdr[4] = {fmt, w, h, (DWORD)lr.Pitch};
                FILE *f;
                snprintf(path, sizeof path, "%s\\tex_%d_%d.bin", dir ? dir : ".", g_trace_draw - 1, st);
                f = fopen(path, "wb");
                if (f) { fwrite(hdr, 4, 4, f); fwrite(lr.pBits, 1, (size_t)lr.Pitch * rows, f); fclose(f); }
                {   /* the texture's level count (13 GetLevelCount) and the stage's sampler states
                     * (68 GetSamplerState: 5 mag, 6 min, 7 mip filter, 8 LOD bias, 9 max mip level, 10 max anisotropy) */
                    typedef DWORD (WINAPI *GetLC_t)(void *);
                    typedef HRESULT (WINAPI *GetSS2_t)(void *, DWORD, DWORD, DWORD *);
                    DWORD ss[6] = {0}, k;
                    float bias;
                    for (k = 0; k < 6; k++) ((GetSS2_t)VT(g_dev, 68))(g_dev, st, 5 + k, &ss[k]);
                    memcpy(&bias, &ss[3], 4);
                    logf_("#T draw %d stage %d format %08lx %lux%lu levels %lu mag %lu min %lu mip %lu bias %g maxmip %lu aniso %lu\n",
                          g_trace_draw - 1, st, fmt, w, h, ((GetLC_t)VT(t, 13))(t), ss[0], ss[1], ss[2], bias, ss[4], ss[5]);
                }
                ((UnlockT_t)VT(t, 20))(t, 0);
                {   /* levels 1 - 4 too (the engine builds them for textures stored with level 0
                     * only): tex_<draw>_<stage>_L<level>.bin, the same header */
                    typedef DWORD (WINAPI *GetLC_t)(void *);
                    DWORD lv, nlev = ((GetLC_t)VT(t, 13))(t);
                    for (lv = 1; lv < nlev && lv <= 4; lv++) {
                        DWORD d2[8];
                        LockedRect l2;
                        if (FAILED(((GetLD_t)VT(t, 17))(t, lv, d2)) ||
                            FAILED(((LockT_t)VT(t, 19))(t, lv, &l2, NULL, 0x10))) break;
                        {
                            char p2[MAX_PATH];
                            const char *dir = getenv("TOMI_ORACLE_SHOTDIR");
                            DWORD w2 = d2[6], h2 = d2[7], rows2 = dxt ? (h2 + 3) / 4 : h2, hd2[4] = {fmt, w2, h2, (DWORD)l2.Pitch};
                            FILE *f2;
                            snprintf(p2, sizeof p2, "%s\\tex_%d_%d_L%lu.bin", dir ? dir : ".", g_trace_draw - 1, st, lv);
                            f2 = fopen(p2, "wb");
                            if (f2) { fwrite(hd2, 4, 4, f2); fwrite(l2.pBits, 1, (size_t)l2.Pitch * rows2, f2); fclose(f2); }
                        }
                        ((UnlockT_t)VT(t, 20))(t, lv);
                    }
                }
            } else {
                logf_("#T draw %d stage %d: not lockable\n", g_trace_draw - 1, st);
            }
            release_(t);
        }
    }
}
static HRESULT WINAPI setrs_hook(void *d, DWORD st, DWORD v) { if (st < 256) g_rs[st] = v; return g_setrs(d, st, v); }
static HRESULT WINAPI setrt_hook(void *d, DWORD i, void *rt) { if (i == 0) g_cur_rt = rt; return g_setrt(d, i, rt); }
/* 43 Clear: logged on the trace frame ("#K": before which draw, flags 1 target / 2 z / 4 stencil, ARGB colour) */
static HRESULT WINAPI clear_hook(void *d, DWORD n, const void *r, DWORD fl, DWORD col, float z, DWORD st)
{
    if (tracing()) {
        void *rt = NULL;
        if (SUCCEEDED(((GetRT_t)VT(d, 38))(d, 0, &rt)) && rt) release_(rt);
        logf_("#K before draw %d: rects %lu flags %lu colour %08lx z %g rt %p\n", g_trace_draw, n, fl, col, z, rt);
    }
    return g_clear(d, n, r, fl, col, z, st);
}
static HRESULT WINAPI drawp_hook(void *d, int t, UINT sv, UINT pc) { g_draws++; if (g_trace_frame) trace_draw(pc, 0, 0); return g_drawp(d, t, sv, pc); }
static HRESULT WINAPI drawip_hook(void *d, int t, INT bv, UINT mv, UINT nv, UINT si, UINT pc) { g_draws++; if (g_trace_frame) { g_draw_min = (UINT)((INT)mv + bv); trace_draw(pc, nv, 1); } return g_drawip(d, t, bv, mv, nv, si, pc); }
typedef HRESULT (WINAPI *DrawPUP_t)(void *, int, UINT, const void *, UINT);
typedef HRESULT (WINAPI *DrawIPUP_t)(void *, int, UINT, UINT, UINT, const void *, int, const void *, UINT);
static DrawPUP_t g_drawpup; static DrawIPUP_t g_drawipup;
static HRESULT WINAPI drawpup_hook(void *d, int t, UINT pc, const void *v, UINT st) { g_draws++; return g_drawpup(d, t, pc, v, st); }
static HRESULT WINAPI drawipup_hook(void *d, int t, UINT mi, UINT nv, UINT pc, const void *ix, int f, const void *v, UINT st) { g_draws++; return g_drawipup(d, t, mi, nv, pc, ix, f, v, st); }
static HRESULT WINAPI cvs_hook(void *d, const DWORD *c, void **o) { HRESULT hr = g_cvs(d, c, o); if (SUCCEEDED(hr) && o) sh_add(*o, c); return hr; }
static HRESULT WINAPI cps_hook(void *d, const DWORD *c, void **o) { HRESULT hr = g_cps(d, c, o); if (SUCCEEDED(hr) && o) sh_add(*o, c); return hr; }
static HRESULT WINAPI svs_hook(void *d, void *sh) { g_cur_vs = sh; return g_svs(d, sh); }
static HRESULT WINAPI sps_hook(void *d, void *sh) { g_cur_ps = sh; return g_sps(d, sh); }
static HRESULT WINAPI svc_hook(void *d, UINT r, const float *c, UINT n)
{
    if (c && r < 256) memcpy(g_vsc[r], c, (r + n > 256 ? 256 - r : n) * 16);
    return g_svc(d, r, c, n);
}
static HRESULT WINAPI spc_hook(void *d, UINT r, const float *c, UINT n)
{
    if (c && r < 224) memcpy(g_psc[r], c, (r + n > 224 ? 224 - r : n) * 16);
    return g_spc(d, r, c, n);
}

static HRESULT WINAPI create_device_hook(void *d3d, UINT ad, int type, HWND w, DWORD fl, void *pp, void **dev)
{
    HRESULT hr;
    if (g_offscreen) force_windowed(pp);
    hr = g_create_device(d3d, ad, type, w, fl, pp, dev);
    if (SUCCEEDED(hr) && dev && *dev) {
        EnterCriticalSection(&g_cs);
        patch_vtbl(*(void ***)*dev, 17, (void *)present_hook, (void **)&g_present);
        if (g_offscreen) patch_vtbl(*(void ***)*dev, 16, (void *)reset_hook, (void **)&g_reset);
        if (g_timing) {
            void **vt = *(void ***)*dev;
            patch_vtbl(vt, 81, (void *)drawp_hook, (void **)&g_drawp);
            patch_vtbl(vt, 82, (void *)drawip_hook, (void **)&g_drawip);
            patch_vtbl(vt, 83, (void *)drawpup_hook, (void **)&g_drawpup);
            patch_vtbl(vt, 84, (void *)drawipup_hook, (void **)&g_drawipup);
            logf_("# timing hooks on\n");
        }
        if (g_trace_frame) {
            void **vt = *(void ***)*dev;
            g_dev = *dev;
            patch_vtbl(vt, 37, (void *)setrt_hook, (void **)&g_setrt);
            patch_vtbl(vt, 57, (void *)setrs_hook, (void **)&g_setrs);
            patch_vtbl(vt, 81, (void *)drawp_hook, (void **)&g_drawp);
            patch_vtbl(vt, 82, (void *)drawip_hook, (void **)&g_drawip);
            patch_vtbl(vt, 43, (void *)clear_hook, (void **)&g_clear);
            patch_vtbl(vt, 91, (void *)cvs_hook, (void **)&g_cvs);
            patch_vtbl(vt, 92, (void *)svs_hook, (void **)&g_svs);
            patch_vtbl(vt, 94, (void *)svc_hook, (void **)&g_svc);
            patch_vtbl(vt, 106, (void *)cps_hook, (void **)&g_cps);
            patch_vtbl(vt, 107, (void *)sps_hook, (void **)&g_sps);
            patch_vtbl(vt, 109, (void *)spc_hook, (void **)&g_spc);
            logf_("# trace hooks on (frame %lu)\n", g_trace_frame);
        }
        logf_("# device created (frame %lu)\n", g_frame);
        LeaveCriticalSection(&g_cs);
    }
    return hr;
}

/* --- the forwarded exports ------------------------------------------------------------------ */
static HMODULE g_sys;
static FARPROC sys_proc(const char *name)
{
    if (!g_sys) {
        char p[MAX_PATH];
        UINT n = GetSystemDirectoryA(p, MAX_PATH);
        if (n == 0 || n > MAX_PATH - 12) return NULL;
        strcat(p, "\\d3d9.dll");
        g_sys = LoadLibraryA(p);
        if (!g_sys) return NULL;
    }
    return GetProcAddress(g_sys, name);
}

__declspec(dllexport) void *WINAPI Direct3DCreate9(UINT sdk)
{
    typedef void *(WINAPI *fn_t)(UINT);
    fn_t f = (fn_t)(void *)sys_proc("Direct3DCreate9");
    void *d3d = f ? f(sdk) : NULL;
    if (d3d && g_active) {
        EnterCriticalSection(&g_cs);
        patch_vtbl(*(void ***)d3d, 16, (void *)create_device_hook, (void **)&g_create_device);
        LeaveCriticalSection(&g_cs);
    }
    return d3d;
}

__declspec(dllexport) HRESULT WINAPI Direct3DCreate9Ex(UINT sdk, void **out)
{
    typedef HRESULT (WINAPI *fn_t)(UINT, void **);
    fn_t f = (fn_t)(void *)sys_proc("Direct3DCreate9Ex");
    return f ? f(sdk, out) : E_NOTIMPL;
}

#define FWD_INT(name, decl, args)                                                          \
    __declspec(dllexport) int WINAPI name decl {                                            \
        typedef int (WINAPI *fn_t) decl; fn_t f = (fn_t)(void *)sys_proc(#name);           \
        return f ? f args : 0; }
#define FWD_VOID(name, decl, args)                                                         \
    __declspec(dllexport) void WINAPI name decl {                                           \
        typedef void (WINAPI *fn_t) decl; fn_t f = (fn_t)(void *)sys_proc(#name);          \
        if (f) f args; }
FWD_INT(D3DPERF_BeginEvent, (DWORD c, LPCWSTR n), (c, n))
FWD_INT(D3DPERF_EndEvent, (void), ())
FWD_VOID(D3DPERF_SetMarker, (DWORD c, LPCWSTR n), (c, n))
FWD_VOID(D3DPERF_SetRegion, (DWORD c, LPCWSTR n), (c, n))
FWD_INT(D3DPERF_QueryRepeatFrame, (void), ())
FWD_VOID(D3DPERF_SetOptions, (DWORD o), (o))
FWD_INT(D3DPERF_GetStatus, (void), ())

/* --- background mode: the exe's USER32 imports, replaced in its import table ------------------ */
/* The game pauses while its window is inactive: its window procedure is wrapped so that it
 * only ever hears "active", and the focus queries name its own window. */
static WNDPROC g_game_proc;
static int g_nmsg;
static LRESULT CALLBACK game_proc_hook(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (g_nmsg < 400 && msg != WM_MOUSEMOVE && msg != WM_SETCURSOR && msg != WM_NCHITTEST &&
        msg != WM_INPUT && msg != WM_TIMER) {
        g_nmsg++;
        logf_("# msg frame %lu: %04x %08lx %08lx\n", g_frame, msg, (unsigned long)wp, (unsigned long)lp);
    }
    switch (msg) {
    case WM_ACTIVATEAPP: wp = TRUE; break;
    case WM_ACTIVATE: wp = WA_ACTIVE; lp = 0; break;
    case WM_NCACTIVATE: wp = TRUE; break;
    case WM_KILLFOCUS: return 0;
    }
    return CallWindowProcA(g_game_proc, w, msg, wp, lp);
}
static LONG WINAPI h_SetWindowLongA(HWND w, int idx, LONG v)
{
    if (w == g_game_wnd && idx == GWL_WNDPROC && v) {   /* the game re-subclassing: keep ours outside */
        LONG prev = (LONG)(UINT_PTR)g_game_proc;
        g_game_proc = (WNDPROC)(UINT_PTR)v;
        return prev;
    }
    return SetWindowLongA(w, idx, v);
}
static HWND WINAPI h_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR name, DWORD st, int x, int y,
                                     int w, int h, HWND parent, HMENU m, HINSTANCE inst, LPVOID p)
{
    HWND r;
    int top = !parent && !(st & WS_CHILD);
    if (top) { x = OFF_X; y = OFF_Y; ex |= WS_EX_NOACTIVATE; }
    r = CreateWindowExA(ex, cls, name, st, x, y, w, h, parent, m, inst, p);
    if (r && top && !g_game_wnd) {
        g_game_wnd = r;
        g_game_proc = (WNDPROC)(UINT_PTR)SetWindowLongA(r, GWL_WNDPROC, (LONG)(UINT_PTR)game_proc_hook);
        PostMessageA(r, WM_ACTIVATEAPP, TRUE, 0);
        PostMessageA(r, WM_ACTIVATE, WA_ACTIVE, 0);
        PostMessageA(r, WM_SETFOCUS, 0, 0);
        logf_("# game window %p off screen\n", (void *)r);
    }
    return r;
}
static HWND WINAPI h_GetActiveWindow(void) { return g_game_wnd ? g_game_wnd : GetActiveWindow(); }
static HWND WINAPI h_GetFocus(void) { return g_game_wnd ? g_game_wnd : GetFocus(); }
static HWND WINAPI h_SetFocus(HWND w) { (void)w; return g_game_wnd; }
static BOOL WINAPI h_IsWindowVisible(HWND w) { return w == g_game_wnd ? TRUE : IsWindowVisible(w); }
static BOOL WINAPI h_ShowWindow(HWND w, int cmd)
{
    if (cmd == SW_SHOW || cmd == SW_SHOWNORMAL || cmd == SW_SHOWMAXIMIZED || cmd == SW_RESTORE)
        cmd = SW_SHOWNOACTIVATE;
    return ShowWindow(w, cmd);
}
static BOOL WINAPI h_SetWindowPos(HWND w, HWND after, int x, int y, int cx, int cy, UINT fl)
{
    if (!GetParent(w)) {
        if (!(fl & SWP_NOMOVE)) { x = OFF_X; y = OFF_Y; }
        if (after == HWND_TOPMOST) after = HWND_NOTOPMOST;
        fl |= SWP_NOACTIVATE;
    }
    return SetWindowPos(w, after, x, y, cx, cy, fl);
}
static BOOL WINAPI h_MoveWindow(HWND w, int x, int y, int cx, int cy, BOOL rp)
{
    if (!GetParent(w)) { x = OFF_X; y = OFF_Y; }
    return MoveWindow(w, x, y, cx, cy, rp);
}
static BOOL WINAPI h_SetForegroundWindow(HWND w) { (void)w; return TRUE; }
static BOOL WINAPI h_ClipCursor(const RECT *r) { (void)r; return TRUE; }
static BOOL WINAPI h_SetCursorPos(int x, int y) { (void)x; (void)y; return TRUE; }
static void WINAPI h_mouse_event(DWORD a, DWORD b, DWORD c, DWORD d, ULONG_PTR e)
{ (void)a; (void)b; (void)c; (void)d; (void)e; }
static SHORT WINAPI h_GetAsyncKeyState(int k) { (void)k; return 0; }
static HWND WINAPI h_SetCapture(HWND w) { (void)w; return NULL; }
static BOOL WINAPI h_RegisterRawInputDevices(PCRAWINPUTDEVICE d, UINT n, UINT sz)
{ (void)d; (void)n; (void)sz; return TRUE; }

static int patch_iat(const char *dll, const char *fn, void *to)
{
    IMAGE_DOS_HEADER *dos = (void *)g_base;
    IMAGE_NT_HEADERS *nt = (void *)(g_base + dos->e_lfanew);
    IMAGE_DATA_DIRECTORY *dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    IMAGE_IMPORT_DESCRIPTOR *id = (void *)(g_base + dd->VirtualAddress);
    for (; id->Name; id++) {
        IMAGE_THUNK_DATA *names, *addrs;
        if (_stricmp((char *)(g_base + id->Name), dll)) continue;
        names = (void *)(g_base + (id->OriginalFirstThunk ? id->OriginalFirstThunk : id->FirstThunk));
        addrs = (void *)(g_base + id->FirstThunk);
        for (; names->u1.AddressOfData; names++, addrs++) {
            IMAGE_IMPORT_BY_NAME *ibn;
            DWORD old;
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            ibn = (void *)(g_base + names->u1.AddressOfData);
            if (strcmp((char *)ibn->Name, fn)) continue;
            if (!VirtualProtect(&addrs->u1.Function, 4, PAGE_READWRITE, &old)) return 0;
            addrs->u1.Function = (DWORD)(UINT_PTR)to;
            VirtualProtect(&addrs->u1.Function, 4, old, &old);
            return 1;
        }
    }
    return 0;
}

static void read_auto(void)
{
    char path[MAX_PATH + 32], line[600];
    const char *env = getenv("TOMI_ORACLE_AUTO");   /* set by tools/run_oracle.cmd */
    FILE *f;
    if (env && *env) snprintf(path, sizeof path, "%s", env);
    else snprintf(path, sizeof path, "%stomi_oracle_auto.txt", g_dir);
    f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *s = line, *e;
        unsigned long fr;
        line[strcspn(line, "\r\n")] = 0;
        while (*s == ' ' || *s == '\t') s++;
        if (!*s || *s == '#') continue;
        if (!strncmp(s, "offscreen", 9)) { g_offscreen = 1; continue; }
        if (!strncmp(s, "timing", 6)) { g_timing = 1; continue; }
        if (!strncmp(s, "tracestep", 9)) { g_trace_step = strtoul(s + 9, NULL, 10); continue; }
        if (!strncmp(s, "trace", 5)) {   /* trace <frame> <prim counts...> */
            char *q = s + 5;
            g_trace_frame = strtoul(q, &q, 10);
            while (*q && g_ntrace_prims < 32) {
                unsigned long v = strtoul(q, &e, 10);
                if (e == q) break;
                g_trace_prims[g_ntrace_prims++] = (unsigned)v;
                q = e;
            }
            continue;
        }
        if (!strncmp(s, "snap", 4)) {   /* snap <draw numbers...> (with trace) */
            char *q = s + 4;
            while (*q && g_nsnaps < 64) {
                long v = strtol(q, &e, 10);
                if (e == q) break;
                g_snaps[g_nsnaps++] = (int)v;
                q = e;
            }
            continue;
        }
        if (!strncmp(s, "shot", 4)) {
            if (g_nshots < MAX_SHOTS) g_shots[g_nshots++] = strtoul(s + 4, NULL, 10);
            continue;
        }
        fr = strtoul(s, &e, 10);
        if (e == s || g_nauto >= MAX_AUTO) continue;
        while (*e == ' ' || *e == '\t') e++;
        g_auto[g_nauto].frame = fr;
        snprintf(g_auto[g_nauto].code, sizeof g_auto[g_nauto].code, "%s", e);
        g_nauto++;
    }
    fclose(f);
    logf_("# background mode: offscreen %d, %d commands, %d shots\n", g_offscreen, g_nauto, g_nshots);
    if (g_nauto) {
        unsigned char *c = g_base + RVA(A_CLOSE);
        if (memcmp(c, close_code, sizeof close_code) || !make_close_hook(c) || !patch_jmp(c, (void *)close_hook)) {
            logf_("# lua_close not hooked: scripted commands off\n");
            g_nauto = 0;
        }
    }
    if (g_offscreen) {
        static const struct { const char *n; void *f; } h[] = {
            { "CreateWindowExA", (void *)h_CreateWindowExA }, { "ShowWindow", (void *)h_ShowWindow },
            { "SetWindowPos", (void *)h_SetWindowPos }, { "MoveWindow", (void *)h_MoveWindow },
            { "SetForegroundWindow", (void *)h_SetForegroundWindow },
            { "ClipCursor", (void *)h_ClipCursor }, { "SetCursorPos", (void *)h_SetCursorPos },
            { "mouse_event", (void *)h_mouse_event }, { "GetAsyncKeyState", (void *)h_GetAsyncKeyState },
            { "SetCapture", (void *)h_SetCapture },
            { "RegisterRawInputDevices", (void *)h_RegisterRawInputDevices },
            { "SetWindowLongA", (void *)h_SetWindowLongA }, { "GetActiveWindow", (void *)h_GetActiveWindow },
            { "GetFocus", (void *)h_GetFocus }, { "SetFocus", (void *)h_SetFocus },
            { "IsWindowVisible", (void *)h_IsWindowVisible } };
        unsigned i;
        for (i = 0; i < sizeof h / sizeof *h; i++)
            if (!patch_iat("USER32.dll", h[i].n, h[i].f)) logf_("# could not hook %s\n", h[i].n);
    }
}

/* --- start-up ------------------------------------------------------------------------------- */
static void open_log(void)
{
    char path[MAX_PATH + 64], *s;
    SYSTEMTIME st;
    GetModuleFileNameA(NULL, g_dir, MAX_PATH);
    s = strrchr(g_dir, '\\'); if (s) s[1] = 0; else g_dir[0] = 0;
    GetLocalTime(&st);
    snprintf(path, sizeof path, "%stomi_oracle_%04d%02d%02d_%02d%02d%02d.log", g_dir,
             st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    g_log = fopen(path, "wb");
    if (g_log) setvbuf(g_log, NULL, _IOFBF, 1 << 16);
}

static void install(void)
{
    char exe[MAX_PATH], *e;
    unsigned char *ctor, *tm, *gt;
    g_base = (unsigned char *)GetModuleHandleA(NULL);
    GetModuleFileNameA(NULL, exe, MAX_PATH);
    e = getenv("TOMI_ORACLE_TIME");
    if (e && *e) g_fixed_time = _atoi64(e);
    logf_("# tomi-vita oracle log v1\n# exe %s base %p\n", exe, (void *)g_base);
    ctor = g_base + RVA(A_REG_CTOR);
    if (IsBadReadPtr(ctor, sizeof reg_ctor_code) || memcmp(ctor, reg_ctor_code, sizeof reg_ctor_code)) g_later = 1;
    ctor = g_base + RVA(A_REG_CTOR);
    tm = g_base + RVA(A_TIME64);
    gt = g_base + RVA(A_GETTOP);
    if (IsBadReadPtr(ctor, sizeof reg_ctor_code) || memcmp(ctor, reg_ctor_code, sizeof reg_ctor_code) ||
        IsBadReadPtr(tm, sizeof time64_code) || memcmp(tm, time64_code, sizeof time64_code) ||
        IsBadReadPtr(gt, sizeof gettop_code) || memcmp(gt, gettop_code, sizeof gettop_code)) {
        logf_("# not one of the expected programs (MonkeyIsland101.exe to 105.exe): nothing patched\n");
        return;
    }
    g_thunks = VirtualAlloc(NULL, MAX_FN * THUNK_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_thunks) { logf_("# VirtualAlloc failed: nothing patched\n"); return; }
    p_gettop    = (void *)(g_base + RVA(A_GETTOP));
    p_type      = (void *)(g_base + RVA(A_TYPE));
    p_tonumber  = (void *)(g_base + RVA(A_TONUMBER));
    p_toboolean = (void *)(g_base + RVA(A_TOBOOLEAN));
    p_tolstring = (void *)(g_base + RVA(A_TOLSTRING));
    p_getstack  = (void *)(g_base + RVA(A_GETSTACK));
    p_getinfo   = (void *)(g_base + RVA(A_GETINFO));
    p_next      = (void *)(g_base + RVA(A_NEXT));
    p_touserdata = (void *)(g_base + RVA(A_TOUSERDATA));
    p_settop    = (void *)(g_base + RVA(A_SETTOP));
    p_loadbuffer = (void *)(g_base + RVA(A_LOADBUFFER));
    p_pcall     = (void *)(g_base + RVA(A_PCALL));
    if (!patch_jmp(ctor, (void *)reg_hook) || !patch_jmp(tm, (void *)time64_hook)) {
        logf_("# VirtualProtect failed: nothing patched\n");
        return;
    }
    g_active = 1;
    logf_("# patched: LuaFunctionRegObject ctor, _time64 = %lld\n", g_fixed_time);
    read_auto();
    logf_("# columns: >/< seq frame ms thread depth name where|nres args|results\n");
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID res)
{
    (void)res;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        InitializeCriticalSection(&g_cs);
        QueryPerformanceFrequency(&g_freq);
        QueryPerformanceCounter(&g_t0);
        open_log();
        g_user_fg = GetForegroundWindow();
        install();
        if (g_log) fflush(g_log);
    } else if (reason == DLL_PROCESS_DETACH) {
        if (g_log) {
            fprintf(g_log, "# end: %lu calls, %d functions wrapped, %lu frames\n", g_seq, g_nfn, g_frame);
            fclose(g_log); g_log = NULL;
        }
    }
    return TRUE;
}
