// Loads every .lua of the given archives with the stock 5.1.4 loader (lundump) as changed for
// the game, and checks the bytecode round-trips: lua_dump of the loaded function must give
// back the original bytes (strip flag 0), which proves header, constants (float numbers) and
// the opcode numbering are understood exactly.
//   lua_check <data root> <archive>...
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}
#include "platform.h"
#include "ttarch.h"

static int writer(lua_State *, const void *p, size_t sz, void *ud) {
    auto *out = static_cast<std::vector<uint8_t> *>(ud);
    out->insert(out->end(), (const uint8_t *)p, (const uint8_t *)p + sz);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: lua_check <data root> <archive>...\n"); return 2; }
    plat_set_data_root(argv[1]);
    int ok = 0, bad = 0;
    for (int a = 2; a < argc; a++) {
        tt::TTArchive ar;
        if (!ar.open(argv[a])) { printf("%s: %s\n", argv[a], ar.error().c_str()); return 1; }
        std::vector<uint8_t> buf;
        for (const auto &e : ar.entries()) {
            if (e.name.size() < 4 || e.name.compare(e.name.size() - 4, 4, ".lua") != 0) continue;
            ar.read(e, buf);
            lua_State *L = luaL_newstate();
            std::string chunk = "=" + e.name;
            int r = luaL_loadbuffer(L, (const char *)buf.data(), buf.size(), chunk.c_str());
            if (r != 0) {
                printf("  FAIL %s: %s\n", e.name.c_str(), lua_tostring(L, -1));
                bad++;
            } else {
                std::vector<uint8_t> out;
                lua_dump(L, writer, &out);
                if (out != buf) {
                    size_t i = 0;
                    while (i < out.size() && i < buf.size() && out[i] == buf[i]) i++;
                    printf("  DIFF %s: dump %zu bytes vs %zu, first difference at %zu\n", e.name.c_str(), out.size(), buf.size(), i);
                    bad++;
                } else {
                    ok++;
                }
            }
            lua_close(L);
        }
    }
    printf("%d scripts load and round-trip, %d fail\n", ok, bad);
    return bad ? 1 : 0;
}
