# The script VM: Lua 5.1 with two changes

Sources: iPad build `GameEngine/lua/src/*` (570 functions, all named), `luaP_opmodes`
(0x5482b0), `luaV_execute` (0x125bc), `luaV_equalval` (0x11e08) / `orig_luaV_equalval` (0x11cf4).

## Stock parts
All 28 source files of Lua 5.1 are present with their stock function names (lapi, lauxlib,
lbaselib, lcode, ldblib, ldebug, ldo, ldump, lfunc, lgc, linit, liolib, llex, lmathlib, lmem,
loadlib, lobject, loslib, lparser, lstate, lstring, lstrlib, ltable, ltablib, ltm, lundump,
lvm, lzio). The string `Lua 5.1` is in the binary; the PC build reports 5.1.4.
=> **Link stock Lua 5.1.4 (MIT)** and apply the changes below.

## Change 1: lua_Number is a 32-bit float (done: `src/lua/luaconf.h`)
Bytecode header byte 10 = 4 (size of lua_Number), byte 11 = 0 (not integral). Only
`LUA_NUMBER` changes to `float` (and `LUA_NUMBER_SCAN` to `"%f"`); the rest stays stock, which is
what the binary does: `luaV_tostring` (0x121b4) prints `"%.14g"` of the float promoted to double
(0.1 -> "0.10000000149012"), `luaO_str2d` (0x10610) uses `strtod` and stores a float,
`luai_nummod` / `luai_numpow` use the double `floor` / `pow`.

## Change 2: renumbered opcodes (45 instead of 38)
The stock opcodes keep their order and operand layout; 7 dummy slots are inserted. Telltale
number -> stock name:

| TT | op | TT | op | TT | op | TT | op | TT | op |
|---:|---|---:|---|---:|---|---:|---|---:|---|
| 0 | *dummy* | 9 | SETGLOBAL | 18 | MUL | 27 | JMP | 36 | RETURN |
| 1 | MOVE | 10 | SETUPVAL | 19 | DIV | 28 | EQ | 37 | FORLOOP |
| 2 | LOADK | 11 | SETTABLE | 20 | MOD | 29 | LT | 38 | FORPREP |
| 3 | LOADBOOL | 12 | NEWTABLE | 21 | POW | 30 | LE | 39 | TFORLOOP |
| 4 | LOADNIL | 13 | *dummy* | 22 | UNM | 31 | TEST | 40 | SETLIST |
| 5 | GETUPVAL | 14 | SELF | 23 | NOT | 32 | TESTSET | 41 | *dummy* |
| 6 | GETGLOBAL | 15 | *dummy* | 24 | LEN | 33 | CALL | 42 | CLOSE |
| 7 | GETTABLE | 16 | ADD | 25 | CONCAT | 34 | TAILCALL | 43 | CLOSURE |
| 8 | *dummy* | 17 | SUB | 26 | *dummy* | 35 | *dummy* | 44 | VARARG |

Evidence: `luaP_opmodes` has 45 entries (the dummies' mode is A=1, B=R, C=N); `luaV_execute`
switches on `op - 1 <= 43`, and the jump-table entries of 8, 13, 15, 26, 35, 41 (and op 0)
all go to the default case. All 100 chapter 1 scripts (48,825 instructions) disassemble
cleanly; no dummy is ever used.

Port (done, `src/lua/lopcodes.h/.c`): the enum and the tables are renumbered with
`OP_TT_DUMMY0..6`, so the stock loader takes the files as they are. `tests/lua_check`: every
Ch. 1 script loads and `lua_dump` reproduces its bytes exactly.

## Change 3: equality across types
`luaV_equalval(L, t1, t2)` (0x11e08) wraps the stock function (renamed `orig_luaV_equalval`):
same types -> stock. Different types and `t1` a table with a metatable that has `__eq`
(`fasttm`) -> the result of that `__eq` (stock Lua 5.1: never equal). Only the first operand
is looked at. `equalobj` calls `luaV_equalval` without testing the types first (OP_EQ calls it
directly, 0x12fa0), also for `lua_equal`. Ported in `src/lua/lvm.c`.

## Change 4: script files come from the archives
`luaL_loadfile` -> `ttg_luaL_loadfile` (0x3b5bac, resource system; `.lenc` = Blowfish-encrypted
PC scripts); `require`'s loaders are preload and `loader_TT` (0x131498). Port: a hook in
`lauxlib.c` set by the ScriptManager, and `loader_TT` in `loadlib.c`. 64-bit hosts read the
chunks' string lengths as 32-bit (`lundump.c` / `ldump.c`).

## Change 5: `table.contains` (done: `src/lua/ltablib.c`)
Telltale added `table.contains(t, v)` to the table library (`luaB_tcontains`, iPad 0x136f08):
walks `t` with `lua_next` and returns true at the first value `lua_equal` to `v` (so `__eq`
applies), else false. `module_selectionscreen.lua`, `buttonmanager.lua` and
`module_ui_element.lua` use it. (`luaB_tfind` is in the binary too, not registered in `table`.)

## Engine globals
`error` is the engine's LuaAlert: it reports and **does not throw**. `print` and `_ALERT` go to
the console. See docs/script-system.md.

## Standard libraries the scripts use
`table`, `string`, `math`, `os` (time), `io` (4 references), `debug` (8), `pairs`,
`ipairs`, `print`, `tostring`, `tonumber`, `assert`, `rawget`, `rawset`, `setmetatable`,
`getmetatable`, `unpack`, `type`, `_G`, `require`. The engine registers its own `require`
/ `Print` etc. via the script API (docs/script-api.md).

`os.date` (src/lua/loslib.c, the port's): `"%c"` is written as MSVC's C locale does,
`%m/%d/%y %H:%M:%S` - the PC game's form, on every platform (the save menu's slot dates; the
Vita's own C library would write `Thu Dec 17 09:12:33 2026`). On the Vita the local time comes
from the system clock settings (SceRtc: UTC to local), as its C library has no time zone.
`tomi_time` / `tomi_rand` (lauxlib.h) fix the clock and the random numbers for comparisons with
the PC oracle (script_run).
