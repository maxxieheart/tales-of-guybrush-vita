// Script-API call log in the oracle's format: see api_log.h. The value formatting is a copy of
// tests/oracle/d3d9_proxy/proxy.c (put_value / put_where); keep the two the same.
#include "api_log.h"
#include "scene/world.h"
#include "script_manager.h"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

namespace tt {
namespace api_log {
namespace {

FILE *g_log;
bool g_tried;
unsigned long g_seq, g_frame;
std::vector<const char *> g_frames;      // stack addresses of the calls in progress
std::vector<lua_State *> g_threads;      // thread ids in order of first appearance
std::chrono::steady_clock::time_point g_t0;
int g_nreg;

FILE *log() {
    if (!g_tried) {
        g_tried = true;
        const char *p = getenv("TOMI_API_LOG");
        if (p && *p) {
            g_log = fopen(p, "wb");
            if (g_log) {
                setvbuf(g_log, nullptr, _IOFBF, 1 << 16);
                g_t0 = std::chrono::steady_clock::now();
                fprintf(g_log, "# tomi-vita oracle log v1\n# port (tomi-vita script host)\n");
                fprintf(g_log, "# columns: >/< seq frame ms thread depth name where|nres args|results\n");
            }
        }
    }
    return g_log;
}

double ms() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g_t0).count();
}

int thread_id(lua_State *L) {
    for (size_t i = 0; i < g_threads.size(); i++)
        if (g_threads[i] == L) return (int)i;
    g_threads.push_back(L);
    return (int)g_threads.size() - 1;
}

void put_value(lua_State *L, int i) {
    int t = lua_type(L, i);
    switch (t) {
    case LUA_TNONE: fputs("none", g_log); break;
    case LUA_TNIL: fputs("nil", g_log); break;
    case LUA_TBOOLEAN: fputs(lua_toboolean(L, i) ? "true" : "false", g_log); break;
    case LUA_TLIGHTUSERDATA: fputs("lightuserdata", g_log); break;
    case LUA_TNUMBER: fprintf(g_log, "%.9g", (double)(float)lua_tonumber(L, i)); break;
    case LUA_TSTRING: {
        size_t n = 0;
        const char *s = lua_tolstring(L, i, &n);
        fputc('"', g_log);
        for (size_t k = 0; s && k < n && k < 300; k++) {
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
        break;
    }
    case LUA_TTABLE: {
        // an agent's table as agent:<name> (the proxy reads the same from the PC's objects)
        ScriptManager *m = ScriptManager::of(L);
        ScriptObj *o = m ? m->object_at(L, i) : nullptr;
        if (o && o->kind == ScriptObj::AgentObj && o->ptr)
            fprintf(g_log, "agent:%s", static_cast<Agent *>(o->ptr)->name.c_str());
        else
            fputs("table", g_log);
        break;
    }
    case LUA_TFUNCTION: fputs("function", g_log); break;
    case LUA_TUSERDATA: fputs("userdata", g_log); break;
    case LUA_TTHREAD: fputs("thread", g_log); break;
    default: fprintf(g_log, "type%d", t); break;
    }
}

void put_range(lua_State *L, int from, int to) {
    for (int i = from; i <= to; i++) {
        if (i > from) fputs(", ", g_log);
        put_value(L, i);
    }
}

// a list of agents (SceneGetAgents' result) as " {name name ...}", in the table's order
void put_agent_list(lua_State *L, int i) {
    ScriptManager *m = ScriptManager::of(L);
    int n = 0;
    fputs(" {", g_log);
    lua_pushnil(L);
    while (lua_next(L, i)) {
        if (n++) fputc(' ', g_log);
        ScriptObj *o = m ? m->object_at(L, lua_gettop(L)) : nullptr;
        if (o && o->kind == ScriptObj::AgentObj && o->ptr) fputs(static_cast<Agent *>(o->ptr)->name.c_str(), g_log);
        else fputc('?', g_log);
        lua_pop(L, 1);
    }
    fputc('}', g_log);
}

void put_where(lua_State *L) {
    lua_Debug ar;
    if (lua_getstack(L, 1, &ar) && lua_getinfo(L, "Sl", &ar))
        fprintf(g_log, "%s:%d", ar.short_src, ar.currentline);
    else
        fputs("?", g_log);
}

// upvalue 1: the name (where the port's api_stub also finds it), 2: the function
int logged_call(lua_State *L) {
    lua_CFunction fn = (lua_CFunction)lua_touserdata(L, lua_upvalueindex(2));
    const char *name = lua_tostring(L, lua_upvalueindex(1));
    if (!g_log) return fn(L);                   // the log was closed (shutdown at exit)
    char here;
    const char *sp = &here;
    // calls left by a Lua error (longjmp) lie at or below this frame: drop them
    while (!g_frames.empty() && g_frames.back() <= sp) g_frames.pop_back();
    int depth = (int)g_frames.size();
    unsigned long seq = ++g_seq;
    int tid = thread_id(L);
    g_frames.push_back(sp);
    fprintf(g_log, ">\t%lu\t%lu\t%.1f\t%d\t%d\t%s\t", seq, g_frame, ms(), tid, depth, name);
    put_where(L);
    fputc('\t', g_log);
    put_range(L, 1, lua_gettop(L));
    fputc('\n', g_log);

    int n = fn(L);

    while (!g_frames.empty() && g_frames.back() <= sp) g_frames.pop_back();
    fprintf(g_log, "<\t%lu\t%lu\t%.1f\t%d\t%d\t%s\t", seq, g_frame, ms(), tid, depth, name);
    if (n < 0) {
        fputs("yield", g_log);
    } else {
        int top = lua_gettop(L);
        fprintf(g_log, "%d\t", n);
        put_range(L, top - n + 1 > 1 ? top - n + 1 : 1, top);
        if (n == 1 && top >= 1 && lua_type(L, top) == LUA_TTABLE && !strcmp(name, "SceneGetAgents"))
            put_agent_list(L, top);
    }
    fputc('\n', g_log);
    return n;
}

}  // namespace

bool enabled() { return log() != nullptr; }

void reg(const char *name, bool ported) {
    if (log()) fprintf(g_log, "#reg\t%d\t%s\t%s\n", g_nreg++, name, ported ? "port" : "stub");
}

void push(lua_State *L, const char *name, lua_CFunction fn) {
    lua_pushstring(L, name);
    lua_pushlightuserdata(L, (void *)fn);
    lua_pushcclosure(L, logged_call, 2);
}

void note(const char *fmt, ...) {
    if (!log()) return;
    va_list ap;
    va_start(ap, fmt);
    fputs("# ", g_log);
    vfprintf(g_log, fmt, ap);
    fputc('\n', g_log);
    va_end(ap);
}

void frame() {
    if (!g_log) return;
    g_frame++;
    if (g_frame % 60 == 0) fflush(g_log);
}

namespace {
unsigned int g_msvc_state = 1;   // MSVC's initial seed
int msvc_rand() {
    g_msvc_state = g_msvc_state * 214013u + 2531011u;
    return (int)((g_msvc_state >> 16) & 0x7fff);
}
void msvc_srand(unsigned int seed) { g_msvc_state = seed; }
double oracle_time() { return 1262347200.0; }
}  // namespace

void use_oracle_time_and_rand() {
    tomi_rand = msvc_rand;
    tomi_srand = msvc_srand;
    tomi_rand_max = 32767;
    tomi_time = oracle_time;
    g_msvc_state = 1;
}

void close() {
    if (!g_log) return;
    fprintf(g_log, "# end: %lu calls, %d functions wrapped, %lu frames\n", g_seq, g_nreg, g_frame);
    fclose(g_log);
    g_log = nullptr;
}

}  // namespace api_log
}  // namespace tt
