# Lua 5.1.4 (PUC-Rio, MIT licence: COPYRIGHT)

Stock Lua 5.1.4 (lua.org, lua-5.1.4.tar.gz, SHA-256 b038e225eaf2a5b57c9bcc35cd13aa8c6c8288ef493d52970c9545074098af3a)
without `lua.c`, `luac.c`, `print.c`, with the changes Telltale made for Tales of Monkey Island
(docs/lua-vm.md). Every change is marked `TOMI:`.

- `luaconf.h`: `lua_Number` is `float`.
- `lopcodes.h`, `lopcodes.c`: Telltale's opcode numbering (7 unused slots, 45 opcodes), so the
  game's compiled scripts load as they are.
- `lvm.h`, `lvm.c`: `luaV_equalval` for every comparison; a table with `__eq` is asked even when
  the other value has another type.
- `lundump.c`, `ldump.c`: string lengths in compiled chunks are 32-bit on every host (the PC test build is 64-bit).
- `lauxlib.c/.h`: `luaL_loadfile` goes through `tomi_loadfile_hook` when set (the game's
  `ttg_luaL_loadfile` reads scripts from its archives).
- `loadlib.c`: `require`'s loaders are `preload` and `loader_TT` (the module name is the file
  name, loaded with `luaL_loadfile`), as in the game.
