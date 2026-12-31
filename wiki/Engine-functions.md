# 14. Engine functions

[Home](Home) · previous: [Script API](Script-API) · next: [What is ported](What-is-ported)

This chapter lists every function of the original Telltale Tool engine that the project has
studied and written about: in the working log (`RECON.md`), in `docs/*.md`, and in the comments of the
port's code (`src/engine/`). The functions of the Lua script API (the `lua...` functions that scripts call,
such as `luaAgentHide`) have their own list in [Script API](Script-API) and are left out here; the Lua virtual machine's own
changes are in.

**How to read an entry.** The heading gives the original's name and its address in the program.
Most names come from the **iPad build**, which kept its function names (debug symbols). A few
addresses are in the **PC build** (`MonkeyIsland101.exe`, 2011), which has no names, so those
functions are named here by what they do. No function below comes from the Wii build: the Wii
work only read its data files. "address not noted" means the notes name the function but not
where it is.

Each entry says in plain words what the function does and why it mattered to the port, then
which port file does the same job, then a short sketch in C. **The sketches are not Telltale's
code.** They are the rule, written again in the project's own words and names, the way clean port code
would say it. They leave out error handling and anything the notes do not describe. Where the
notes give no rule, the entry says "behaviour not written down".

Names used in the sketches: `Vec3`, `Quat` (x, y, z, w) and `Transform` (a rotation plus a
position) are the usual 3D maths types; `Props` is a property set; `Agent` is one object of a
scene (a character, a camera, a light, a text ...); `Controller` is a playback controller (the
clock of a playing chore, animation or sound).

---

### Scripts and threads

#### `GameEngine::Loop` (iPad 0x3364b8)
The game's main loop, once a frame. Its order mattered: the port first ran the boot script
before opening the scenes the system script had asked for, and the calls came out in a
different order from the PC game. Following this order put 90 % of the first 4,000 script
calls in the same order as the real game. Port: `src/engine/script/script_manager.cpp`
(`ScriptManager::update`).
```c
void game_loop_once(void) {
    update_playback_controllers();     /* chore, animation and sound clocks */
    update_scenes();                   /* open / add the scenes asked for */
    setup_new_agents();                /* + property-change callbacks */
    save_load_update();                /* a queued new game or load */
    script_manager_update();           /* a queued script restart, then the threads */
    update_property_changes();
    update_triggers();
    render_frame();
}
```

#### `WinMain` / `GameEngine::Initialize` (PC 0x40add0)
Start-up on the PC: the engine is set up, the preferences' system script and project script run,
and only then is the boot script *queued* (it runs on a later pass of the loop). The port used to
run the boot script at once. Port: `src/engine/script/script_manager.cpp`, `tests/script_run`.
```c
void start_game(void) {
    engine_initialize();               /* preferences, resources, script state */
    run_system_script();               /* "LUA System File": _system.lua */
    run_project_script();              /* "Project Script": _project.lua */
    queue_load_script("_boot.lua");    /* done by the loop, not now */
    for (;;) game_loop_once();
}
```

#### `GameEngine::SetProjectScript` (PC 0x51e780)
Runs the preferences' "Project Script" (`_project.lua`) once at start-up, through DoLoad. The
port had never run it, so the sound mix values it sets were missing. Port:
`src/engine/script/script_manager.cpp` (`run_project_script`).
```c
void run_project_script(void) {
    const char *name = prefs_get_string("Project Script");
    if (name && *name) script_do_load(name);
}
```

#### `ScriptManager::Initialize` (iPad 0x3b6c50)
Makes a fresh Lua state: the standard libraries, `print` to the console, `error` and `_ALERT`
replaced by a version that reports and carries on, the 48 groups of engine functions, a few
helper globals, and the metatables for property sets, Symbols and engine objects. Port:
`src/engine/script/script_manager.cpp` (`initialize`).
```c
lua_State *script_initialize(bool loaded_from_save) {
    lua_State *L = luaL_newstate();
    luaL_openlibs(L);
    set_global_function(L, "print",  console_print);
    set_global_function(L, "_ALERT", alert_and_continue);
    set_global_function(L, "error",  alert_and_continue);   /* does not throw */
    register_all_api_collections(L);
    install_metatables(L);             /* PropertySet, Symbol, script objects */
    set_global_bool(L, "loaded", loaded_from_save);
    return L;
}
```

#### `ttg_luaL_loadfile` (iPad 0x3b5bac)
Telltale's replacement for Lua's file loader: scripts come out of the game's archives, not from
disk, and on the PC an encrypted `.lenc` copy is tried when the `.lua` is missing. Port:
`src/engine/script/script_manager.cpp` (`load_hook`) and `src/lua/lauxlib.c`.
```c
int load_script_file(lua_State *L, const char *name) {
    Buffer b;
    if (resource_read(name, &b))
        return luaL_loadbuffer(L, b.data, b.size, name);
    if (resource_read(with_extension(name, ".lenc"), &b)) {   /* PC data only */
        blowfish_decrypt_telltale(&b);
        return luaL_loadbuffer(L, b.data, b.size, name);
    }
    return LUA_ERRFILE;
}
```

#### `loader_TT` (iPad 0x131498)
The only file loader `require` has (besides preloaded modules): the module name is used as the
file name and loaded through the archives. Port: `src/lua/loadlib.c`.
```c
int require_loader(lua_State *L) {
    const char *module = luaL_checkstring(L, 1);
    if (load_script_file(L, module) != 0) return 0;   /* not found */
    return 1;                                          /* the chunk to run */
}
```

#### `ScriptManager::DoLoad` (iPad 0x3b5348, PC 0x514dc0)
Loads a script file and runs it, remembers it as the "most recent file" (the script a save game
starts again), remembers the global `OnSetupAgent`, then forbids new globals. Port:
`src/engine/script/script_manager.cpp` (`do_load`).
```c
void script_do_load(const char *file) {
    if (load_script_file(L, file) == 0) run_chunk(L);
    strcpy(most_recent_file, file);
    remember_global_function("OnSetupAgent");
    call_global("ttSetErrorOnGlobalCreation");   /* also when loading failed */
}
```

#### `ScriptManager::Load` (LoadScript, iPad 0x3ae788)
Does not run the script at once: it only notes the name (and whether a save game asked for it).
The next update throws the whole Lua state away, makes a new one and runs the file. Port:
`src/engine/script/script_manager.cpp` (`request_load`).
```c
void script_request_load(const char *file, bool from_save) {
    strcpy(pending_file, file);
    pending_from_save = from_save;     /* becomes the global `loaded` */
}
```

#### `ScriptManager::SetSystemScript` (iPad 0x3aea84)
After every Lua restart, runs the preferences' "LUA System File" (`_system.lua`), which loads all
the shared scripts. Port: `src/engine/script/script_manager.cpp`.
```c
void run_system_script(void) {
    const char *name = prefs_get_string("LUA System File");
    if (name && resource_exists(name)) script_do_system_file(name);
}
```

#### `ScriptManager::Shutdown` (iPad 0x3b66c0, PC 0x51a2f0)
Before the Lua state is torn down, runs `InputMapperDeactivateAll()` as a script thread. The PC
log showed that call before every restart; the port had missed it. Port:
`src/engine/script/script_manager.cpp`.
```c
void script_shutdown(void) {
    script_execute("InputMapperDeactivateAll()");   /* as a thread */
    kill_all_threads();
    lua_close(L);
}
```

#### `ScriptManager::CreateThread` (iPad 0x33be0, with Part1 0x339ec and Part2 0x331b4)
Starts a script thread (a Lua coroutine) and runs it *at once*, until it first waits; it then
goes on from the next update. Port: `src/engine/script/script_manager.cpp` (`create_thread`).
```c
Thread *create_thread(lua_State *L, int function_index, int nargs) {
    Thread *t = new_thread(L, function_index, nargs);
    run_thread(t);                     /* until its first yield or sleep */
    return t;
}
```

#### `ScriptManager::Update` (iPad 0x3b7d0c)
Once a frame: a pending LoadScript restarts the Lua state; then every sleeping thread whose time
is up (or whose wait is over) wakes, and every ready thread is resumed. Threads made during this
update already ran once and wait for the next one. Port: `src/engine/script/script_manager.cpp`
(`update`).
```c
void script_manager_update(float dt) {
    if (pending_file[0]) {
        script_shutdown();
        L = script_initialize(pending_from_save);
        script_do_load(pending_file);
        pending_file[0] = 0;
    }
    for (Thread *t = first_thread; t; t = t->next) {
        if (t->made_this_update) continue;
        if (t->state == SLEEPING) wake_thread(t, dt);
        if (t->state == READY) run_thread(t);
    }
}
```

#### `ScriptManager::RunThread` (iPad 0x3b2a80)
Resumes one thread; a thread that returns without yielding is finished. Thread states: 2
sleeping, 3 ready, 4 dead. Port: `src/engine/script/script_manager.cpp` (`run_thread`).
```c
void run_thread(Thread *t) {
    int status = lua_resume(t->L, t->nargs);
    t->nargs = 0;
    if (status != LUA_YIELD) t->state = DEAD;      /* finished or failed */
}
```

#### `ScriptManager::WakeThread` (iPad 0x3b63dc)
Decides whether a sleeping thread may run again: its timer ran out, or the thing it waits for
(a dialog, a controller) says it is done. Port: `src/engine/script/script_manager.cpp`.
```c
void wake_thread(Thread *t, float dt) {
    if (t->wait_handler) {
        if (t->wait_handler_done(t)) t->state = READY;
    } else if ((t->sleep_left -= dt) <= 0) {
        t->state = READY;
    }
}
```

#### `ScriptManager::Execute` / `ExecuteNoThread` (iPad, address not noted)
Run a piece of Lua for the engine. `Execute` starts it as a new thread (property callbacks, input
events, dialog scripts use this); `ExecuteNoThread` calls it directly and waits for it (the
camera-change callbacks use this). Port: `src/engine/script/script_manager.cpp` (`execute`).
```c
void script_execute(const char *code)          { create_thread_from_string(code); }
void script_execute_no_thread(const char *code) { run_string_now(code); }
```

#### `LuaAlert` (iPad 0x3aeda4)
What `error()` and `_ALERT` do in the game: print the message and carry on. In stock Lua,
`error()` stops the script; in the game it does not, so the port must not either. Port:
`src/engine/script/script_manager.cpp`.
```c
int alert_and_continue(lua_State *L) {
    console_print_error(lua_tostring(L, 1));
    return 0;                          /* no lua_error(): the script goes on */
}
```

#### `LuaOutput` (iPad 0x3b0d08)
The game's `print`: the arguments go to the console. Port: `src/engine/script/script_manager.cpp`.
```c
int console_print(lua_State *L) {
    for (int i = 1; i <= lua_gettop(L); i++) console_write(luaL_tolstring_like(L, i));
    console_write("\n");
    return 0;
}
```

#### `LUAFunction::Call` (iPad 0x37352c)
How the engine calls back into a script with one value (the dialog callbacks): the function and
its argument start as a new thread. Port: `src/engine/dialog/dialog_manager.cpp`.
```c
void call_lua_function(LuaRef fn, int value) {
    Thread *t = new_thread_for(fn);
    push_number(t->L, value);
    run_thread(t);
}
```

#### `ScriptObject::AllocTable` / `ScriptObject::PushTable` (iPad 0x34f1c / 0x350a0)
Every engine object a script sees (an agent, a scene, a property set ...) is one Lua table,
made once and reused, holding a hidden pointer to the object. An agent's table also holds its
property set as `mProps`. Port: `src/engine/script/script_object.cpp`.
```c
void push_script_object(lua_State *L, EngineObject *obj) {
    if (!obj->lua_table) {                   /* made once */
        lua_newtable(L);
        set_hidden_pointer(L, "__ScriptObject", obj);
        if (obj->type == AGENT) set_field_object(L, "mProps", agent_props(obj));
        obj->lua_table = lua_ref(L);
    }
    lua_getref(L, obj->lua_table);
}
```

#### `ScriptManager::GetScriptObject` (iPad 0x3b03a0)
The reverse: from a Lua value back to the engine object (the hidden pointer in the table).
Port: `src/engine/script/script_object.cpp`, `script_value.h`.
```c
EngineObject *get_script_object(lua_State *L, int index) {
    if (!lua_istable(L, index)) return NULL;
    return get_hidden_pointer(L, index, "__ScriptObject");
}
```

#### `ScriptManager::PropertySetIndex` / `PropertySetNewIndex` (iPad 0x3b3cf8 / 0x3b4dec)
The metatable functions that let a script read and write a property set like a table
(`props["Walk Speed Scale"]`). Reading looks in the set and its parents; writing goes through
SetPropertyValue. Port: `src/engine/script/script_object.cpp`.
```c
int props_index(lua_State *L) {            /* props[key] */
    Props *p = get_script_object(L, 1);
    Value *v = props_find(p, symbol_from_lua(L, 2));  /* also in parents */
    return v ? push_value(L, v) : (lua_pushnil(L), 1);
}
int props_newindex(lua_State *L) {         /* props[key] = value */
    set_property_value(get_script_object(L, 1), symbol_from_lua(L, 2), L, 3);
    return 0;
}
```

#### `SymbolEqual` (iPad 0x3b1428)
The `==` of Symbol objects: a Symbol equals another Symbol or a string with the same hash. This
is why Telltale changed Lua's equality test (see `luaV_equalval`). Port:
`src/engine/script/script_object.cpp`.
```c
int symbol_eq(lua_State *L) {
    uint64_t a = symbol_from_lua(L, 1), b = symbol_from_lua(L, 2);  /* string: hash it */
    lua_pushboolean(L, a == b);
    return 1;
}
```

#### `ScriptManager::PushObject` (iPad 0x3b15f4)
Turns an engine value into a Lua value: numbers, booleans, strings, Symbols as objects, vectors
and colours as tables, file handles as resource objects, containers as container objects; an
"animation or chore" value gives the chore if set, else the animation. Port:
`src/engine/script/script_value.cpp`.
```c
int push_value(lua_State *L, const Value *v) {
    switch (v->type) {
    case T_INT: case T_FLOAT: lua_pushnumber(L, v->number); break;
    case T_BOOL:   lua_pushboolean(L, v->boolean); break;
    case T_STRING: lua_pushstring(L, v->string); break;
    case T_SYMBOL: push_symbol_object(L, v->symbol); break;
    case T_VECTOR3: push_xyz_table(L, v->vec); break;
    case T_HANDLE: push_resource_object(L, v->file_name); break;
    case T_ANIM_OR_CHORE: push_resource_object(L, v->chore[0] ? v->chore : v->anim); break;
    default: if (is_container(v)) push_container_object(L, v); else lua_pushnil(L);
    }
    return 1;
}
```

#### `PushRangeFloat` (iPad 0x3ad814)
One case of PushObject: a float range becomes a table `{min = .., max = ..}`. Port:
`src/engine/script/script_value.cpp`.
```c
void push_float_range(lua_State *L, float lo, float hi) {
    lua_createtable(L, 0, 2);
    lua_pushnumber(L, lo); lua_setfield(L, -2, "min");
    lua_pushnumber(L, hi); lua_setfield(L, -2, "max");
}
```

#### `ScriptManager::SetPropertyValue` (iPad 0x3b2d50)
Writes a Lua value into a property set, converted to the type the key already has (found in the
set or a parent); a new key takes its type from the value. Port:
`src/engine/script/script_value.cpp`, `script/api_property.cpp`.
```c
void set_property_value(Props *p, Symbol key, lua_State *L, int index) {
    Value *old = props_find(p, key);           /* here or in a parent */
    int type = old ? old->type : type_of_lua_value(L, index);
    Value v = convert_lua_value(L, index, type);
    props_set_local(p, key, &v);               /* always into this set */
}
```

#### `PopSymbol` (iPad 0x3b1228)
Reads a script argument as a Symbol (a property key or a name). Behaviour not written down
beyond its name; the port takes a Symbol object or hashes a string. Port:
`src/engine/script/script_value.cpp`.
```c
uint64_t symbol_from_lua(lua_State *L, int index) {
    if (lua_isstring(L, index)) return crc64_lower(lua_tostring(L, index));
    return symbol_object_hash(L, index);
}
```

#### `GetResourceHandle<PropertySet>` (iPad 0x3503c4)
When a script names a property set by a string, the name gets the extension `.prop`: a script
asking for "ui_item_breathMints" reads `ui_item_breathmints.prop`. Port:
`src/engine/script/script_value.cpp`.
```c
Props *props_from_lua(lua_State *L, int index) {
    if (lua_isstring(L, index))
        return props_load(with_extension(lua_tostring(L, index), ".prop"));
    return get_script_object(L, index);
}
```

#### `ScriptObject::SetDialogWaitingOn` (iPad, address not noted)
Makes a thread sleep until a given dialog instance has finished (what `DialogWait` uses). Port:
`src/engine/script/api_dialog.cpp`, `dialog/dialog_manager.cpp`.
```c
void wait_for_dialog(Thread *t, int dialog_id) {
    t->state = SLEEPING;
    t->wait_handler_done = dialog_finished;    /* checked by wake_thread */
    t->wait_id = dialog_id;
}
```

#### `LuaFunctionRegObject::LuaFunctionRegObject` (iPad 0x3317c -> 0x33164; PC 0x512c50)
At start-up, each of the engine's script functions registers itself by name in a list (879 on
the PC). The project read the iPad's calls to list all 896 names; the PC test tool (the
"oracle") replaces this one function to log every script call of the real game. Port:
`src/engine/script/api_names.inc`; `tests/oracle/d3d9_proxy`.
```c
typedef struct Reg { const char *name; lua_CFunction fn; struct Reg *next; } Reg;
void register_function(Reg *self, Reg **list, lua_CFunction fn, const char *name) {
    self->name = name;
    self->fn = fn;
    self->next = *list;                /* pushed on the front of the list */
    *list = self;
}
```

#### `luaV_equalval` (iPad 0x11e08)
Telltale's change to Lua's `==`: when the two values have different types and the first is a
table with an `__eq` metamethod, that metamethod decides (stock Lua says "not equal"). It lets
a Symbol object equal a string. Port: `src/lua/lvm.c`; `lvm.h`'s quick
test `equalobj` (used by the `==` instruction) goes through it, so `Symbol == "string"` in a
script is true at last (every inventory combine had failed).
```c
int values_equal(lua_State *L, const TValue *a, const TValue *b) {
    if (ttype(a) == ttype(b)) return stock_equalval(L, a, b);
    const TValue *eq = ttistable(a) ? metamethod(L, a, TM_EQ) : NULL;
    if (!eq) return 0;
    return call_eq_metamethod(L, eq, a, b);   /* only the first operand is looked at */
}
```

#### `luaV_execute` (iPad 0x125bc), with the opcode table `luaP_opmodes` (0x5482b0)
The Lua interpreter loop. Telltale renumbered the instructions: the stock 38 keep their order
but 7 unused slots are put between them (45 in all). The port renumbers its copy the same way,
so the game's compiled scripts load unchanged. Port: `src/lua/lopcodes.h/.c`.
```c
/* game number -> stock instruction; the gaps are never used */
static const int game_to_stock[45] = {
    DUMMY, MOVE, LOADK, LOADBOOL, LOADNIL, GETUPVAL, GETGLOBAL, GETTABLE, DUMMY,
    SETGLOBAL, SETUPVAL, SETTABLE, NEWTABLE, DUMMY, SELF, DUMMY, ADD, SUB, MUL, DIV,
    MOD, POW, UNM, NOT, LEN, CONCAT, DUMMY, JMP, EQ, LT, LE, TEST, TESTSET, CALL,
    TAILCALL, DUMMY, RETURN, FORLOOP, FORPREP, TFORLOOP, SETLIST, DUMMY, CLOSE,
    CLOSURE, VARARG };
```

#### `luaV_tostring` (iPad 0x121b4) and `luaO_str2d` (iPad 0x10610)
Number to text and back. The game's Lua numbers are 32-bit floats; turning one into text prints
it as a double with 14 digits (so 0.1 prints as 0.10000000149012). Stock Lua with the number
type set to float does exactly this. Port: `src/lua/luaconf.h`.
```c
void number_to_text(char *out, float n) { sprintf(out, "%.14g", (double)n); }
int  text_to_number(const char *s, float *out) {
    char *end; double d = strtod(s, &end);
    *out = (float)d;
    return end != s;
}
```

#### `luaB_tcontains` (iPad 0x136f08)
`table.contains(t, v)`, Telltale's addition to Lua's table library: true when any value of the
table equals `v` (with `__eq`, so Symbols match strings). Three UI scripts need it. Port:
`src/lua/ltablib.c`.
```c
int table_contains(lua_State *L) {
    lua_pushnil(L);
    while (lua_next(L, 1)) {
        if (lua_equal(L, -1, 2)) { lua_pushboolean(L, 1); return 1; }
        lua_pop(L, 1);
    }
    lua_pushboolean(L, 0);
    return 1;
}
```

#### Stock Lua functions found in the PC program (PC `lua_gettop` 0x5ae240, `lua_type` 0x5ae400, `lua_tonumber` 0x5ae5d0, `lua_toboolean` 0x5ae650, `lua_tolstring` 0x5ae680, `lua_pushnumber` 0x5ae870, `lua_pushstring` 0x5ae8f0, `luaL_checkany` 0x5aff80, `luaL_where` 0x5af5a0, `luaL_loadbuffer` 0x5afc50, `lua_pcall` 0x5aefd0, `lua_getstack` 0x6673e0, `lua_getinfo` 0x6681d0, `lua_close` 0x668820, `luaB_type` 0x793910, `luaB_tonumber` 0x7933b0, `luaB_tostring` 0x793e60, `os_time` 0x7904e0, `os_date` 0x790260, C library `_time64` 0x7b1a49)
Ordinary Lua 5.1 functions, located in the nameless PC program so the oracle could read the
script stack, run test commands between frames and fix the clock. They behave as stock Lua; the
one point to know is that the PC's Lua values are 8 bytes (float numbers). Port: none needed
(stock Lua in `src/lua/`); used by `tests/oracle/d3d9_proxy`.
```c
/* the oracle's use of them, between two frames */
void oracle_run(lua_State *L, const char *code) {
    if (luaL_loadbuffer(L, code, strlen(code), "oracle") == 0)
        lua_pcall(L, 0, 0, 0);
}
```

#### Blowfish for PC scripts: constructor (PC 0x5ad550), key schedule (PC 0x5ad350), decrypt (PC 0x5ac6a0)
The PC's scripts are stored encrypted (`.lenc`). It is standard Blowfish over 8-byte blocks with
the standard key set-up, except that decryption uses the round keys in a changed order: 17 down
to 5, then 2, 1, 4, 3, 0. The key is read from the user's own copy of the program, never stored
in the project. Port: `src/engine/script/lenc.cpp` (only for comparing with the PC game).
```c
void decrypt_block(const Blowfish *bf, uint32_t *left, uint32_t *right) {
    static const int order[18] = {17,16,15,14,13,12,11,10,9,8,7,6,5,2,1,4,3,0};
    uint32_t l = *left, r = *right;
    for (int i = 0; i < 16; i++) {
        l ^= bf->p[order[i]];
        r ^= feistel(bf, l);
        swap(&l, &r);
    }
    swap(&l, &r);
    r ^= bf->p[order[16]];
    l ^= bf->p[order[17]];
    *left = l; *right = r;
}
```

### Property sets

#### `PropertySet::MetaOperation_Serialize` (iPad 0x1396a0)
How a property set (a `.prop` file, or the properties inside a scene or chore) is stored: its
version, flags and list of parent files, then the keys grouped by value type. With flag 0x400 a
second property set follows, which the game reads and throws away; missing that left the last
bytes of every chore unread. Port: `src/engine/meta/meta.cpp`.
```c
void read_property_set(Stream *s, Props *p) {
    read_members(s, p);                    /* version, flags, parent list */
    begin_block(s);
    int groups = read_i32(s);
    for (int g = 0; g < groups; g++) {
        Type t = p->version == 0 ? type_from_string(s) : type_from_symbol(s);
        int n = read_i32(s);
        for (int i = 0; i < n; i++) {
            Symbol key = read_symbol(s);
            props_set_local(p, key, read_value(s, t));
        }
    }
    if (p->flags & 0x400) { Props junk; read_property_set(s, &junk); }
    end_block(s);
}
```

#### `KeyInfo::SetValue` (iPad 0x144f8)
Writing a key's value; after writing, it marks the change so the key's callbacks run (see the
next entries). Port: `src/engine/props/property_set.cpp` (`PropertySet::set`).
```c
void key_set_value(Props *p, Symbol key, const Value *v) {
    store_value(p, key, v);
    mark_key_modified(p, key);
}
```

#### `MarkKeyModified` (iPad 0x142c4)
Finds every callback that should hear about a changed key: those on the set itself, and those on
any set below it that still gets this key from it (no set in between has its own value). Port:
`src/engine/props/property_set.cpp` (`PropCache::key_changed`).
```c
void mark_key_modified(Props *changed, Symbol key) {
    mark_callbacks(changed, key);
    for (Props *child = first_child(changed); child; child = next_child(child))
        if (!has_local_key(child, key))        /* still inherits it */
            mark_key_modified(child, key);
}
```

#### `ProcessModifications` (iPad 0x139364) and `UpdatePropertyChanges` (iPad 0x139528)
Runs the marked key callbacks. A callback may change other keys, so it repeats, at most 10
times. The main loop does this at six points of the frame and at the end of agent set-up. Port:
`src/engine/props/property_set.cpp`, `script/api_propcb.cpp`.
```c
void update_property_changes(void) {
    for (int pass = 0; pass < 10 && any_marked_callback(); pass++) {
        Callback *list = take_marked_callbacks();
        for (Callback *c = list; c; c = c->next) call_key_callback(c);
    }
}
```

#### `LUAPropertyKeyCallback::Call` (iPad 0x373828)
Calls a script's key callback: a new thread running the function with the key (as a Symbol) and
its new value. Port: `src/engine/script/api_propcb.cpp`.
```c
void call_key_callback(Callback *c) {
    Thread *t = new_thread_for(c->function);
    push_symbol_object(t->L, c->key);
    push_value(t->L, props_find(c->props, c->key));
    run_thread(t);
}
```

#### `GameEngine::CreatePreferences` (iPad 0xd6d78)
Builds the game's preferences: `prefs.prop` with every `prefs_*.prop` file as a parent. Port:
`src/engine/scene/world.cpp` (the user's saved preferences are not read yet).
```c
Props *create_preferences(void) {
    Props *prefs = props_load("prefs.prop");
    for (const char *f = first_file("prefs_*.prop"); f; f = next_file())
        props_add_parent(prefs, props_load(f));
    return prefs;
}
```

#### `GameLogic::Initialize` (iPad 0x330b38) and `GameLogic::SetProperties` (iPad 0x330670)
The "game logic" is the property set that dialog rules test. It starts as a run-time set
"runtime_game_logic.prop"; when `logic.lua` names the `logic_game` agent, that agent's run-time
properties take over. The port's version of this was a no-op at first. Port:
`src/engine/dialog/logic.cpp`.
```c
Props *game_logic;
void game_logic_init(void)          { game_logic = runtime_props("runtime_game_logic.prop"); }
void game_logic_set_agent(Agent *a) { game_logic = agent_runtime_props(a); }
```

#### `Rule::TestConditions` (iPad 0x331f8c) and `Rule::IsActive` (iPad 0x331f10)
A dialog rule decides whether an item, exchange or branch may show. An inactive rule fails; a
rule with no conditions passes; otherwise its condition group is tested. "Inactive" is a key in
the rule's own run-time properties. Port: `src/engine/dialog/logic.cpp`.
```c
bool rule_test(const Rule *r) {
    if (!rule_is_active(r)) return false;    /* "Inactive" key set */
    if (group_is_empty(&r->conditions)) return true;
    return group_test(&r->conditions);
}
```

#### `LogicGroup::Test` (iPad 0x33178c), `LogicGroup::TestConditions` (iPad 0x3319c4), `LogicGroup::IsEmpty` (iPad 0x330ce0)
A group holds items (or, when it has none, nested groups). Operator 1 means "all must hold"
(stop at the first false), 2 means "any" (stop at the first true); the last result counts.
Port: `src/engine/dialog/logic.cpp`.
```c
bool group_test(const LogicGroup *g) {
    bool result = true;
    int n = g->item_count ? g->item_count : g->group_count;
    for (int i = 0; i < n; i++) {
        result = g->item_count ? item_test(&g->items[i]) : group_test(&g->groups[i]);
        if (g->op == ALL && !result) break;
        if (g->op == ANY && result) break;
    }
    return result;
}
```

#### `LogicItem::Test` (iPad 0x331350)
One condition: a property set of expected values, compared with the game logic (or an agent's
run-time properties). A key the target lacks fails; the item's "negate" list turns a result
round. Chapter 1 uses only "equals". Port: `src/engine/dialog/logic.cpp`.
```c
bool item_test(const LogicItem *it) {
    Props *target = item_target(it);           /* game logic or an agent */
    if (!target) return true;                  /* missing target: skipped */
    for (int k = 0; k < it->key_count; k++) {
        Value *have = props_find(target, it->keys[k]);
        if (!have) return false;
        bool ok = values_equal_v(have, &it->expected[k]);
        if (it->negate[k]) ok = !ok;
        if (!ok) return false;
    }
    return true;
}
```

#### `Rule::PerformActions` (iPad 0x3323d4), `LogicGroup::PerformActions` (iPad 0x33117c), `LogicItem::Perform` (iPad 0x330d3c)
A rule can also change the game logic when its item or exchange finishes: each key the target
already has gets the item's value (or has it added or subtracted). Only a different value is
written, so callbacks fire only on a real change. Port: `src/engine/dialog/logic.cpp`.
```c
void item_perform(const LogicItem *it) {
    Props *target = item_target(it);
    for (int k = 0; k < it->key_count; k++) {
        Value *have = props_find(target, it->keys[k]);
        if (!have) continue;                       /* only existing keys */
        Value v = it->action[k] == ADD ? add(have, &it->expected[k])
                : it->action[k] == SUB ? sub(have, &it->expected[k])
                : it->expected[k];
        if (!values_equal_v(have, &v)) key_set_value(target, it->keys[k], &v);
    }
}
```

### Scenes, agents, nodes

#### `Scene::UpdateScenes` (iPad 0x327ca4)
Opening a scene is not done when a script asks (SceneOpen only writes the request down). At the
start of the next frame this function shuts all scenes down, loads the new one, creates its
agents, runs its start-up script string as a thread, tells the scripts the scene is open, and
preloads. Scenes added on top (SceneAdd) go through a second list. Port:
`src/engine/scene/world.cpp` (`World::open`, the deferred requests).
```c
void update_scenes(void) {
    if (open_request.scene[0]) {
        shutdown_all_scenes();
        Scene *s = load_scene(open_request.scene);
        scene_initialize(s);
        script_execute(open_request.script);        /* "func()" or "func(\"arg\")" */
        call_global_with_scene("EngineOnSceneOpenFinished", s);
        preload_scene(s);
        open_request.scene[0] = 0;
    }
    for (Request *r = add_requests; r; r = r->next) add_scene_now(r); /* "...AddFinished" */
}
```

#### `Scene::AddScene` (iPad 0x324df4)
Queues a scene to add on top of the open ones; asking twice for the same name adds it once.
Port: `src/engine/scene/world.cpp` (`request_add`).
```c
void scene_add(const char *name, const char *script) {
    for (Request *r = add_requests; r; r = r->next)
        if (same_name_ignoring_case(r->scene, name)) return;
    push_add_request(name, script);
}
```

#### `Scene::Initialize` (iPad 0x32769c)
Creates a scene's agents: first the scene's own agent (named like the scene), then the agents
whose data lives in scenes this one refers to, then its other agents, skipping "Scene:
Transient" ones. Without the referenced scenes, the dialog buttons lacked settings stored in
another scene file. Port: `src/engine/scene/world.cpp` (`World::open`).
```c
void scene_initialize(Scene *s) {
    create_agent_from_info(s, find_info(s, s->name));         /* the scene agent */
    create_referenced_agents(s);
    for (AgentInfo *ai = s->infos; ai; ai = ai->next)
        if (!agent_exists(ai->name) && !props_get_bool(ai->props, "Scene: Transient"))
            create_agent_from_info(s, ai);
}
```

#### `CreateAgentFromAgentInfo` (iPad 0x3239d8)
Makes one agent: its run-time property set has the scene file's set for that agent as parent
(which in turn has the `.prop` files as parents). Agent names are global. Port:
`src/engine/scene/world.cpp`.
```c
Agent *create_agent_from_info(Scene *s, AgentInfo *ai) {
    Agent *a = new_agent(ai->name, s);
    a->props = runtime_props(runtime_props_name(s, ai->name));
    props_add_parent(a->props, ai->props);
    return a;
}
```

#### `CreateReferencedAgents` (iPad 0x327028)
For each scene this one refers to, every agent described there is created here: with this
scene's description of the same name if there is one (else an empty one), and the referenced
description as an extra parent. Port: `src/engine/scene/world.cpp`.
```c
void create_referenced_agents(Scene *s) {
    for (SceneRef *ref = s->references; ref; ref = ref->next)
        for (AgentInfo *ri = ref->scene->infos; ri; ri = ri->next) {
            AgentInfo *local = find_info(s, ri->name);
            if (!local) local = add_empty_info(s, ri->name);
            props_add_parent(local->props, ri->props);
            create_agent_from_info(s, local);
        }
}
```

#### `Scene::AgentInfo::DeepReferenceFixUp` (iPad 0x322d78) and `BuildDeepReferenceAgentParents` (iPad 0x322f64)
When referenced scenes refer to further scenes, these follow the chain: for each referenced
scene in order, the scene the agent is found in is recorded (the last wins), and those sets are
added as parents down the chain. Port: `src/engine/scene/world.cpp`.
```c
void build_deep_parents(AgentInfo *ai, Scene *s) {
    for (SceneRef *ref = s->references; ref; ref = ref->next) {
        AgentInfo *found = find_info_deep(ref->scene, ai->name);   /* last one wins */
        if (found) { props_add_parent(ai->props, found->props); build_deep_parents(found, ref->scene); }
    }
}
```

#### `Scene::GetRuntimePropertiesName` (iPad 0x322528)
The name of an agent's run-time property set: `"<scene>:<agent>" Runtime Properties`. Port:
`src/engine/scene/world.cpp`.
```c
void runtime_props_name(char *out, const char *scene, const char *agent) {
    sprintf(out, "\"%s:%s\" Runtime Properties", scene, agent);
}
```

#### `Scene::CreateAgent` (iPad, address not noted)
Makes an agent while the game runs (AgentCreate); by default in the bottom scene. Port:
`src/engine/scene/world.cpp`.
```c
Agent *scene_create_agent(Scene *s, const char *name, Props *parent, Transform where) {
    if (!s) s = bottom_scene();
    Agent *a = new_agent(name, s);
    a->props = runtime_props(runtime_props_name(s, name));
    props_add_parent(a->props, parent);
    a->local = where;
    return a;
}
```

#### `Scene::ShutdownAll` (iPad, address not noted)
Closes every open scene and removes their agents (before a new scene opens, and at a new game
or load). It first ends every running dialog (`DialogUI::ShutDown`, `DialogManager::DeleteAll`);
the port does that too. Port: `src/engine/scene/world.cpp`.
```c
void shutdown_all_scenes(void) {
    end_all_dialogs();                               /* their current lines' chores stop */
    while (open_scenes) close_scene(open_scenes);   /* agents, cameras, layers */
}
```

#### `Scene::IsActiveScene` (iPad 0x3219a8)
True when the scene is open (in the active list). Port: `src/engine/script/api_agent.cpp`.
```c
bool scene_is_active(const Scene *s) { return list_contains(open_scenes, s); }
```

#### `Scene::GetPriority` (iPad 0x32164c)
A scene's priority, from its scene agent's "Scene Render Priority" (menus and interface scenes
are higher). Drawing order and picking (higher wins) follow it; with every scene at 0 the port
picked LeChuck behind an inventory button. Port: `src/engine/scene/world.cpp`.
```c
int scene_priority(const Scene *s) {
    return props_get_int(agent_props(s->scene_agent), "Scene Render Priority");
}
```

#### `Agent::SetupNewAgents` (iPad 0x31d2e0)
Once a frame, sets up the agents made since the last frame (their modules: cameras, walk
animators, lip sync ...; the scripts' agent-setup callback), runs property changes, and at the
end gives agents of a loaded save game their saved places. Port:
`src/engine/script/script_object.cpp` (`setup_new_agents`).
```c
void setup_new_agents(void) {
    for (Agent *a = take_new_agents(); a; a = a->next_new) setup_agent(a);
    update_property_changes();
    restore_saved_agents();            /* SaveLoadManager::RestoreAgents */
}
```

#### `Agent::SetupAgent` (iPad 0x31cdcc)
Sets up one agent: among other things it ties the key "Runtime: Visible" to SetVisibile, so any
write to that key shows or hides the agent, and calls it once so an agent can start hidden.
Port: `src/engine/scene/world.cpp`.
```c
void setup_agent(Agent *a) {
    agent_init_runtime_props(a);
    props_on_change(a->props, "Runtime: Visible", agent_set_visible_cb, a);
    agent_set_visible(a, props_get_bool(a->props, "Runtime: Visible"));
    setup_modules(a);                  /* camera, walk animator, lip sync ... */
    call_agent_setup_callbacks(a);
}
```

#### `Agent::InitializeRuntimeProperties` (iPad 0x31c384)
When the agent has no "Runtime: Visible" yet, it gets one from "Scene: Start Visibility"
(default true). The port did not hide agents at start, so title cards, credits and other places'
models stood in the ocean scene. Port: `src/engine/scene/world.cpp`.
```c
void agent_init_runtime_props(Agent *a) {
    if (!props_has(a->props, "Runtime: Visible"))
        props_set_bool(a->props, "Runtime: Visible",
                       props_get_bool_or(a->props, "Scene: Start Visibility", true));
}
```

#### `Agent::SetVisibile` (iPad 0x31c078) and `Agent::SetHidden` (iPad 0x31c1e0)
Shows or hides an agent: a hidden flag in the agent (the one triggers test), the "Runtime:
Visible" key, and for a scene's own agent the whole scene. SetHidden calls it. (The misspelling
is the original's.) Port: `src/engine/scene/node.cpp` (`set_agent_hidden`).
```c
void agent_set_visible(Agent *a, bool visible) {
    a->hidden = !visible;
    props_set_bool_quiet(a->props, "Runtime: Visible", visible);
    if (a == a->scene->scene_agent) a->scene->hidden = !visible;
}
void agent_set_hidden(Agent *a, bool hide) { agent_set_visible(a, !hide); }
```

#### `Agent::HideChildren` (iPad 0x31c1ec)
Hides or shows every agent attached below this one, all the way down. The menu pages show and
hide their parts this way. Port: `src/engine/script/api_agent.cpp`, `scene/node.cpp`.
```c
void agent_hide_children(Agent *a, bool hide) {
    for (Agent *c = a->first_child; c; c = c->next_sibling) {
        agent_set_hidden(c, hide);
        agent_hide_children(c, hide);
    }
}
```

#### `Agent::GetChildNode` (iPad, address not noted)
Finds a named node under an agent, such as the "LookHere" point a walk animator adds, or a bone.
Port: `src/engine/scene/chore_play.cpp`, `render/renderer.cpp`.
```c
Node *agent_child_node(Agent *a, Symbol name) {
    for (Node *n = a->extra_nodes; n; n = n->next) if (n->name == name) return n;
    return skeleton_node(a, name);     /* a bone of its skeleton */
}
```

#### `Node::CalcGlobalPosAndQuat` (iPad 0x8e870)
An object's place in the world is its parent's place combined with its own local place. Port:
`src/engine/math/vec.h`, `scene/world.cpp` (`world_transform`).
```c
Transform node_world(const Node *n) {
    if (!n->parent) return n->local;
    return transform_mul(node_world(n->parent), n->local);   /* parent first */
}
```

#### `Transform::operator*` (iPad 0x8e14c)
Combining two placements, the parent first. The port had the rotations multiplied in the wrong
order: characters stood with their arms out until this was fixed. Port: `src/engine/math/vec.h`.
```c
Transform transform_mul(Transform parent, Transform local) {
    Transform r;
    r.rot   = quat_mul(parent.rot, local.rot);
    r.trans = vec_add(quat_rotate(parent.rot, local.trans), parent.trans);
    return r;
}
```

#### `Quaternion::operator*` (iPad 0x8d4b0)
The standard (Hamilton) product of two rotations, `a` then `b`. Port: `src/engine/math/vec.h`.
```c
Quat quat_mul(Quat a, Quat b) {
    Quat r;
    r.w = a.w*b.w - a.x*b.x - a.y*b.y - a.z*b.z;
    r.x = a.w*b.x + a.x*b.w + a.y*b.z - a.z*b.y;
    r.y = a.w*b.y - a.x*b.z + a.y*b.w + a.z*b.x;
    r.z = a.w*b.z + a.x*b.y - a.y*b.x + a.z*b.w;
    return r;
}
```

#### `operator*(Vector3, Quaternion)` (iPad 0x11d79c) and `operator/(Vector3, Quaternion)` (iPad 0x8e1d8)
Turning a vector by a rotation (the usual rotation-matrix form), and by its inverse. Port:
`src/engine/math/vec.h`.
```c
Vec3 quat_rotate(Quat q, Vec3 v) {
    Vec3 u = {q.x, q.y, q.z};
    Vec3 t = vec_scale(vec_cross(u, v), 2.0f);
    return vec_add(vec_add(v, vec_scale(t, q.w)), vec_cross(u, t));
}
Vec3 quat_unrotate(Quat q, Vec3 v) { return quat_rotate(quat_conjugate(q), v); }
```

#### `Quaternion::SetEuler` (iPad 0x11da78) and `Quaternion::GetEuler` (iPad 0x11db60)
Turning three angles into a rotation and back (radians; scripts use degrees). Getting angles
back is special-cased near straight up / down (|xy + zw| > 0.499). The two are not exact
inverses of each other, in the real game as in the port: (10, 20, 30) reads back as about
(-1.2, 22.8, 28.0) in both. Port: `src/engine/math/vec.h`.
```c
Vec3 quat_to_euler(Quat q) {
    float test = q.x*q.y + q.z*q.w;
    if (test >  0.499f) return (Vec3){0,  2*atan2f(q.x, q.w),  PI/2};
    if (test < -0.499f) return (Vec3){0, -2*atan2f(q.x, q.w), -PI/2};
    return (Vec3){ atan2f(2*q.x*q.w - 2*q.y*q.z, 1 - 2*q.x*q.x - 2*q.z*q.z),
                   atan2f(2*q.y*q.w - 2*q.x*q.z, 1 - 2*q.y*q.y - 2*q.z*q.z),
                   asinf(2*test) };
}
```

#### `Polar::Polar(Vector3)` (iPad 0x11d358)
Direction to angles: the sideways angle is atan2(x, z), the up-down angle is minus asin(y).
Used to tell a script where a target lies from an agent. Port: `src/engine/math/vec.h`.
```c
void polar_from_vec(Vec3 v, float *theta, float *phi) {
    Vec3 d = vec_normalize(v);
    *theta = atan2f(d.x, d.z);
    *phi   = -asinf(d.y);
}
```

#### Vector3 constants, start-up code (iPad 0x3b6a0)
The fixed directions are set at start-up: Up (0, 1, 0), Down (0, -1, 0), Right (-1, 0, 0), Left
(1, 0, 0), Forward (0, 0, 1), Backward (0, 0, -1). Right being -x surprised the port. Port:
`src/engine/script/api_node.cpp`, `math/vec.h`.
```c
const Vec3 kUp = {0,1,0}, kDown = {0,-1,0}, kRight = {-1,0,0},
           kLeft = {1,0,0}, kForward = {0,0,1}, kBackward = {0,0,-1};
```

#### `Vector3::Normalized(float length)` (iPad 0x8e27c)
A vector turned into the same direction with a chosen length. Port: `src/engine/math/vec.h`.
```c
Vec3 vec_with_length(Vec3 v, float len) {
    float n = vec_length(v);
    return n > 0 ? vec_scale(v, len / n) : v;
}
```

#### `Node::AttachTo` (iPad 0x320f10)
Hangs an object under another (or under one of its bones), either keeping where it is in the
world or keeping its local placement. Port: `src/engine/scene/world.cpp` (`attach`).
```c
void node_attach(Node *child, Node *parent, bool keep_world) {
    Transform w = node_world(child);
    child->parent = parent;
    if (keep_world) child->local = transform_mul(transform_inverse(node_world(parent)), w);
}
```

#### `Node::UnAttach` (iPad 0x320dc4)
Takes an object off its parent; with `true` it stays where it was in the world. Port:
`src/engine/scene/chore_play.cpp`, `scene/world.cpp`.
```c
void node_unattach(Node *n, bool keep_world) {
    Transform w = node_world(n);
    n->parent = NULL;
    if (keep_world) n->local = w;
}
```

#### `Node::SetWorldPosition` (iPad 0x8e9bc)
Puts an object at a world position, whatever its parent: the local position is worked out from
the parent's placement. Port: `src/engine/scene/world.cpp` (`set_world_position`).
```c
void node_set_world_pos(Node *n, Vec3 p) {
    if (!n->parent) { n->local.trans = p; return; }
    Transform pw = node_world(n->parent);
    n->local.trans = quat_unrotate(pw.rot, vec_sub(p, pw.trans));
}
```

#### `Node::SetWorldQuaternion` (iPad 0x3215a0)
Gives an object a world rotation: the local rotation is the parent's world rotation undone, then
the wanted one. Checked while hunting a rain rotation bug: the port already did the same. Port:
`src/engine/scene/world.cpp` (`set_world_rotation`).
```c
void node_set_world_rot(Node *n, Quat q) {
    if (!n->parent) { n->local.rot = q; return; }
    n->local.rot = quat_mul(quat_conjugate(node_world(n->parent).rot), q);
}
```

#### `Node::Forward` (iPad, address not noted)
The direction an object faces: Forward (0, 0, 1) turned by its world rotation. Lights use it as
their direction. Port: `src/engine/scene/world.cpp`.
```c
Vec3 node_forward(const Node *n) { return quat_rotate(node_world(n).rot, kForward); }
```

#### `Trigger::UpdateTriggers` (iPad 0x26ea80) and `Trigger::Update` (iPad 0x26e7e0)
Every frame, each enabled trigger box tests the selectable agents of its scene, or only the one
its "Trigger Target Name" names, against its box. Camera triggers name Guybrush, which is why
trigger boxes never test each other on the ship. Port: `src/engine/scene/triggers.cpp`.
```c
void update_triggers(void) {
    for (Trigger *t = triggers; t; t = t->next) {
        if (!t->enabled) continue;
        if (t->target_name[0]) trigger_process_agent(t, find_agent(t->target_name));
        else for (Agent *a = selectables_of(t->scene); a; a = a->next_selectable)
                 if (a != t->agent) trigger_process_agent(t, a);
    }
}
```

#### `Trigger::ProcessAgent` (iPad 0x26e5cc) and `IsOverlapping` (iPad 0x117818)
An agent is inside when it is visible and its box (in its own frame) overlaps the trigger's box
(two turned boxes). Entering or leaving calls OnEnterExit. A hidden agent counts as outside.
Port: `src/engine/scene/triggers.cpp`.
```c
void trigger_process_agent(Trigger *t, Agent *a) {
    if (!a) return;
    bool inside = !a->hidden && boxes_overlap(agent_box(a), trigger_box(t));
    bool was = set_contains(&t->inside, a);
    if (inside != was) { set_toggle(&t->inside, a); trigger_on_enter_exit(t, a, inside); }
}
```

#### `Trigger::OnEnterExit` (iPad 0x26e128)
Calls the trigger's script function "Trigger Entered / Exited Callback": f(agent, trigger) when
the trigger tests every agent, f(trigger) when it has a target name. Without a callback it tries
a function named after the agent. Port: `src/engine/scene/triggers.cpp`.
```c
void trigger_on_enter_exit(Trigger *t, Agent *a, bool entered) {
    const char *fn = props_get_string(t->props, entered ? "Trigger Entered Callback"
                                                         : "Trigger Exited Callback");
    if (fn && *fn) {
        if (t->target_name[0]) call_script(fn, t->agent, NULL);
        else                   call_script(fn, a, t->agent);
    } else {
        call_script_if_exists(concat(a->name, entered ? "Entered" : "Exited"));
    }
}
```

### Chores and controllers

#### `PlaybackController::UpdatePlaybackControllers` and `PlaybackController::Advance` (iPad 0x3376b4)
Every playing controller's clock moves on by the frame time, and a fade in progress moves its
contribution (its strength, 0 to 1) along. Port: `src/engine/scene/world.cpp`.
```c
void controller_advance(Controller *c, float dt) {
    if (!c->playing) return;
    c->time += dt * c->speed;
    if (c->fading) {
        c->fade_t = fminf(1, c->fade_t + dt / c->fade_time);
        float k = c->fade_style == 1 ? ease_curve(c->fade_t) : c->fade_t;
        c->contribution = c->fade_from + (c->fade_to - c->fade_from) * k;
        if (c->fade_t >= 1) { c->fading = false; if (c->stop_at_end) controller_stop(c); }
    }
    if (c->time >= c->length && !c->looping) controller_complete(c);
}
```

#### `PlaybackController::FadeTo` (iPad 0x336d04), `FadeIn` (iPad 0x336f14), `FadeOut` (iPad 0x336dac)
Fades a controller's contribution to a value over a time, in a straight line or eased. FadeIn
goes from 0 to the current value and plays; FadeOut goes to 0 and then stops. Without a time
the change is at once. The port first set the value at once, so music cut instead of fading.
Port: `src/engine/scene/world.cpp`, `script/api_sound.cpp`.
```c
void controller_fade_to(Controller *c, float to, float time, bool pause_at_end) {
    if (time <= 0 || to == c->contribution) { c->contribution = to; if (pause_at_end) c->playing = false; return; }
    c->fade_from = c->contribution; c->fade_to = to;
    c->fade_time = time; c->fade_t = 0; c->fading = true;
}
void controller_fade_out(Controller *c, float time) { controller_fade_to(c, 0, time, false); c->stop_at_end = true; }
void controller_fade_in(Controller *c, float time)  {
    float target = c->contribution; c->contribution = 0;
    controller_fade_to(c, target, time, false); c->playing = true;
}
```

#### `PlaybackController::SetTime` (iPad 0x336fb8) and `SetTimePercent` (iPad 0x3370ec)
Jump a controller to a time: SetTime in seconds, SetTimePercent as a share 0 to 1 of its length.
The port had them the other way round. Port: `src/engine/script/api_chore.cpp`.
```c
void controller_set_time(Controller *c, float seconds) { c->time = seconds; }
void controller_set_time_percent(Controller *c, float t) { c->time = t * c->length; }
```

#### `PlaybackController::SetParent` (iPad, address not noted)
A chore's resources each get a controller under the chore's own. The parent passes down its time
and contribution (each child's contribution is its own times its parent's), not its priority:
raising a chore's priority does not raise its parts, which real-game tests confirmed. Port:
`src/engine/anim/mixer.cpp`, `scene/chore_play.cpp`.
```c
float controller_total_contribution(const Controller *c) {
    float k = c->contribution;
    for (const Controller *p = c->parent; p; p = p->parent) k *= p->contribution;
    return k;                          /* priority is not inherited */
}
```

#### `Chore::CreateInstance` (iPad, address not noted)
Starting a chore builds an instance: per agent of the chore an agent instance, and per resource
its own controller. Each resource type adds what it needs at this point (subtitles and voices for
lines, sounds, animation values). Port: `src/engine/scene/chore_play.cpp` (the chore plan).
```c
ChoreInst *chore_create_instance(Chore *ch, Controller *top) {
    ChoreInst *ci = new_chore_inst(ch, top);
    for (int a = 0; a < ch->agent_count; a++) merge_agent_instance(ci, &ch->agents[a]);
    for (int r = 0; r < ch->resource_count; r++)
        resource_add_to_chore_inst(&ch->resources[r], ci);   /* per resource type */
    return ci;
}
```

#### `Chore::MergeAgentInstance` (iPad, address not noted)
Gives every resource of an agent its own controller, with the resource's own priority and its
length set at once; a nested chore becomes a sub-instance under its resource's controller. This
explained how the original mixes animations by priority. Port: `src/engine/anim/mixer.cpp`.
```c
void merge_agent_instance(ChoreInst *ci, ChoreAgent *ca) {
    for (int i = 0; i < ca->resource_count; i++) {
        ChoreResource *r = &ci->chore->resources[ca->resources[i]];
        Controller *c = new_controller(r->priority);
        controller_set_parent(c, ci->top);
        c->length = r->length;
        if (r->is_chore) chore_create_instance(load_chore(r->name), c);
    }
}
```

#### `ChoreInst::GetRemappedAgentName` (iPad, address not noted)
In a chore, the agent named "default" means "the agent that is playing this chore"; this is how
one glow-ball chore can pulse each ball on its own. Port: `src/engine/scene/chore_play.cpp`.
```c
const char *remapped_agent_name(const ChoreInst *ci, const char *name) {
    if (strcmp(name, "default") == 0 && ci->owner) return ci->owner->name;
    return name;
}
```

#### `ChoreAgentInst::SetAgent` (iPad 0x20bcec)
Binds a chore's agent entry to the live agent. When the chore animates a scene's own agent, the
scene gets a camera layer of its own named after the chore, which the chore's "Active Camera"
keys then fill: that is how cut-scene cameras take over. Port: `src/engine/scene/world.h`,
`scene/chore_play.cpp`.
```c
void chore_agent_set_agent(ChoreAgentInst *cai, Agent *a) {
    cai->agent = a;
    if (a == a->scene->scene_agent)
        cai->camera_layer = scene_create_camera_layer(a->scene, cai->chore_name);
}
```

#### `ChoreAgentInst::PlaybackActivated` (iPad 0x20beac)
When a chore starts playing, an agent with an attachment entry is hung on another agent (or on
one of its bones), keeping its world place or at a given offset; when it stops it is let go
(keeping its world place) unless told to stay. Guybrush rides the ship this way in the opening;
without it he ended the dialog in the wrong place. Port: `src/engine/scene/chore_play.cpp`.
```c
void chore_agent_activated(ChoreAgentInst *cai, bool active) {
    Attachment *at = &cai->def->attachment;
    if (!at->do_attach) return;
    if (active && strcmp(at->attach_to, "nothing") != 0) {
        Node *target = at->attach_to_node[0] ? agent_child_node(find_agent(at->attach_to), at->attach_to_node)
                                             : agent_node(find_agent(at->attach_to));
        node_attach(agent_node(cai->agent), target, at->preserve_world_pos);
        if (!at->preserve_world_pos) agent_node(cai->agent)->local = (Transform){at->quat, at->pos};
    } else if (!active && !at->leave_attached) {
        node_unattach(agent_node(cai->agent), true);
    }
}
```

#### `ChoreAgentInst::PlaybackCompleted` (iPad 0x20d150)
When a chore ends, among other things it removes the camera layer SetAgent made. Port:
`src/engine/scene/chore_play.cpp` (the chore camera list is rebuilt every frame there).
```c
void chore_agent_completed(ChoreAgentInst *cai) {
    if (cai->camera_layer) scene_destroy_camera_layer(cai->agent->scene, cai->camera_layer);
    chore_agent_activated(cai, false);
}
```

#### `KeyframedValue<float>::ComputeValue` (iPad 0x432190) and `KeyframedValue<Transform>::ComputeValue`
Reads a keyed curve at a time. Before the first key, or with one key, the first value. Between
keys the left key's mode decides: 1 holds the value; 2 (on both keys) is a straight line;
otherwise a smooth Catmull-Rom curve through the neighbours (3 uses the next key, 4 keeps the
end flat, else a mirrored point). A rotation is blended and then made unit length again. Port:
`src/engine/anim/keyframed.cpp`.
```c
float keyed_float(const Key *k, int n, float t) {
    if (n == 1 || t <= k[0].time) return k[0].value;
    if (t >= k[n-1].time) return k[n-1].value;
    int i = find_key_before(k, n, t);          /* binary search */
    float u = (t - k[i].time) / (k[i+1].time - k[i].time);
    if (k[i].mode == HOLD) return k[i].value;
    if (k[i].mode == LINEAR && k[i+1].mode == LINEAR) return lerp(k[i].value, k[i+1].value, u);
    float before = neighbour_before(k, n, i), after = neighbour_after(k, n, i + 1);
    return catmull_rom(before, k[i].value, k[i+1].value, after, u);
}
```

#### `AnimationManager::ApplyAnimation` and `Animation::FindAnimatedValue` (iPad, addresses not noted)
ApplyAnimation plays a bare animation (not a chore) on a controller of its own for an agent;
FindAnimatedValue looks a value up by name inside an animation (the walk animator looks for
"relativeNode" this way). Port: `src/engine/render/renderer.cpp`, `scene/walking.cpp`.
```c
Controller *apply_animation(Agent *a, Animation *anim, int priority) {
    Controller *c = new_controller(priority);
    c->length = anim->length;
    register_animation_values(a, anim, c);
    return c;
}
AnimValue *find_animated_value(Animation *anim, Symbol name) {
    for (int i = 0; i < anim->value_count; i++) if (anim->values[i].name == name) return &anim->values[i];
    return NULL;
}
```

### Animation mixing and skeletons

#### `AnimationMixer_ComputeValue` (iPad 0x1f2a54), with `AnimationMixerAccumulater<Transform>`
How several animations on one bone are mixed. The values are taken highest priority first;
values of equal priority are averaged by weight (the group counts as its largest weight); once
about full weight is reached, lower priorities are ignored; then the groups taken are blended
from the lowest up to the highest. A nested chore is mixed on its own first and enters as one
value. Copying this fixed LeChuck's hat in the monkey close-up. Port: `src/engine/anim/mixer.cpp`.
```c
Transform mix_bone(Layer *layers, int n) {           /* sorted, highest priority first */
    Group groups[MAX]; int g = 0; float total = 0;
    for (int i = 0; i < n && total < 0.999f; ) {
        Group *grp = &groups[g++]; grp->value = zero_sum(); grp->weight = 0; float wsum = 0;
        int prio = layers[i].priority;
        for (; i < n && layers[i].priority == prio; i++) {
            accumulate(&grp->value, layers[i].value, layers[i].weight);
            wsum += layers[i].weight;
            grp->weight = fmaxf(grp->weight, layers[i].weight);
        }
        grp->value = normalize_sum(grp->value, wsum);    /* weighted average */
        total += grp->weight;
    }
    Transform out = rest_pose_value();
    for (int k = g - 1; k >= 0; k--)                     /* lowest group first */
        out = blend(out, groups[k].value, groups[k].weight);
    return out;
}
```

#### `ChoreAgentInst::AddAnimatedValue` (iPad 0x20c56c)
Works out once, when a chore starts, how strongly each animation counts on each bone: each
resource names body-part groups it includes (for example the neck up, the face down), and each
bone belongs to groups by some amount; the sum is clamped to 0..1. Port:
`src/engine/anim/mixer.cpp`.
```c
float bone_weight(const ChoreResource *r, const Bone *b) {
    if (r->group_count == 0) return 1.0f;               /* no groups named: fully */
    float w = 0;
    for (int i = 0; i < r->group_count; i++)
        w += r->group_include[i].amount * bone_membership(b, r->group_include[i].group);
    return clampf(w, 0, 1);                              /* 0: not animated by it */
}
```

#### `Skeleton::ComputeRestTransforms` (iPad 0x267a90)
Prepares a skeleton once: each bone's length (the distance to its parent at rest) and a
correction rotation between its rest offset and the offset divided by its "translation scale".
Port: `src/engine/anim/pose.cpp`.
```c
void skeleton_prepare(Skeleton *s) {
    for (int i = 0; i < s->bone_count; i++) {
        Bone *b = &s->bones[i];
        b->length = vec_length(b->local_pos);
        b->correction = quat_between(vec_div(b->local_pos, b->anim_translation_scale), b->local_pos);
    }
}
```

#### `SkeletonInstance::AddAnimatedValue` (iPad 0x26631c) and `SklNodeData::Update` (iPad 0x265f48)
Applying a bone's animated value. Most bones (value flag 0x200) store their movement as a
direction only: it is stretched to the bone's length and turned back by the correction, which
reproduces the rest pose exactly. Others are multiplied by the translation scale. Port:
`src/engine/anim/pose.cpp`.
```c
Vec3 bone_translation(const Bone *b, Vec3 keyed, unsigned value_flags) {
    if (value_flags & 0x200)
        return quat_rotate(b->correction, vec_scale(vec_normalize(keyed), b->length));
    return vec_mul(keyed, b->anim_translation_scale);
}
```

#### `SkeletonInstance::GetAddAdditionalNode` (iPad, address not noted)
Adds a named extra node to a character's skeleton (the "LookHere" point, a look-at's private
node). Behaviour not written down beyond that; the port keeps such nodes per agent. Port:
`src/engine/scene/chore_play.cpp`, `anim/lookat.cpp`.
```c
Node *skeleton_add_node(SkeletonInstance *si, Symbol name, Node *parent, Transform local) {
    Node *n = find_extra_node(si, name);
    if (!n) n = new_extra_node(si, name);
    n->parent = parent; n->local = local;
    return n;
}
```

#### `Procedural_LookAt::SetupLookAtNode` (iPad 0x1f7c88)
Head turns: a private node is put between the head and its parent bone, at the parent's origin
(the neck), with no rotation of its own. Measuring the target from the neck, not from the head,
fixed LeChuck looking down too far at the monkey. Port: `src/engine/anim/lookat.cpp`.
```c
void setup_look_at_node(SkeletonInstance *si, Bone *head) {
    Node *pivot = skeleton_add_node(si, private_name(head), head->parent, identity_transform());
    head->parent = pivot;              /* the head keeps its own offset below it */
}
```

#### `Procedural_LookAt::GetLookAtQuat` (iPad 0x1f83b8)
Turns the private node towards the target: a left / right angle and an up / down angle, measured
in the node's frame and each clamped to the resource's limits (in chapter 1: 30 degrees each
side, 35 up, 20 down). The port turns the head after the mix by the resource's weight. Port:
`src/engine/anim/lookat.cpp`.
```c
Quat look_at_rotation(Transform pivot_world, Vec3 target, const Limits *lim) {
    Vec3 d = quat_unrotate(pivot_world.rot, vec_sub(target, pivot_world.trans));
    float yaw   = clampf(atan2f(d.x, d.z), -lim->right, lim->left);
    float pitch = clampf(-atan2f(d.y, hypotf(d.x, d.z)), -lim->up, lim->down);
    return quat_mul(quat_axis_angle(kUp, yaw), quat_axis_angle((Vec3){1,0,0}, pitch));
}
```

#### `CompressedTransformKeys::Initialize` (iPad 0x1fda08), `ReadBlock` (0x1fd870), `ComputeValue` (0x1fdd88), `DecompressSample` (0x1fd7c0)
Most bone animation is stored as packed bits. A header gives the key count, the bit widths of
the rotation (x, y, z, w) and position (x, y, z) parts, a bound and the block layout. Each key is
a small change added to the one before (in some blocks a change of the change); the rotation is
made unit length after every key. Start: no rotation, no movement. All 78,004 such values of
chapter 1 decode with every bit used. Port: `src/engine/anim/compressed_keys.cpp`.
```c
void decode_transform_keys(BitReader *br, Transform *out, int *count) {
    Header h = read_header(br);        /* count, 7 widths, bound, blocks, modes */
    Transform cur = identity_transform(); Transform step = zero_transform();
    for (int k = 0; k < h.count; k++) {
        Transform d = read_sample(br, &h, k);           /* 7 numbers in [-b, b] */
        if (h.second_order) { step = add(step, d); d = step; }
        cur = add(cur, d);
        cur.rot = quat_normalize(cur.rot);
        out[k] = cur;
    }
    *count = h.count;
}
```

#### `CompressedQuaternionKeys2::DecompressSample` (iPad 0x1fc1bc) and `CompressedVector3Keys2` (Initialize 0x1fee2c, ReadBlock 0x1fefa4, ComputeValue 0x1ff2ec, DecompressSample 0x1fed48)
The same packed scheme for a rotation alone or a 3-number value alone (chapter 1 uses the
3-number kind for scale tracks; none of the rotation-only kind). A vector starts at (0, 0, 0) and
is not normalised. Port: `src/engine/anim/compressed_keys.cpp`.
```c
float sample_to_float(uint32_t v, int bits, float bound) {
    if (bits == 0) return 0;
    uint32_t mask = (1u << bits) - 1;
    return (float)v / mask * 2 * bound - bound;          /* signed: [-b, b] */
}
```

#### `CompressedTimeKeys::Initialize` (iPad 0x1fd398), `Advance` (0x1fd3dc), `DecompressSample` (0x1fd338)
The key times, packed the same way in one dimension: they start at -1/30 s with a step of
1/30 s, and the stored samples change the step. Port: `src/engine/anim/compressed_keys.cpp`.
```c
void decode_times(BitReader *br, float *times, int n) {
    Header h = read_time_header(br);
    float t = -1.0f / 30, step = 1.0f / 30;
    for (int k = 0; k < n; k++) {
        step += unsigned_sample(br, &h, k);
        t += step;
        times[k] = t;
    }
}
```

#### `DecompressBounds` (iPad 0x1f71d0)
Turns a packed bound code into a number: the highest code means the table's maximum, 0 means 0,
anything else is scaled between them. The maxima come from fixed tables in the program. Port:
`src/engine/anim/compressed_keys.cpp`.
```c
float decompress_bound(uint32_t code, int bits, float max) {
    uint32_t mask = (1u << bits) - 1;
    if (code == mask) return max;
    if (code == 0) return 0;
    return code * max / mask;
}
```

#### `Transform::operator+=` (iPad 0x1fe500)
Adds a stored change to a transform while decoding keys: each of the seven numbers is added.
Port: `src/engine/anim/compressed_keys.cpp`.
```c
Transform add(Transform a, Transform d) {
    a.rot.x += d.rot.x; a.rot.y += d.rot.y; a.rot.z += d.rot.z; a.rot.w += d.rot.w;
    a.trans = vec_add(a.trans, d.trans);
    return a;
}
```

#### `CompressedPhonemeKeys` (Initialize 0x1fb8f8, ReadBlock 0x1fbb28, ComputeValue 0x1fbc34, DecompressSample 0x1fb7b0), with the phoneme names `smDefaultPhonemes` (0x5f4724, made by start-up code 0x1b2dc)
Mouth shapes for speech. Each key is stored whole (not as a change): which mouth shape (one of
13: AA EE I O U MM FV TH LL NN SH Default Neutral), fade-in, hold, fade-out and strength. The
current key is the one whose time has come. Port: `src/engine/anim/compressed_keys.cpp`.
```c
typedef struct { int phoneme; float fade_in, hold, fade_out, strength, time; } PhonemeKey;
const PhonemeKey *phoneme_at(const PhonemeKey *k, int n, float t) {
    const PhonemeKey *cur = NULL;
    for (int i = 0; i < n && k[i].time <= t; i++) cur = &k[i];
    return cur;
}
```

#### `Style::StyleIdleChanged` (iPad 0x26ab88), with `ProcessIdleVal`, `StyleGuide::FindPaletteClass`, `ActingPaletteClass::AgentTransitionPaletteClass`
Moods. When a chore sets an agent's "Style Idle" (Angry, Worried ...), the agent's style guide
finds that mood (by name or another name for it) and the agent's idle moves to the mood's default
idle: the old one fades out, a transition plays if any, the new one loops. The mood idles also
switch the mouth-shape table. Port: `src/engine/scene/style.cpp`.
```c
void style_idle_changed(Agent *a, const char *mood) {
    if (!style_idles_on(a)) return;
    PaletteClass *pc = style_guide_find_class(agent_style_guide(a), mood);
    if (!pc) return;
    Chore *idle = pc->default_group->idle;
    fade_out_and_stop(a->style_idle, 0.5f);
    if (pc->transition) play_once(a, pc->transition);
    a->style_idle = play_looping(a, idle, 0.5f);
}
```

#### `Style::AddAnimatedValue` / `Style::RemoveAnimation` (iPad 0x26b35c / 0x26bde0)
Moods are only processed while "style idles" are on. The default switch is off and no script
sets it; instead, while a playing animation carries style values for an agent, these turn it on
for that agent. Port: `src/engine/scene/style.cpp`.
```c
bool style_idles_on(Agent *a) {
    return props_get_bool(a->props, "Style Idles On") || a->style_animation_count > 0;
}
void style_add_animation(Agent *a)    { a->style_animation_count++; }
void style_remove_animation(Agent *a) { a->style_animation_count--; }
```

### Walking and paths

#### `WalkBoxes::FindPath` (iPad 0x314170)
Path finding over the walkable triangles: an A* search that crosses from triangle to triangle
through "gate points" on the shared edges; if the goal cannot be reached it goes to the
reachable triangle nearest the goal. The path is then straight lines start, gates, goal. Port:
`src/engine/scene/walkboxes.cpp`.
```c
bool find_path(WalkBoxes *w, Vec3 start, Vec3 goal, float radius, Path *out) {
    int from = triangle_containing(w, start), to = triangle_containing(w, goal);
    OpenList open = {0};
    push(&open, from, 0, vec_dist(start, goal), start);
    while (!empty(&open)) {
        Node n = pop_lowest_g_plus_h(&open);
        if (n.tri == to) return build_path(&n, goal, out);
        for (int e = 0; e < 3; e++) {
            int next = w->tris[n.tri].edge[e].neighbour;
            if (next < 0 || tri_disabled(w, next) || visited(w, next)) continue;
            Vec3 gate = gate_point(w, n.tri, e, n.pos, goal, radius);
            push(&open, next, n.g + vec_dist(n.pos, gate), vec_dist(gate, goal), gate);
        }
    }
    return path_to_nearest_reached(w, goal, out);
}
```

#### `WalkBoxes::GetPointOnTri` (iPad 0x3132a8)
Is a point on a triangle? The point is moved onto the triangle's plane; the triangle's corners
are pulled inward by the walker's radius; the point is inside unless it is outside one edge by
more than a tiny margin. Otherwise the nearest point on the edges is given. Port:
`src/engine/scene/walkboxes.cpp`.
```c
bool point_on_tri(const Tri *t, Vec3 p, float radius, Vec3 *out) {
    Vec3 c[3]; shrink_corners(t, radius, c);
    Vec3 q = project_onto_plane(p, t->normal, c[0]);
    for (int e = 0; e < 3; e++) {
        Vec3 edge = vec_sub(c[(e+1)%3], c[e]);
        if (vec_dot(vec_cross(edge, vec_sub(q, c[e])), t->normal) < -1e-5f) {
            if (out) *out = nearest_point_on_edges(c, q);
            return false;
        }
    }
    if (out) *out = q;
    return true;
}
```

#### `WalkBoxes::GetGatePoint` (iPad 0x313a98)
Where a path crosses an edge: the edge is shortened by the radius at both ends, and the gate is
the point on it nearest the straight line from the current point to the goal. Port:
`src/engine/scene/walkboxes.cpp`.
```c
Vec3 gate_point(Vec3 a, Vec3 b, Vec3 from, Vec3 goal, float radius) {
    Vec3 dir = vec_normalize(vec_sub(b, a));
    Vec3 a2 = vec_add(a, vec_scale(dir, radius)), b2 = vec_sub(b, vec_scale(dir, radius));
    return seg_seg_nearest_on_first(a2, b2, from, goal);   /* SegSegNearestPoints */
}
```

#### `WalkBoxes::GetTriangleContainingPoint`, `GetPointOnWalkBoxes`, `SearchElement::Compare` (iPad, addresses not noted)
Finding the triangle a point is on, moving a point that is off the walkable area onto it (the
nearest point), and the order of the A* search (taken as distance so far plus distance left). A
bug in the port's nearest-point search (the result overwrote the point being measured from) sent
Guybrush the wrong way when a goal was off the deck. Port: `src/engine/scene/walkboxes.cpp`.
```c
Vec3 point_on_walkboxes(WalkBoxes *w, Vec3 p) {
    Vec3 best = p, q; float best_d = INFINITY;
    for (int i = 0; i < w->tri_count; i++) {
        if (tri_disabled(w, i)) continue;
        if (point_on_tri(&w->tris[i], p, 0, &q)) return q;
        float d = vec_dist(p, q);                /* p itself is never changed */
        if (d < best_d) { best_d = d; best = q; }
    }
    return best;
}
```

#### `PathMover::PathToPos` (iPad 0xc4dd0)
Behind the scripts' PathAgentTo: makes a path to a position and a controller that ends on
arrival. It asks for the path with radius **0**: the "Walk Radius" setting is not a
path-finding radius at all. Using it there had made every path fail after the opening dialog.
Port: `src/engine/scene/walking.cpp`.
```c
Controller *path_to_pos(Agent *a, Vec3 goal) {
    PathTo *pt = agent_path_to(a);
    if (pt && !pt->enabled) return NULL;              /* "Enable Pathing" off */
    Path p;
    if (!find_path(agent_walkboxes(a), agent_world_pos(a), goal, 0.0f, &p)) return NULL;
    return start_path_mover(a, &p);                    /* ends on arrival */
}
```

#### `PathMover::PeriodicCall` (iPad 0xc4aa8)
Each frame, moves the walker along its path at the walk animation's speed and stops on arrival.
Port: `src/engine/scene/walking.cpp` (`advance_walkers`).
```c
void path_mover_update(PathMover *m, float dt) {
    m->distance += agent_walk_speed(m->agent) * dt;
    if (m->distance >= m->path.length) { place_agent(m->agent, m->path.end); controller_complete(m->ctl); return; }
    path_mover_compute_pos_and_quat(m, dt);
}
```

#### `PathMover::ComputeCurrentPosAndQuat` (iPad 0xc43e4), with `Quaternion::Slerp`
Places the walker on the path and turns it towards where the path goes (the point 0.01 m ahead),
not at once but a share each frame: min(1, "Turn Dampen" x frame time), 12.5 by default. The port
had turned walkers at once at every corner. Port: `src/engine/scene/walking.cpp`.
```c
void path_mover_compute_pos_and_quat(PathMover *m, float dt) {
    Vec3 here = path_point_at(&m->path, m->distance);
    Vec3 ahead = path_point_at(&m->path, m->distance + 0.01f);
    Quat want = quat_facing(vec_sub(ahead, here));
    float k = fminf(1.0f, agent_turn_dampen(m->agent) * dt);   /* 12.5 by default */
    set_agent_pos(m->agent, here);
    set_agent_rot(m->agent, quat_slerp(agent_rot(m->agent), want, k));
}
```

#### `PathTo::OnSetupAgent` (iPad 0xe1de0), `PathTo::SetAgent` (iPad 0xe1c74), `PathTo::SetRadius` (iPad 0xe1fc4)
Agents with the path-to module get a small record filled from their properties: "Enable
Pathing", "Distance Traveled", "Max Path Length", "Walk Radius", "Use Direction". Only the
"use position" query reads the radius: where to stand to use a thing is the thing's position plus
its use direction, scaled to both radii. Port: `src/engine/scene/walking.cpp`,
`script/api_walk.cpp`.
```c
Vec3 use_position(Agent *user, Agent *target) {
    PathTo *pt = agent_path_to(target);
    Vec3 dir = pt ? quat_rotate(agent_world_rot(target), pt->use_direction)
                  : node_forward(agent_node(target));
    float r = path_radius(user) + path_radius(target);   /* 0 without PathTo data */
    return vec_add(agent_world_pos(target), vec_with_length(dir, r));
}
```

#### `WalkAnimator::OnSetupAgent` (iPad 0x2754ac), `WalkAnimator::SetAgent` (iPad 0x274a40), `SetShadow` (iPad 0x271920), `SetEyeLookAt` (iPad 0x271e54)
Characters get a walk animator. Setting it up also makes two helper agents if they do not exist
yet: `<name>_shadow` (from "Shadow Properties", at the shadow offset) and `obj_lookAt<name>`
(from "Eye Look-At Properties"), both attached to the character. These were the 15 agents the
PC game had and the port lacked. Port: `src/engine/scene/world.cpp`.
```c
void walk_animator_set_agent(Agent *a) {
    const char *n = a->name;
    if (!agent_exists(cat(n, "_shadow")))
        attach_new(a, cat(n, "_shadow"), props_get_props(a->props, "Shadow Properties"),
                   props_get_vec3(a->props, "Shadow Offset"));
    if (!agent_exists(cat("obj_lookAt", n)))
        attach_new(a, cat("obj_lookAt", n), props_get_props(a->props, "Eye Look-At Properties"),
                   props_get_vec3(a->props, "Eye Look-At Position"));
}
```

#### `WalkAnimator::Update` (iPad 0x270d5c)
The walk cycle's clock. When the character moves (its movement in its own frame, more than a
tiny amount per second), the forward walk fades in and its time runs at the speed of movement
over the walk animation's stride speed (at least the min clamp if set); standing still it fades
out and rewinds. The original measures movement against the place it kept from the last frame,
in that frame. Port: `src/engine/scene/footsteps.cpp`.
```c
void walk_animator_update(WalkAnimator *w, float dt) {
    Vec3 v = vec_scale(local_displacement_since_last_frame(w), 1.0f / dt);
    if (vec_length(v) > 1e-4f) {
        w->forward->contribution = fminf(1, w->forward->contribution + dt / w->fade_in_time);
        float rate = v.z / w->stride_speed;
        if (w->use_min_clamp) rate = fmaxf(rate, w->min_clamp);
        w->forward->time += dt * w->scale * rate;
    } else {
        w->forward->contribution = fmaxf(0, w->forward->contribution - dt / w->fade_out_time);
        if (w->forward->contribution == 0) w->forward->time = 0;
    }
    remember_position(w);
}
```

#### `WalkAnimator::GetCurrentWalkVelocity` (iPad 0x270c64)
The walk speed: the forward walk animation's "relativeNode" value (in chapter 1 a fixed movement
such as 1.6 m/s forward) times "Walk Speed Scale". For a walk chore, its first animation that has
one. Port: `src/engine/scene/walking.cpp`.
```c
float walk_velocity(WalkAnimator *w) {
    AnimValue *rel = find_animated_value(w->forward_anim, sym("relativeNode"));
    if (!rel) return 0;
    return value_transform(rel, 0).trans.z * props_get_float(w->agent->props, "Walk Speed Scale");
}
```

#### `WalkAnimator::SetForwardAnimation` (iPad 0x274228)
Sets the walk (or run) animation. A bare animation, not a chore, is played on a controller of
its own above the idle; the port had put it under the idle, so Guybrush's legs stood still while
he ran. Port: `src/engine/scene/walking.cpp`, `render/renderer.cpp`.
```c
void set_forward_animation(WalkAnimator *w, const char *name) {
    if (is_chore(name)) w->forward = play_chore_for(w->agent, name);
    else                w->forward = apply_animation(w->agent, load_anim(name), w->idle_priority + 1);
    w->stride_speed = walk_velocity(w);
}
```

#### `WalkAnimator::SetIdleAnimation` (iPad 0x27333c)
Starts a new idle: its controller plays at a random speed within the agent's "Idle Scale Range"
(1 when both ends are equal), and starts at a random point of the idle. Real-game measurements
matched (0.85 to 1.15 for most characters); this is why idles never look the same twice. Port:
`src/engine/scene/chore_play.cpp`.
```c
void set_idle_animation(WalkAnimator *w, Chore *idle) {
    Range r = props_get_range(w->agent->props, "Idle Scale Range");
    Controller *c = play_looping(w->agent, idle, IDLE_PRIORITY);
    c->speed = r.min + (r.max - r.min) * rand() / (float)RAND_MAX;
    c->time  = idle->length * rand() / (float)RAND_MAX;
    w->idle = c;
}
```

#### `WalkAnimator::SetHidden` (iPad 0x27152c)
Hiding a character stops its idle's controller and hides its shadow; showing it shows the shadow
and plays the idle again from the start (so each glow ball shown one by one pulses in its own
phase). Port: `src/engine/scene/node.cpp`, `scene/chore_play.cpp`.
```c
void walk_animator_set_hidden(WalkAnimator *w, bool hide) {
    Agent *shadow = find_agent(cat(w->agent->name, "_shadow"));
    if (shadow) agent_set_hidden(shadow, hide);
    if (hide) controller_stop(w->idle);
    else      { w->idle->time = 0; controller_play(w->idle); }
}
```

#### `WalkAnimator::SetLookAtNodePosition` (iPad 0x27171c)
Adds the character's "LookHere" point to its skeleton at "Look-at Target Node Position" (1.5 m
up for Guybrush), attached to the agent's own node. Cameras and look-ats aim at it; the port
had aimed at his feet. Port: `src/engine/scene/chore_play.cpp`.
```c
void set_look_at_node_position(WalkAnimator *w) {
    Symbol name = sym(props_get_string(w->agent->props, "Look-at Target Node Name"));
    Vec3 pos = props_get_vec3(w->agent->props, "Look-at Target Node Position");
    skeleton_add_node(agent_skeleton(w->agent), name, agent_node(w->agent),
                      (Transform){quat_identity(), pos});
}
```

#### `FootStepMonitor::Update` (iPad 0x9edec)
One per foot ("Footsteps - Foot Nodes", the heels). With "Use Walk Animator" it only listens
while the walk is nearly full on (contribution 0.9 or more). The heel's height below "Min Height"
(0.05) is a step, once; above "Max Height" (0.075) it is ready for the next. Port:
`src/engine/scene/footsteps.cpp`.
```c
bool foot_update(Foot *f, Agent *a, float walk_contribution) {
    if (f->use_walk_animator && walk_contribution < 0.9f) return false;
    float h = node_height_in_agent_frame(a, f->node);
    if (h < f->min_height && f->ready) { f->ready = false; return true; }   /* a step */
    if (h > f->max_height) f->ready = true;
    return false;
}
```

#### `FootSteps::PeriodicCall` (iPad 0x9fea8), `PlayFootStepSound` (iPad 0x9fa30), `Shuffle` (iPad 0x9ed74), `SetFootStepVolumeAdjust` (iPad 0xa069c)
Any step this frame plays one sound: the next of "Footsteps - Sound files" **in order** (the
shuffle only refills 0..n-1, it does not mix them in this build), on a controller of the sound's
length, at "Footsteps - Volume Adjust" (0.5 for characters). Port: `src/engine/scene/footsteps.cpp`.
```c
void footsteps_update(FootSteps *fs) {
    bool step = false;
    for (int i = 0; i < fs->foot_count; i++) step |= foot_update(&fs->feet[i], fs->agent, fs->walk_contribution);
    if (!step) return;
    if (fs->next >= fs->order_count) refill_in_order(fs);   /* 0, 1, 2 ... */
    const char *snd = fs->sounds[fs->order[fs->next++]];
    Controller *c = play_sound(snd, fs->agent->scene);
    c->contribution = fs->volume_adjust;
}
```

### Cameras

#### `Camera::OnSetupAgent` (iPad 0x8d2a8), with `Camera::SetAgent`
Agents with the camera module get a camera: field of view, near and far clip planes; "Camera
Push" puts it on its scene's camera list. Port: `src/engine/scene/world.h`, `scene/node.cpp`.
```c
void camera_setup(Agent *a) {
    Camera *c = agent_add_camera(a);
    c->fov  = props_get_float(a->props, "Field of View");
    c->near = props_get_float(a->props, "Clip Plane - Near");
    c->far  = props_get_float(a->props, "Clip Plane - Far");
    if (props_get_bool(a->props, "Camera Push")) camera_push(a->scene, c);
}
```

#### `GetAdjustedFOV` (iPad 0x89dc4)
The "Field of View" setting is in degrees for a 4:3 picture: the vertical angle is that divided by
4/3, the horizontal angle is the vertical one times the screen's width over height. Port:
`src/engine/scene/node.cpp`.
```c
void adjusted_fov(float fov_deg, float w, float h, float *hfov, float *vfov) {
    *vfov = fov_deg / (4.0f / 3.0f) * PI / 180;
    *hfov = *vfov * w / h;
}
```

#### `Camera::WorldPosToViewportPos` (iPad 0x8a900)
Where a world point shows on screen: the point in the camera's frame (z forward), divided by its
depth, gives x and y from 0 to 1, and the depth. Port: `src/engine/scene/world.cpp`
(`world_to_viewport`).
```c
Vec3 world_to_viewport(const Camera *c, Vec3 p, float w, float h) {
    Vec3 q = quat_unrotate(c->world.rot, vec_sub(p, c->world.trans));
    float f = (h / 2) / tanf(c->vfov / 2);
    return (Vec3){ (w/2 - f*q.x/q.z) / w, (h/2 - f*q.y/q.z) / h, q.z };
}
```

#### `Camera::ScreenPosToViewportPos` (iPad 0x8b338) and `LuaHelperFunc_GetWorldPosFromScreenPos` (iPad 0x341e00)
The reverse: the world point under a screen position at a given depth in front of the camera.
The interface pins its elements to screen positions with it; until it was ported the tutorial
hint sat off screen. Port: `src/engine/script/api_input.cpp`.
```c
Vec3 screen_to_world(const Camera *c, float sx, float sy, float depth, float w, float h) {
    float f = (h / 2) / tanf(c->vfov / 2);
    Vec3 q = { (w/2 - sx*w) * depth / f, (h/2 - sy*h) * depth / f, depth };
    return vec_add(quat_rotate(c->world.rot, q), c->world.trans);
}
```

#### `Camera::ViewportPosToDirVector` (iPad, address not noted)
The direction of the ray from the camera through a screen point, used for picking. Port:
`src/engine/scene/selection.cpp`.
```c
Vec3 viewport_dir(const Camera *c, float sx, float sy, float w, float h) {
    float f = (h / 2) / tanf(c->vfov / 2);
    Vec3 q = { (w/2 - sx*w) / f, (h/2 - sy*h) / f, 1 };
    return quat_rotate(c->world.rot, vec_normalize(q));
}
```

#### `Camera::GetPixelScale` (iPad 0x8c5ec)
How big one screen unit is at a point's depth: tan(horizontal fov / 2) x depth x 0.2. The UI
scripts size selection markers with it. Port: `src/engine/script/api_input.cpp`.
```c
float pixel_scale(const Camera *c, Vec3 world_point) {
    float z = quat_unrotate(c->world.rot, vec_sub(world_point, c->world.trans)).z;
    return tanf(c->hfov / 2) * z * 0.2f;
}
```

#### `Camera::Visible(BoundingBox, Transform)` (iPad, address not noted)
Whether any part of a box is inside the camera's view. The port uses a cautious six-plane test
in its place. Port: `src/engine/scene/world.h`, `render/renderer.cpp`.
```c
bool camera_sees_box(const Camera *c, Box b, Transform where) {
    Plane planes[6]; frustum_planes(c, planes);
    for (int i = 0; i < 6; i++)
        if (box_fully_behind(planes[i], b, where)) return false;
    return true;
}
```

#### `Scene::GetViewCamera` (iPad 0x3247dc) and `Agent::GetViewCamera` (iPad, address not noted)
The camera a scene is seen through: the front of its camera layer's list. An agent's view camera
is its scene's. Port: `src/engine/scene/world.h` (`view_camera`).
```c
Camera *scene_view_camera(Scene *s) {
    CameraLayer *top = s->layers;              /* newest layer first */
    return top && top->cameras ? top->cameras[0] : NULL;
}
Camera *agent_view_camera(Agent *a) { return scene_view_camera(a->scene); }
```

#### `CameraLayer::PushCamera` / `PopCamera` / `SetCamera` (iPad, addresses not noted)
Put a camera on the front of a layer's list, take it off, or replace the front one. Each change
calls the scene's camera-change callbacks. Port: `src/engine/script/api_node.cpp`,
`scene/world.cpp`.
```c
void camera_push(Scene *s, Camera *c) {
    list_remove(&s->layers->cameras, c);
    list_push_front(&s->layers->cameras, c);
    scene_camera_changed(s);
}
```

#### `Scene::CreateCameraLayer` (iPad 0x324d58) and `Scene::DestroyCameraLayer` (iPad 0x32561c)
A chore that animates a scene's own agent gets a camera layer of its own, named after the chore,
on top of the scene's; the chore's "Active Camera" keys put cameras on it. Destroyed when the
chore ends. Missing this, the opening dialog showed open sea instead of its cut-scene shots.
Port: `src/engine/scene/chore_play.cpp` (`Scene::chore_cameras`, rebuilt every frame).
```c
CameraLayer *scene_create_camera_layer(Scene *s, const char *name) {
    CameraLayer *l = new_layer(name);
    list_push_front(&s->layers, l);
    scene_camera_changed(s);
    return l;
}
```

#### `Scene::DoCameraChangeCallback` (iPad 0x324954)
After any camera change, each script function registered for it is called with the view
camera's agent name, directly (not as a thread). The port had only remembered the
registrations. Port: `src/engine/script/api_propcb.cpp`.
```c
void scene_camera_changed(Scene *s) {
    Camera *c = scene_view_camera(s);
    for (int i = 0; i < s->camera_callback_count; i++)
        call_global_now(s->camera_callbacks[i], c ? c->agent->name : "");
}
```

#### `NavCam::UpdateNavCams` (iPad 0x413068) and `NavCam::PeriodicCall` (iPad 0x412bd4)
Navigation cameras follow a character along a track (a chore). Each frame every nav camera
updates when it is its scene's view camera, **or** when "NavCam - Always Active" is set;
otherwise its controller stops (and restarts fresh later with "Reset On Activate"). The ship's
cameras hang from always-active nav cams; updating only view cameras left Guybrush off screen.
Port: `src/engine/scene/chore_play.cpp` (`update_navcams`).
```c
void update_nav_cams(void) {
    for (NavCam *n = nav_cams; n; n = n->next) {
        if (scene_view_camera(n->agent->scene) == agent_camera(n->agent) || n->always_active)
            nav_cam_update(n);
        else {
            controller_stop(n->ctl);
            if (n->reset_on_activate) n->needs_reset = true;
        }
    }
}
```

#### `NavCam::SetAlwaysActive` (iPad 0x4154c0)
Stores the "NavCam - Always Active" setting (see above). Port: `src/engine/scene/chore_play.cpp`.
```c
void nav_cam_set_always_active(NavCam *n, bool on) { n->always_active = on; }
```

#### `NavCam::Update` (iPad 0x41189c)
Moves a nav camera. Mode 1 stops; modes 2, 3, 7, 8 hold the camera at its animation time; modes
4, 5, 6 follow the target's best track time (6 at once; 4 and 5 move when the target nears the
screen edge, easing the camera's position by frame time x "NavCam - Dampen" with
AnimBlendAccumulate; the port eases the track time instead, and both settle in the same place). The
target is the target agent's named child node ("LookHere") plus an offset in that node's frame.
Port: `src/engine/scene/chore_play.cpp`.
```c
void nav_cam_update(NavCam *n) {
    if (n->mode == 1) { controller_stop(n->ctl); return; }
    if (n->mode == 4 || n->mode == 5 || n->mode == 6) {
        Transform node = node_world(agent_child_node(n->target, n->target_node));
        Vec3 aim = transform_point(node, n->target_offset);
        float t = nav_cam_track_time(n, aim);
        n->ctl->time = n->mode == 6 ? t : ease_towards(n->ctl->time, t, n->dampen);
    }
}
```

#### `NavCam::GetTrackTime` (iPad 0x411594)
Finds the time along the camera's track at which the target is nearest the middle of the view
(distance from the view axis; behind the camera costs a huge penalty), preferring times when the
camera sees it. Searched in steps of 0.1, then ten times finer around the best, down to 0.0001.
Port: `src/engine/scene/chore_play.cpp`.
```c
float nav_cam_track_time(NavCam *n, Vec3 aim) {
    float best = 0, step = 0.1f, lo = 0, hi = n->track_length;
    while (step > 1e-4f) {
        float best_cost = INFINITY;
        for (float t = lo; t <= hi; t += step) {
            Vec3 q = point_in_camera_at(n, t, aim);
            float cost = hypotf(q.x, q.y) + (q.z < 0 ? 1e6f : 0) + (camera_sees_at(n, t, aim) ? 0 : NOT_SEEN_COST); /* weight not written down */
            if (cost < best_cost) { best_cost = cost; best = t; }
        }
        lo = fmaxf(0, best - step); hi = fminf(n->track_length, best + step); step /= 10;
    }
    return best;
}
```

### Dialogs and text

How the dialog system is built: a **dialog** has **branches** (each a set of choices); a branch
has **items**; an item has **exchanges** (one spoken moment, usually a chore with lines); a
**solo item** is an item run on its own (most of the ship's chatter and the "use X on Y"
reactions). A running dialog or solo item is an **instance** with an id.

#### `DialogManager::RunDialog` (iPad 0x2a3268)
A script's DialogRun only queues the dialog or solo item and returns its id at once; it starts at
the next frame's PeriodicCall. Gives -1 if the name is neither (or both). Port:
`src/engine/dialog/dialog_manager.cpp`.
```c
int dialog_run(DialogResource *res, const char *name, const char *branch) {
    bool is_dialog = resource_get_dialog(res, name) != NULL;
    bool is_item   = resource_get_solo_item(res, name, false) != NULL;
    if (is_dialog == is_item) return -1;
    int id = next_instance_id();
    queue_instance(id, res, name, branch, is_dialog);
    return id;
}
```

#### `DialogManager::PeriodicCall` (iPad 0x2a41f8)
Once a frame: updates the running instances, retires finished ones (calling the dialog-end
callback when the item was spoken), and starts the queued ones (the begin callback; a dialog
first, then solo items). Only one dialog with branches runs at a time; any number of solo items.
Port: `src/engine/dialog/dialog_manager.cpp` (`periodic`).
```c
void dialog_manager_update(void) {
    for (Instance *in = running; in; in = in->next) instance_update(in);
    retire_finished_instances();            /* end callbacks */
    for (Instance *q = take_queue(); q; q = q->next) execute_periodic(q);
}
```

#### `DialogManager::ExecutePeriodic` (iPad 0x2a2974)
Starts one queued instance: the begin callback, then RunDialog or RunSoloItem on it. Port:
`src/engine/dialog/dialog_manager.cpp`.
```c
void execute_periodic(Instance *in) {
    call_dialog_callbacks(BEGIN, in->id);
    if (in->is_dialog) { if (current_dialog_id < 0) instance_run_dialog(in); else requeue(in); }
    else instance_run_solo_item(in);
    add_running(in);
}
```

#### `GenerateNextInstanceID` (iPad 0x2a2c88), `GetDialogInstance` (iPad 0x20a38), `IsInstanceActive` (iPad 0x2a218c)
The next id no instance uses; finding an instance by id (running or queued); whether any dialog
is running. Port: `src/engine/dialog/dialog_manager.cpp`.
```c
int next_instance_id(void) { int id = last_id + 1; while (find_instance(id)) id++; return last_id = id; }
Instance *find_instance(int id) { return find_in(running, id) ? find_in(running, id) : find_in(queued, id); }
bool dialog_active(void) { return running != NULL; }
```

#### `DialogManager::StopDialog` (iPad 0x2a3084) and `StopAll` (iPad 0x2a3a6c)
End one instance (or all) at once, with the usual exit steps. Port:
`src/engine/dialog/dialog_manager.cpp`.
```c
bool dialog_stop(int id) {
    Instance *in = find_instance(id);
    if (!in) return false;
    instance_exit(in);
    remove_instance(in);
    return true;
}
void dialog_stop_all(void) { while (running) dialog_stop(running->id); clear_queue(); }
```

#### `DialogManager::ClearAllDlgState` (iPad 0x2a21dc)
Forgets every item's state (which exchanges were played, which items were hidden). Port:
`src/engine/dialog/dialog_manager.h` (`clear_state`).
```c
void dialog_clear_all_state(void) { map_clear(&item_states); }
```

#### `DialogInstance::RunDialog` (iPad 0x295534) and `DialogInstance::RunSoloItem` (iPad 0x2957e0)
Start the instance: a dialog runs its starting branch; a solo item runs the first **visible**
item of that name. The difference matters: the opening scene's file has four items with the
same chatter name, told apart only by their rules. Port: `src/engine/dialog/dialog_manager.cpp`.
```c
void instance_run_dialog(Instance *in) { dialog_dialog_run(insert_dialog_instance(in, in->branch)); }
void instance_run_solo_item(Instance *in) {
    DialogItem *it = resource_get_solo_item(in->res, in->name, true);   /* first visible */
    if (it) item_run(in, it); else in->finished = true;
}
```

#### `DialogInstance::PeriodicUpdate` (iPad 0x29443c)
Once a frame for one instance: updates its dialog (branch stack) or its solo item. Port:
`src/engine/dialog/dialog_manager.cpp` (`update`).
```c
void instance_update(Instance *in) {
    if (in->dialog) dialog_dialog_update(in->dialog);
    else if (in->item) item_update(in, in->item);
}
```

#### `DialogInstance::InsertNewDlgDlgInstance` (iPad 0x294f50), with the `DialogDialogInstance` constructor (iPad 0x28ac24)
Makes the dialog's running state the first time, with the asked-for branch (or the one named
"start") on its branch stack. Port: `src/engine/dialog/dialog_manager.cpp`.
```c
DlgRun *insert_dialog_instance(Instance *in, const char *branch) {
    DlgRun *d = new_dlg_run(in);
    DialogBranch *b = branch && *branch ? dialog_get_branch(in->dialog_def, branch)
                                        : dialog_get_start_branch(in->dialog_def);
    stack_push(&d->stack, new_branch_run(b));
    return in->dialog = d;
}
```

#### `DialogDialog::GetBranch` (iPad 0x288e8c) and `GetStartBranch` (iPad 0x289034)
Find a branch of a dialog by name; the start branch is the one named "start". Port:
`src/engine/dialog/dialog.h`.
```c
DialogBranch *dialog_get_branch(DialogDialog *d, const char *name) {
    for (int i = 0; i < d->branch_count; i++)
        if (same_name_ignoring_case(d->branches[i]->name, name)) return d->branches[i];
    return NULL;
}
DialogBranch *dialog_get_start_branch(DialogDialog *d) { return dialog_get_branch(d, "start"); }
```

#### `DialogDialogInstance::Run` (iPad 0x28aaf0), `PeriodicUpdate` (iPad 0x28b0f4), `PopAndContinue` (iPad 0x28abcc), `Exit` (iPad 0x28a990)
A running dialog is a stack of branches. After the top branch's update: exit mode 2 ends the
whole dialog; another exit, or a finished branch, pops it and the one below carries on; a jump
to a named branch pushes it (an unknown name pops). Port: `src/engine/dialog/dialog_manager.cpp`.
```c
void dialog_dialog_update(DlgRun *d) {
    BranchRun *top = stack_top(&d->stack);
    branch_update(top);
    if (top->exit_mode == 2)      dialog_dialog_exit(d);
    else if (top->jump_to[0]) {
        DialogBranch *b = dialog_get_branch(d->def, top->jump_to);
        if (b) stack_push(&d->stack, new_branch_run(b)); else pop_and_continue(d);
    }
    else if (top->exit_mode || top->finished) pop_and_continue(d);
}
void pop_and_continue(DlgRun *d) {
    stack_pop(&d->stack);
    if (stack_empty(&d->stack)) dialog_dialog_exit(d); else branch_run(stack_top(&d->stack));
}
```

#### `DialogInstance::SetActiveBranch` (iPad 0x295254) and `DialogDialogInstance::SetActiveBranch` (iPad 0x28b5a0)
Jump straight to a branch: the dialog's stack becomes that one branch. Port:
`src/engine/dialog/dialog_manager.cpp`.
```c
void dialog_set_active_branch(DlgRun *d, DialogBranch *b) {
    stack_clear(&d->stack);
    stack_push(&d->stack, new_branch_run(b));
    branch_run(stack_top(&d->stack));
}
```

#### `DialogBranchInstance::Run` (iPad 0x286084), with `ResetItemExchangeState` (iPad 0x284e04) and `GetVisibleEnterItem` / `GetVisibleExitItem` (iPad 0x285460 / 0x2851ac)
Entering a branch: the first time, items that ask for it get their exchanges reset, then the
branch's begin callback and enter script run. Its enter item (the first visible one) plays once;
after that the visible items become the player's choices and the new-choice callback shows them.
No choice left: the branch exits. Port: `src/engine/dialog/dialog_manager.cpp`.
```c
void branch_run(BranchRun *b) {
    if (b->first_time) {
        for (int i = 0; i < b->def->item_count; i++)
            if (b->def->items[i]->reset_on_reentry) reset_item_exchange_state(b->def->items[i]);
        call_dialog_callbacks(BRANCH_BEGIN, b->owner_id);
        run_script(b->def->enter_script);
        b->first_time = false;
    }
    DialogItem *enter = visible_enter_item(b->def);
    if (enter && !b->enter_done) { b->enter_done = true; branch_run_item(b, enter); return; }
    if (collect_visible_choices(b) > 0) call_input_callback(b);   /* shows the choices */
    else branch_exit(b);
}
```

#### `DialogBranchInstance::RunItem` (iPad 0x284f88)
Starts one item of a branch (a chosen one, or the enter / exit item) as the branch's current
item. Port: `src/engine/dialog/dialog_manager.cpp` (`branch_item`).
```c
void branch_run_item(BranchRun *b, DialogItem *it) {
    b->item = new_item_run(it);
    item_run(b->instance, b->item);
}
```

#### `DialogBranchInstance::PeriodicUpdate` (iPad 0x286bb8)
When the branch's current item has finished: its exit trigger leaves the branch, its link jumps
to another branch, otherwise the branch runs again (new choices); after the exit item the
branch is left. Port: `src/engine/dialog/dialog_manager.cpp`.
```c
void branch_update(BranchRun *b) {
    if (!b->item) return;
    item_update(b->instance, b->item);
    if (!b->item->finished) return;
    ItemRun *done = b->item; b->item = NULL;
    if (done->exit_trigger)          b->exit_mode = done->exit_trigger;
    else if (done->branch_link[0])   strcpy(b->jump_to, done->branch_link);
    else if (done->was_exit_item)    b->finished = true;
    else                             branch_run(b);
}
```

#### `DialogBranchInstance::Exit` (iPad 0x285d78)
Leaving a branch: the exit item once, then the exit script once, the branch-end callback, and the
branch is left with the exit item's trigger. Port: `src/engine/dialog/dialog_manager.cpp`.
```c
void branch_exit(BranchRun *b) {
    DialogItem *ex = visible_exit_item(b->def);
    if (ex && !b->exit_item_done) { b->exit_item_done = true; branch_run_item(b, ex); return; }
    run_script_once(b, b->def->exit_script);
    call_dialog_callbacks(BRANCH_END, b->owner_id);
    b->finished = true;
}
```

#### `DialogInstance::GetNumItemChoices` (iPad 0x2942dc), `DialogInstance::SelectItem` (iPad 0x293d50), `DialogBranchInstance::SelectItem` (iPad 0x2868e4)
How many choices the active branch offers, and running choice number n. Port:
`src/engine/dialog/dialog_manager.cpp` (`num_choices`, `select_choice`).
```c
int  dialog_num_choices(Instance *in) { return active_branch(in)->choice_count; }
bool dialog_select_choice(Instance *in, int n) {
    BranchRun *b = active_branch(in);
    if (n < 0 || n >= b->choice_count) return false;
    branch_run_item(b, b->choices[n]);
    return true;
}
```

#### `DialogInstance::CallInputCallback` and `DialogUI::DisplayDialogOptions` (iPad, addresses not noted)
When a branch has its choices ready, the engine calls the scripts' new-choice callback, and the
dialog script fills the choice box. Port: `src/engine/dialog/dialog_manager.cpp`.
```c
void call_input_callback(BranchRun *b) {
    call_dialog_callbacks(NEW_CHOICES, b->owner_id);    /* dialog.lua fills the box */
}
```

#### `DialogItemInstance::Run` (iPad 0x29e8bc)
One run of an item plays **one** exchange. If the item is visible: the item-begin callback, its
background chore, its enter script, then the current exchange (begin callback, "used"
bookkeeping, enter script, and its chore as a controller). An exchange without a chore shows its
text instead. Port: `src/engine/dialog/dialog_manager.cpp`.
```c
void item_run(Instance *in, ItemRun *r) {
    if (!item_is_visible(in, r->item)) { r->finished = true; return; }
    call_dialog_callbacks(ITEM_BEGIN, in->id);
    if (r->item->bg_chore[0]) r->bg = run_background_chore(r->item->bg_chore);
    run_script(r->item->enter_script);
    DialogExchange *ex = current_exchange(r);
    call_dialog_callbacks(EXCHANGE_BEGIN, in->id);
    mark_exchange_used(r, ex);
    run_script(ex->enter_script);
    if (ex->chore[0]) { current_dialog_for_chore = in->id; r->ctl = play_chore(ex->chore); }
    else r->ctl = display_temp_spoken_text(ex);
}
```

#### `DialogItemInstance::PeriodicUpdate` (iPad 0x29df9c)
When the exchange's chore has ended, the exchange-end callback runs; the next update exits the
item. Port: `src/engine/dialog/dialog_manager.cpp` (`update_item`).
```c
void item_update(Instance *in, ItemRun *r) {
    if (r->ctl && controller_finished(r->ctl) && !r->exchange_done) {
        r->exchange_done = true;
        call_dialog_callbacks(EXCHANGE_END, in->id);
    } else if (r->exchange_done) {
        item_exit(in, r);
    }
}
```

#### `DialogItemInstance::Exit` (iPad 0x29d944)
After an item ran: the exchange's rule actions and exit script, its branch link (else the
item's) and exit trigger, the move to the next exchange, the item's rule actions and exit script,
then the item-end callback. The background chore stops. Port:
`src/engine/dialog/dialog_manager.cpp`.
```c
void item_exit(Instance *in, ItemRun *r) {
    DialogExchange *ex = current_exchange(r);
    rule_perform(&ex->rule);  run_script(ex->exit_script);
    strcpy(r->branch_link, ex->branch_link[0] ? ex->branch_link : r->item->branch_link);
    r->exit_trigger = r->item->exit_trigger;
    advance_to_next_exchange(r);
    rule_perform(&r->item->rule);  run_script(r->item->exit_script);
    call_dialog_callbacks(ITEM_END, in->id);
    if (r->bg) controller_stop(r->bg);
    r->finished = true;
}
```

#### `DialogItemInstance::AdvanceToNextExchange` (iPad 0x29cae0)
Picks which exchange the item plays next time, by its playback mode: 0 the next visible one,
wrapping round; 1 the next visible one, stopping at the end; 2 like 1, then the item hides; 3
shuffle (a random unplayed one; when all are played, start over); 4 shuffle all but the last,
then the last; 5 shuffle once, then hide. Port: `src/engine/dialog/dialog_manager.cpp`.
```c
void advance_to_next_exchange(ItemRun *r) {
    ItemState *s = item_state(r->item);
    switch (r->item->playback_mode) {
    case 0: s->current = next_visible(r, s->current, true); break;
    case 1: s->current = next_visible_or_stay(r, s->current); break;
    case 2: if (is_last_visible(r, s->current)) s->hidden = true; else s->current = next_visible(r, s->current, false); break;
    case 3: case 4: case 5:
        s->played[s->current] = true;
        if (all_played(r)) { if (r->item->playback_mode == 5) s->hidden = true; else reset_shuffle(r, s->current); }
        else s->current = random_unplayed(r, r->item->playback_mode == 4);
        break;
    }
}
```

#### `DialogItemInstance::ResetShufflePlayedState` (iPad 0x29c2a4)
For the shuffle modes: every exchange counts as unplayed again and a random first one is picked
(mode 4 never picks the last; modes 3 and 5 avoid the one just played, unless only one is
visible). Port: `src/engine/dialog/dialog_manager.cpp`.
```c
void reset_shuffle(ItemRun *r, int except) {
    ItemState *s = item_state(r->item);
    memset(s->played, 0, sizeof s->played);
    s->current = random_visible(r, r->item->playback_mode == 4 ? last_index(r) : except);
}
```

#### `DialogItemInstance::CheckForFirstTime` (iPad 0x29caac)
The first time an item is met (it has no saved state yet), its shuffle state is reset and it is
made visible. Port: `src/engine/dialog/dialog_manager.cpp`.
```c
ItemState *item_state(DialogItem *it) {
    ItemState *s = map_find(&item_states, it);
    if (!s) { s = map_add(&item_states, it); s->visible = true; reset_shuffle_state(it, s); }
    return s;
}
```

#### `DialogItemInstance::GetCurrentExchangeIndex` (iPad 0x29c7e8) and `EnsureCurrentExchangeVisible` (iPad 0x29d794)
The exchange the item is at (-1 for an item with none), and moving on from it when it is not
visible now. Port: `src/engine/dialog/dialog_manager.cpp`.
```c
int current_exchange_index(DialogItem *it) { return it->exchange_count ? item_state(it)->current : -1; }
bool ensure_current_exchange_visible(DialogItem *it) {
    ItemState *s = item_state(it);
    if (exchange_visible(it->exchanges[s->current])) return true;
    int next = next_visible_index(it, s->current);
    if (next < 0) return false;
    s->current = next;
    return true;
}
```

#### `DialogItemInstance::IsVisible` (iPad 0x29e08c) and `DialogItem::IsInstanceVisible` (iPad 0x2989d0)
Whether an item may show now: its "dlg visible" state, a visible current exchange (moving on to
one if needed), the branch it depends on, and its rule against the game logic. Port:
`src/engine/dialog/dialog_manager.cpp`, `script/api_dialog.cpp`.
```c
bool item_is_visible(Instance *in, DialogItem *it) {
    ItemState *s = item_state(it);
    if (!s->visible || s->hidden) return false;
    if (it->exchange_count && !ensure_current_exchange_visible(it)) return false;
    if (!dependent_branch_ok(it)) return false;        /* taken as passing in the port */
    return rule_test(&it->rule);
}
```

#### `DialogExchange::IsInstanceVisible` (iPad 0x28d3b8)
An exchange may play when its rule's conditions hold (or it has no rule). Port:
`src/engine/dialog/dialog_manager.cpp`.
```c
bool exchange_visible(const DialogExchange *ex) { return !ex->has_rule || rule_test(&ex->rule); }
```

#### `DialogItemInstance::GetItemInGameDisplayText` (iPad 0x29f354) and `GetFirstLineText` (iPad 0x29f0e4)
The text shown for a choice: the current exchange's display text when it has lines (or a switch
allows it) and is not empty, else the item's own. "First line" is the current exchange's first
line. Port: `src/engine/dialog/dialog_manager.cpp`.
```c
const char *choice_display_text(DialogItem *it) {
    DialogExchange *ex = it->exchanges[current_exchange_index(it)];
    if ((ex->line_count > 0 || allow_text_for_empty_exchanges) && *ex->display_text)
        return ex->display_text;
    return it->display_text;
}
```

#### `DialogBaseInstance::RunScript` (iPad 0x2a00cc)
A dialog element's script text, when not empty, runs as a script thread. Port:
`src/engine/dialog/dialog_manager.cpp`.
```c
void run_script(const char *code) { if (code && *code) script_execute(code); }
```

#### `RunBackgroundChore` (iPad 0x2a0f98)
An item's background chore plays looping under the exchanges until the item ends. Port:
`src/engine/dialog/dialog_manager.cpp`.
```c
Controller *run_background_chore(const char *chore) {
    Controller *c = play_chore(chore);
    c->looping = true;
    return c;
}
```

#### `DialogResource::GetDialog` (iPad 0x2a6868), `GetSoloItem` (iPad 0x2a6d84), `GetText` (iPad 0x2a69a8)
Look-ups in a dialog file: a dialog by name; a solo item by name (with the visibility test, the
first visible one of that name, else simply the first); a text entry's words from the language
database. Port: `src/engine/script/api_dialog.cpp`, `dialog/dialog.h`.
```c
DialogItem *resource_get_solo_item(DialogResource *r, const char *name, bool test_visible) {
    for (int i = 0; i < r->solo_count; i++) {
        DialogItem *it = r->solo_items[i];
        if (!same_name_ignoring_case(it->name, name)) continue;
        if (!test_visible || item_is_visible(NULL, it)) return it;
    }
    return NULL;
}
```

#### `DialogUI::DispTempSpokenText` (iPad 0x2b08e4)
For an exchange with no chore: builds a short chore from its lines (voice and subtitle) and plays
that. The one such exchange in the ship's items has no lines, so finishing it at once is the
same. Port: not ported as such (`src/engine/dialog/dialog_manager.cpp` ends it at once).
```c
Controller *display_temp_spoken_text(DialogExchange *ex) {
    if (ex->line_count == 0) return NULL;          /* nothing to play */
    Chore *ch = chore_from_lines(ex->lines, ex->line_count);   /* voice + subtitle each */
    return play_chore_object(ch);
}
```

#### `DialogUtils::RemoveAllComments` (iPad 0x2b36c4), with `String::RemoveDelimited` (iPad 0x410fc8) and `String::RemoveSurroundingWhitespace` (iPad 0x4103e8)
Dialog text contains notes for the actors: `[director's comments]` and `{acting commands}`.
Before showing a line these are removed, with the spaces around them (one left; two after a full
stop), then spaces at both ends. The preference "Strip director's comments" can turn it off.
Port: `src/engine/dialog/dialog.cpp`.
```c
void remove_all_comments(char *s) {
    remove_delimited(s, '[', ']');
    remove_delimited(s, '{', '}');
    trim(s, " \t\r\n");
}
void remove_delimited(char *s, char open, char close) {
    char *a, *b;
    while ((a = strchr(s, open)) && (b = strchr(a, close))) {
        squeeze_spaces_around(s, a, b + 1);   /* keep one space, two after '.' */
    }
}
```

#### `String::IsEquivalentTo` (iPad 0x4109b8)
Two names are the same when they are equal after making both lower case. Port:
`src/engine/dialog/dialog.cpp`.
```c
bool same_name_ignoring_case(const char *a, const char *b) {
    while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) a++, b++;
    return tolower((unsigned char)*a) == tolower((unsigned char)*b);
}
```

#### `LanguageDatabase::SetGameLangDB` (iPad 0x3bf6c4), `LanguageDatabase::GetResource` (iPad 0x3bee68), `LanguageResourceProxy::GetText` (iPad 0x3c4d88), `RefreshFromDB` (iPad 0x3c4a18)
All game text lives in a language database (english, german, russian). Dialog elements only hold
a line number; reading the text looks that number up in the current game database each time.
Port: `src/engine/dialog/dialog.h/.cpp`, `script/api_dialog.cpp`.
```c
LanguageDatabase *game_lang_db;
void set_game_lang_db(LanguageDatabase *db) { game_lang_db = db; }
const char *line_text(int lang_id) {
    const LangResource *r = lang_db_get(game_lang_db, lang_id);
    return r ? r->text : "";
}
```

#### `LanguageResource::MetaOperation_AddToChoreInst` (iPad 0x3c09c8)
When a chore with a spoken line starts, the line gets a subtitle bound to its resource's
controller, tagged with the dialog instance that started the chore; its voice clip and its
mouth-shape animation are added to the chore's agent too (voice unless the line says not; the
animation not with certain resource flags). Port: `src/engine/dialog/subtitle.cpp`.
```c
void line_add_to_chore_inst(ChoreResource *r, ChoreInst *ci, Controller *ctl) {
    int id = lang_id_from_name(r->name);              /* "<id>.langres" */
    Subtitle *s = new_subtitle(id, ctl, current_dialog_for_chore);
    if (!(line_flags(id) & 0x10)) add_voice(ci, r, retrieve_voice_data(id));
    if (!(r->flags & (2 | 0x400))) add_animation(ci, r, retrieve_animation(id));
    (void)s;
}
```

#### `LanguageResource::RetrieveVoiceData` (iPad 0x3c0714) and `RetrieveAnimation` (iPad 0x3c0534)
A line's entry can name another line's files (`mhVoiceData`, `mhAnimation`); the port follows them since patch 0085. Otherwise,
the files for a line: the voice is asked for as `<id>.wav` (the iPad stores it as `<id>.vox`, the
PC mostly as `<id>.aud`); the mouth animation as `<id>.anm`, unless the line has none. Port:
`src/engine/dialog/subtitle.cpp`.
```c
const char *voice_file(int id, char *out) { sprintf(out, "%d.wav", id); return out; }
const char *mouth_anim_file(int id, char *out, bool no_anim) {
    if (no_anim) return NULL;
    sprintf(out, "%d.anm", id); return out;
}
```

#### `Subtitle::PeriodicCall` (iPad 0x33d8d8), with the sequence begin / end steps (iPad 0x33d204 / 0x33d0d4) and `EndCurrentPlayback` (iPad 0x33dd68)
Once a frame per subtitle: when its controller starts contributing, the begin-sequence callback
(for the first line of a sequence) and, if the line has text, the create callback; when it stops
contributing, the destroy callback and, after the last line, the end-sequence callback. The end
of the chore does the same. Port: `src/engine/dialog/subtitle.cpp`.
```c
void subtitle_update(Subtitle *s) {
    bool on = controller_total_contribution(s->ctl) > 0;
    if (on && !s->shown) {
        if ((s->flags & 0x100) && first_active_sequence(s)) call_subtitle_cb(BEGIN_SEQUENCE, s->id);
        if (subtitle_has_text(s) && !subtitle_hidden(s)) call_subtitle_cb(CREATE, s->id);
        s->shown = true;
    } else if (!on && s->shown) {
        end_current_playback(s);
    }
}
void end_current_playback(Subtitle *s) {
    if (!subtitle_hidden(s)) call_subtitle_cb(DESTROY, s->id);
    if ((s->flags & 0x200) && last_active_sequence(s)) call_subtitle_cb(END_SEQUENCE, s->id);
    s->shown = false;
}
```

#### `Subtitle::GetSubtitlesHidden` (iPad 0x33ce6c) and `Subtitle::HasText` (iPad 0x33cb10)
A line is hidden when its flags say so (4 or 0x10) or when the dialog playing it is not "spoken"
(the ship's background chatter); it has text when something is left after removing the actors'
notes. Port: `src/engine/dialog/subtitle.cpp`.
```c
bool subtitle_hidden(const Subtitle *s) {
    if (line_flags(s->lang_id) & (4 | 0x10)) return true;
    Instance *in = find_instance(s->dialog_id);
    return in && !in->item_spoken;
}
bool subtitle_has_text(const Subtitle *s) {
    char t[1024]; strcpy(t, line_text(s->lang_id)); remove_all_comments(t);
    return t[0] != 0;
}
```

#### `Subtitle::SubtitleByID` (iPad 0x33ca1c) and `Subtitle::BindDisplayAgent` (iPad 0x33d524)
Find a subtitle by id; tie a subtitle to the text agent that shows it (the text's pages then
follow the line's time). Port: `src/engine/dialog/subtitle.h`, `script/api_dialog.cpp`.
```c
Subtitle *subtitle_by_id(int id) { for (Subtitle *s = subtitles; s; s = s->next) if (s->id == id) return s; return NULL; }
void subtitle_bind_display_agent(Subtitle *s, Agent *text_agent) { s->display_agent = text_agent; }
```

#### `Subtitle::AdvanceToEnd` (iPad, address not noted)
Named in the notes as part of the subtitle system; behaviour not written down. (Skipping a line
goes through `RenderObject_Text::AdvanceDisplayPage`, below.)

#### `ActorAgentMapper::GameActorToAgent` (iPad 0x27bfc8) and `ActorToAgent` (iPad 0x27bd14)
Who is speaking: the line's speaker prefix (an actor name in capitals) is looked up in the
actor-to-agent map named by the preferences, giving the agent's name; "" when missing. Port:
`src/engine/dialog/subtitle.cpp`.
```c
const char *actor_to_agent(const char *actor) {
    Props *map = actor_agent_map();                    /* "Actor to Agent Map" */
    const char *agent = props_get_string(map, actor);
    return agent ? agent : "";
}
```

#### `LipSync::OnSetupAgent` (iPad 0xb4138)
Agents with the lip-sync module get a lip-sync watcher on four keys: Phoneme, Phoneme Override,
Phoneme Table and Phoneme Enable. Port: `src/engine/dialog/lipsync.cpp`.
```c
void lipsync_setup(Agent *a) {
    if (!props_inherits(a->props, "module_lipsync.prop")) return;
    LipSync *ls = agent_add_lipsync(a);
    props_on_change(a->props, "Phoneme", lipsync_set_phoneme_key, ls);
    props_on_change(a->props, "Phoneme Table", lipsync_set_table, ls);
}
```

#### `LipSync::SetPhonemeKey` (iPad 0xb2778)
A new mouth-shape key starts that shape's mouth animation (from the agent's phoneme table) with
the key's timings, on top of the others: each new one gets a priority 100 higher (11100 when
none is playing). Port: `src/engine/dialog/lipsync.cpp`.
```c
void lipsync_set_phoneme_key(LipSync *ls, const PhonemeKey *k) {
    const char *anim = phoneme_table_lookup(ls->table, k->phoneme);
    int prio = ls->active_count ? ls->last_priority + 100 : 11100;
    MouthEntry *e = start_mouth_entry(ls, anim, prio);
    e->fade_in = k->fade_in; e->hold = k->hold; e->fade_out = k->fade_out; e->target = k->strength;
    ls->last_priority = prio;
}
```

#### `LipSync::TableEntry::UpdatePhonemes` (iPad 0xb1048)
Each mouth shape's strength follows a smooth curve: up over the fade-in, held, down over the
fade-out; then it stops. Port: `src/engine/dialog/lipsync.cpp`.
```c
float mouth_entry_strength(const MouthEntry *e, float t) {
    float T = e->target;
    if (t < e->fade_in) return catmull_rom(0, 0, T, T, t / e->fade_in);
    t -= e->fade_in;
    if (t < e->hold) return T;
    t -= e->hold;
    if (t < e->fade_out) return catmull_rom(T, T, 0, 0, t / e->fade_out);
    return -1;                         /* finished: stop it */
}
```

#### `RenderObject_Text::CreateText` (iPad 0x233af0)
Makes a text agent's text: its "Text String", or, for menu labels, an entry of a dialog file
("Text Dialog File" plus the entry's name). Port: `src/engine/render/text.cpp`.
```c
const char *text_of_agent(Agent *a) {
    const char *dlg = props_get_string(a->props, "Text Dialog File");
    if (dlg && *dlg) return dialog_text(dlg, props_get_string(a->props, "Text Dialog Text Resource"));
    return props_get_string(a->props, "Text String");
}
```

#### `RenderObject_Text::RenderFX` (iPad 0x2352d4)
Draws text as a flat layer over the picture: the agent's position goes through its scene's
camera to the screen, upside down in y, into a flat space as tall as the text's reference screen
and as wide as the screen's shape. Layout is in font pixels. Port: `src/engine/render/text.cpp`.
```c
void text_render(Agent *a, const Camera *cam) {
    Vec3 v = world_to_viewport(cam, vec_add(agent_world_pos(a), text_offset(a)), 1, 1);
    float ref_h = text_reference_height(a);
    float x = v.x * ref_h * screen_aspect(), y = (1 - v.y) * ref_h;
    set_ortho(0, ref_h * screen_aspect(), 0, ref_h);
    draw_text_block(a, x, y);          /* shadow first, then the text */
}
```

#### `RenderObject_Text::SetWidth` (iPad 0x231cf4), `GetWidth` (iPad 0x2321a0), and the alignment helpers `SetHorizontalAlignment` / `SetVerticalAlignment` (iPad 0x231cd0 / 0x231d74, with `GetXOffset` / `GetYOffset`)
The text box width is stored times 100 (and text wraps above 10); read back it is divided by the
font's scale. Alignment flags: horizontally 1 left, 2 centre, else right; vertically 8 means the
first line hangs under the point, 0x20 the last line sits on it, else centred. Port:
`src/engine/render/text.cpp`, `render/text_layout.cpp`.
```c
float text_x_offset(int flags, float line_w) {
    switch (flags & 7) { case 1: return 0; case 2: return -line_w / 2; default: return -line_w; }
}
float text_y_offset(int flags, float block_h, float line_h) {
    if (flags & 0x08) return 0;                    /* first line under the point */
    if (flags & 0x20) return -(block_h - line_h);  /* last line on the point */
    return -block_h / 2;
}
```

#### `RenderObject_Text::ComputePages` (iPad 0x232914), `ComputeCurPage` (iPad 0x232cd4), `GetPercentToDisplay` (iPad 0x231a94)
Long subtitles are cut into pages of "Text Max Lines To Display" lines. The page shown is the last
one whose first letter (as a share of the whole text) is not past the share of the line already
spoken: the line's time over its length less 0.75 s. The port had shown only the first page, so
long lines lost their ends. Port: `src/engine/render/text.cpp`, `dialog/subtitle.cpp`.
```c
int current_page(const int *page_first_char, int pages, int text_len, const Subtitle *s) {
    float done = s ? clampf(s->ctl->time / (s->length - 0.75f), 0, 1) : 0;
    int page = 0;
    for (int p = 0; p < pages; p++)
        if ((float)page_first_char[p] / text_len <= done) page = p;
    return page;
}
```

#### `RenderObject_Text::GetLineHeight` (iPad 0x232300)
A text's line height: the font's height times the text's "Text Leading". The save menu's
"story so far" scrolls by it; a guessed value made it not scroll. Port:
`src/engine/script/api_text.cpp`.
```c
float text_line_height(Agent *a) {
    Font *f = text_font(a);
    return f ? f->height * props_get_float(a->props, "Text Leading") : 0;
}
```

#### `RenderObject_Text::AdvanceDisplayPage` (iPad 0x232b0c)
Skipping in a spoken line (right mouse button; Circle on the Vita): the line's controller jumps
to where the next page starts, or on the last page to the line's end, which ends it. Port:
`src/engine/script/api_text.cpp`.
```c
void text_advance_page(Agent *text, Subtitle *s) {
    int page = current_page_of(text, s), pages = page_count(text);
    if (page + 1 < pages)
        s->ctl->time = page_start_share(text, page + 1) * (s->length - 0.75f);
    else
        s->ctl->time = s->ctl->length;          /* skips the line */
}
```

#### `Font::GetGlyphInfo` (iPad 0x21a6b0)
The picture of one character in a font: its texture page, its rectangle on the page and its size
in pixels; a character with an empty rectangle uses glyph 0. Port: `src/engine/render/font.cpp`.
```c
const Glyph *font_glyph(const Font *f, unsigned char code) {
    const Glyph *g = &f->glyphs[code];
    if (g->rect.left == g->rect.right || g->rect.top == g->rect.bottom) return &f->glyphs[0];
    return g;
}
```

### Sound

The iPad build plays sound through FMOD. A search of every call showed that it never places a
sound in 3D (FMOD's 3D calls are never made): sounds are placed only by the chores' "pan" curves.

#### `SoundData::Open` (iPad 0xe73b0)
Chores and scripts name sounds `x.wav` or `x.mid`; this picks how to play the file: Speex voice
for `.vox`, otherwise the `.aud` file of that name (an Ogg Vorbis stream). Port:
`src/engine/sound/sound_system.cpp`.
```c
SoundFile *sound_open(const char *name) {
    if (has_extension(name, ".vox")) return open_voice(name);
    return open_aud(with_extension(name, ".aud"));
}
```

#### `SoundDataAudImpl::Open` (iPad 0xe61f8)
Hands the Ogg stream (after a 56-byte header) to the sound library, looping when the sound is
longer than half a second: the controller decides when it ends. Port:
`src/engine/sound/sound_system.cpp`.
```c
Stream *aud_open(Buffer *file) {
    Stream *s = ogg_stream_from(file->data + 56, file->size - 56);
    s->looping = stream_length(s) > 0.5f;   /* the controller stops it */
    return s;
}
```

#### `Sound::SetController` (iPad 0xe3d6c)
Every sound is tied to a controller: it plays while the controller plays, at the controller's
time, and ends with it. Port: `src/engine/sound/sound_system.cpp`.
```c
void sound_bind(Sound *snd, Controller *c) {
    snd->ctl = c;
    controller_on_complete(c, sound_stop_cb, snd);
}
```

#### `Sound::Parameterize` (iPad 0xe4824)
Each frame a sound's settings follow its controller: volume = the controller's contribution x its
channel group's volume (the group from the controller's flags: voice, music, ambience, else
effects); the playing position is moved back to the controller's time when they drift more than
0.65 s apart; paused with it; pitch from the script's setting times the chore's "pitch" curve.
Port: `src/engine/sound/sound_system.cpp`.
```c
void sound_parameterize(Sound *snd) {
    Controller *c = snd->ctl;
    int group = (c->flags & 0x2000) ? VOICE : (c->flags & 0x10000) ? MUSIC
              : (c->flags & 0x80000) ? AMBIENT : SFX;
    snd->volume = controller_total_contribution(c) * group_volume(group);
    if (fabsf(snd->position - c->time) > 0.65f) snd->position = c->time;
    snd->paused = !c->playing;
    snd->pitch = snd->script_pitch * chore_pitch_curve(c);
}
```

#### `Sound::ConfigureChannel` (iPad 0xe3814)
How much of a sound goes to the room's echo (reverb): effects and voices at (1 - "Scene Audio
Reverb Scale") x -10000 (in hundredths of a decibel: scale 1 means the full echo); music and
ambience never. Port: `src/engine/sound/reverb.cpp`.
```c
int reverb_send(const Sound *snd, float scale) {
    if (snd->group == MUSIC || snd->group == AMBIENT) return -10000;   /* none */
    return (int)((1 - scale) * -10000);
}
```

#### `SoundData::MetaOperation_AddToChoreInst` (iPad 0xe7920)
A chore's sound gets its own controller; its control curves give, at the chore's time, the
position in the sound (as a share of its length: a sawtooth for looping ambience), the volume,
the pan and the pitch. Port: `src/engine/sound/sound_system.cpp`.
```c
void sound_add_to_chore_inst(ChoreResource *r, ChoreInst *ci, Controller *ctl) {
    Sound *snd = sound_play_on(sound_open(r->name), ctl);
    snd->curve_time = find_curve(r, "time");
    snd->curve_volume = find_curve(r, "contribution");
    snd->curve_pan = find_curve(r, "pan");
    snd->curve_pitch = find_curve(r, "pitch");
}
```

#### `LuaHelperPlaySound` (iPad 0x3a2dbc)
What a script's SoundPlay does: a playing controller as long as the sound, named after it, with
the sound tied to it. Port: `src/engine/script/api_sound.cpp`, `scene/world.h`.
```c
Controller *play_sound(const char *name, Scene *scene) {
    SoundFile *f = sound_open(name);
    if (!f) return NULL;
    Controller *c = new_controller(0);
    c->length = f->length; strcpy(c->name, name); c->playing = true;
    sound_bind(new_sound(f), c);
    return c;
}
```

#### `SoundSystem::Update` (iPad 0x278840)
Each frame: every channel group's volume is the product of the user's setting ("Volume X"), the
project's mix ("Audio Mix X", set by `_project.lua`: on the iPad music is only 0.15) and the
scene's level; and the reverb preset of the place is copied to the sound library. Without the mix
the opening clipped badly. Port: `src/engine/sound/sound_system.cpp`, `sound/reverb.cpp`.
```c
void sound_system_update(void) {
    for (int g = 0; g < GROUP_COUNT; g++)
        group_volume_set(g, prefs_volume(g) * prefs_audio_mix(g) * scene_level(g)
                            * prefs_volume(MASTER) * prefs_audio_mix(MASTER) * scene_level(MASTER));
    set_reverb(&reverb_presets[scene_reverb_index]);
}
```

#### Reverb presets: `SoundReverbPreset::msPresets` (iPad 0x5f7694), filled by start-up code (iPad 0x3a34c)
The 27 room-echo presets (none, generic, padded cell, room ... underwater, drugged, dizzy,
psychotic), the sound library's standard list. The start-up code was too large to decompile; a
tool followed its instructions to read the values. Port: `src/engine/sound/reverb.cpp`.
```c
typedef struct { const char *name; ReverbProps props; } ReverbPreset;
extern const ReverbPreset reverb_presets[27];     /* 0 OFF, 1 GENERIC ... 26 PSYCHOTIC */
```

#### `Scene::SetSceneReverb` (iPad 0x32177c)
A scene picks a preset with "Scene Audio Reverb"; negative values are ignored, and the setting
starts at 0 (off). Chapter 1 never turns the echo on. Port: `src/engine/sound/reverb.cpp`.
```c
void scene_set_reverb(int preset) { if (preset >= 0) scene_reverb_index = preset; }
```

#### `SceneInstData::SceneInstData` (iPad 0x329274), with `Scene::SetSceneGroup_*`
Ties a scene agent's "Scene Audio: Master / Voice / SFX / Music / Ambient" to the scene sound
levels (the third factor of each group's volume); negative values are ignored. The opening's
scene turns music up and effects down this way. Port: `src/engine/sound/sound_system.cpp`.
```c
void scene_inst_data_init(Scene *s) {
    static const char *keys[] = {"Scene Audio: Master", "Scene Audio: Voice", "Scene Audio: SFX",
                                 "Scene Audio: Music", "Scene Audio: Ambient"};
    for (int g = 0; g < 5; g++) props_on_change(agent_props(s->scene_agent), keys[g], set_scene_group_cb, (void *)(intptr_t)g);
}
void set_scene_group(int g, float v) { if (v >= 0) scene_levels[g] = v; }
```

#### `VoiceData::MetaOperation_Serialize` (iPad 0x279598) and `VoiceData::Initialize` (iPad 0x279710)
A voice file (`.vox`): its settings (length, packet size, sample rate, Speex mode) and the
packets, read only when needed (the reader just remembers where they start). Initialize sets up
a Speex decoder of the file's mode with the "perceptual enhancer" on. Port:
`src/engine/sound/voice.cpp`.
```c
void voice_init(Voice *v) {
    v->decoder = speex_decoder_init(speex_mode_by_index(v->mode));   /* ultra-wideband in Ch. 1 */
    int on = 1;
    speex_decoder_ctl(v->decoder, SPEEX_SET_ENH, &on);
}
```

#### `VoiceData::GetPCMPacket` (iPad 0x279a08) and `GetPCMData` (iPad 0x279f80)
One packet decodes to 640 samples (an encrypted file would decrypt every 64th packet first; none
in chapter 1). A time range maps straight to packets; the decoder is reset when packets are not
read one after another. Port: `src/engine/sound/voice.cpp`.
```c
void voice_pcm(Voice *v, int first_sample, int count, short *out) {
    int p = first_sample / v->packet_samples;
    if (p != v->last_packet + 1) speex_decoder_reset(v->decoder);
    while (count > 0) {
        decode_packet(v, p, v->buf);             /* 640 samples */
        count -= copy_part(v->buf, first_sample, &out, count);
        v->last_packet = p++;
    }
}
```

#### `Sound::UpdateSounds` (iPad, address not noted)
The game's per-frame sound update (where Parameterize runs for each sound). On the Vita the
port's mixer held a lock while decoding, so this update had to wait; now the mixer copies the
settings under the lock and decodes without it. Port: `src/engine/sound/sound_system.cpp`.
```c
void update_sounds(void) {
    lock(&sound_lock);
    for (Sound *s = sounds; s; s = s->next) sound_parameterize(s);
    unlock(&sound_lock);
}
```

### Drawing and lighting

#### `Scene::Render` (iPad, address not noted)
Draws one scene in two phases. First it copies the scene's or camera's global effect settings
(ambient, fog, blur) into the shaders' globals; then every visible object *submits* draw
requests ("render instances") into the scene's lists, without drawing anything yet. Port:
`src/engine/render/renderer.cpp` (one item list per scene, drawn directly).
```c
void scene_render(Scene *s) {
    copy_global_effect_settings(s);
    for (RenderObject *o = s->render_objects; o; o = o->next)
        if (!o->hidden) render_object_submit(o, &s->inst_manager);
    inst_manager_sort_passes(&s->inst_manager);
}
```

#### `GameRender::RenderPreZPass`, `GameRender::RenderScenePass` (iPad 0x21aae0), `RenderSceneFX_NoAfterEffects`
Run the passes in order: a depth-only pass first, then the colour passes, then the after-effects.
The port skips the depth pass (wasted work on the Vita's kind of graphics chip). Port:
`src/engine/render/renderer.h/.cpp`.
```c
void game_render(Scene *s) {
    execute_pass(&s->inst_manager, PASS_PREZ);       /* depth only */
    execute_pass(&s->inst_manager, PASS_OPAQUE_1);
    execute_pass(&s->inst_manager, PASS_OPAQUE_2);
    execute_pass(&s->inst_manager, PASS_BLENDED);    /* not sorted */
    run_after_effects(s);
}
```

#### `T3RenderInstManager::AddRenderInst`, `SortPass`, `ExecutePass`, and `RenderInstSort` (iPad, addresses not noted)
Draw requests go into one list per pass. Each list (except the blended pass, which keeps the
order things were submitted in) is sorted by layer, then by effect (shader), then by its textures
and settings, then by depth. Drawing walks the list in runs that share an effect: the effect is
set up once per run. Port: `src/engine/render/renderer.cpp` (sorts opaque by mesh, blended back
to front).
```c
int render_inst_compare(const RenderInst *a, const RenderInst *b) {
    if (a->layer != b->layer)   return a->layer - b->layer;
    if (a->effect != b->effect) return a->effect < b->effect ? -1 : 1;
    if (a->state_key != b->state_key) return a->state_key < b->state_key ? -1 : 1;
    return a->depth < b->depth ? -1 : a->depth > b->depth;
}
void execute_pass(InstManager *m, int pass) {
    Effect *cur = NULL;
    for (RenderInst *i = m->lists[pass]; i; i = i->next) {
        if (i->effect != cur) { if (cur) effect_end(cur); effect_begin(cur = i->effect); }
        render_inst_commit_parameters(i);
        draw_primitives(i);
    }
    if (cur) effect_end(cur);
}
```

#### `T3RenderInst::CommitParameters` (iPad, address not noted)
Inside a run, each draw only sets its own settings (matrices, textures, lights) before drawing.
Port: `src/engine/render/renderer.cpp` (the port sets the whole set per item).
```c
void render_inst_commit_parameters(const RenderInst *i) {
    set_matrices(i->world, i->view_proj);
    bind_textures(i->textures, i->texture_count);
    set_lights(i->lights);
}
```

#### `T3RenderBucket::Execute` (iPad, address not noted)
Named among the decompiled drawing functions; behaviour not written down.

#### `RenderObject_Mesh::Render` (iPad 0x229378)
A mesh object's submit: skipped when hidden; tested against the camera's view **before** posing
its skeleton, so characters off screen are never posed (the port does the same); then one draw
request per part. Port: `src/engine/render/renderer.cpp`.
```c
void mesh_object_submit(MeshObject *o, InstManager *m, const Camera *cam) {
    if (o->agent->hidden) return;
    Transform w = agent_draw_transform(o->agent);    /* x "Render Axis / Global Scale" */
    if (!camera_sees_box(cam, o->mesh->bounds, w)) return;
    if (o->skinned) pose_skeleton(o->agent);
    for (int p = 0; p < o->mesh->part_count; p++) render_triangle_set(o, p, m, w);
}
```

#### `RenderObject_Mesh::RenderTriangleSetFX` (iPad 0x224ffc)
Decides, per part, which passes it joins and with which shader. One rule mattered to the port:
blend modes 1 to 3 fall back to opaque when the part has neither vertex alpha nor texture alpha.
Port: `src/engine/render/renderer.cpp`.
```c
void render_triangle_set(MeshObject *o, int part, InstManager *m, Transform w) {
    MeshPart *p = &o->mesh->parts[part];
    int mode = p->alpha_mode;
    if (mode >= 1 && mode <= 3 && !p->has_vertex_alpha && !texture_has_alpha(p->diffuse)) mode = 0;
    if (mode == 0) { add_inst(m, PASS_PREZ, o, p, w); add_inst(m, PASS_OPAQUE_1, o, p, w); }
    else           add_inst(m, PASS_BLENDED, o, p, w);   /* depth writes off */
}
```

#### `T3RenderStateBlock::SetBlendMode` (iPad 0x3f221c)
The blend modes a part can have (its "alpha mode"): 0 opaque, 1 normal blending by alpha, 2
alpha test plus blending, 3 alpha test only, 4 inverse alpha test, 5 add, 6 multiply, 7
(nothing, 1 - source colour), 8 add by alpha, 9 like 8 with another blend operation. The port
maps them to GL. Two needed fixing by comparing with the real game: mode 5 (LeChuck's green
glow) behaves as "source x alpha + what is there" with the PC data, and mode 9 (the corner
vignette, its only user) as a subtraction. Port: `src/engine/render/renderer.h/.cpp`.
```c
void set_blend_mode(int mode) {
    switch (mode) {
    case 0: blend_off(); break;
    case 1: blend(SRC_ALPHA, ONE_MINUS_SRC_ALPHA); break;
    case 2: alpha_test_greater(127); blend(SRC_ALPHA, ONE_MINUS_SRC_ALPHA); break;
    case 3: alpha_test_greater(127); blend_off(); break;
    case 4: alpha_test_less(128); blend_off(); break;
    case 5: blend(ONE, ONE); break;
    case 6: blend(DST_COLOR, ZERO); break;
    case 7: blend(ZERO, ONE_MINUS_SRC_COLOR); break;
    case 8: blend(SRC_ALPHA, ONE); break;
    case 9: blend(SRC_ALPHA, ONE); blend_op_other(); break;
    }
}
```

#### `RenderObject_Mesh::SetCameraFacing` (iPad 0x22cd08), with the PC's render-instance set-up (PC 0x7617f0) and the facing flag setter (PC 0x5da090)
"Camera Facing" meshes (glow balls, the vignette, candle flames, the inventory's golden circles)
always turn to the camera. The PC's rule: the camera's world rotation times a half turn about the
up axis (a constant made at start-up). Without that half turn, an item put on a golden circle
faced away and vanished on the Vita. Port: `src/engine/render/renderer.cpp`.
```c
Quat camera_facing_rotation(const Camera *cam) {
    static const Quat half_turn_about_y = {0, 1, 0, 0};
    return quat_mul(cam->world.rot, half_turn_about_y);
}
```

#### `RenderObject_Mesh::SetAlphaStream` (iPad, address not noted)
"Render Constant Alpha" is applied through the mesh's vertex alpha, so a chore that keys it from
0 to 1 and back fades the object (the glow balls pulse this way). Port:
`src/engine/render/renderer.cpp`.
```c
float vertex_alpha(const MeshObject *o, float stored_alpha) {
    float k = props_get_float(o->agent->props, "Render Constant Alpha");
    return k < 0 ? stored_alpha : stored_alpha * k;   /* < 0: opaque, unchanged */
}
```

#### `RenderObject_Mesh::AddAnimatedTextureValue`, with the `TextureInstance` setters (iPad 0x22cda4 ...)
A chore can animate a texture on one agent's mesh: move, scale, shear, rotate it (each around its
own origin), change its alpha, or swap it for another texture by name. It belongs to that agent,
not to the texture: six rain spheres share one texture with six different movements. The value's
kind is the top byte of its flags. Port: `src/engine/scene/chore_play.cpp` (`World::tex_xforms`).
```c
void add_animated_texture_value(TexInstance *ti, int kind, float v) {
    switch (kind) {
    case 0x11: ti->xlate_u = v; break;      case 0x12: ti->xlate_v = v; break;
    case 0x13: ti->scale_u = v; break;      case 0x14: ti->scale_v = v; break;
    case 0x18: ti->shear_u = v; break;      case 0x19: ti->shear_v = v; break;
    case 0x15: ti->rotate_deg = v; break;   case 0x16: ti->alpha = v; break;
    case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: set_origin(ti, kind, v); break;
    }
}
```

#### `T3EffectTexturesInterface::SetTextureMatrix` (iPad 0x3faba8)
Builds the texture's 2 x 2 matrix plus offset from those values: scaled about the scale origin,
sheared about the shear origin, rotated about the rotate origin, then moved (the order as far as
the decompiled maths shows). Port: `src/engine/scene/chore_play.cpp`.
```c
Mat2x3 texture_matrix(const TexInstance *t) {
    Mat2x3 m = mat_translate(t->xlate_u, t->xlate_v);
    m = mat_mul(m, about(t->rot_origin,   mat_rotate(t->rotate_deg * PI / 180)));
    m = mat_mul(m, about(t->shear_origin, mat_shear(t->shear_u, t->shear_v)));
    m = mat_mul(m, about(t->scale_origin, mat_scale(t->scale_u, t->scale_v)));
    return m;                          /* uv' = M uv + offset */
}
```

#### `LightInstance::GetFinalLinearColor` (iPad 0xa87ec)
A light's colour: "Light Color" (made linear first when a global switch is on) times "Light
Intensity", times the dimmer unless told not to. No other scaling: intensities of 100 or more are
used as they are. Port: `src/engine/render/renderer.cpp`.
```c
Color light_final_color(const Light *l, bool apply_dimmer) {
    Color c = linear_switch ? srgb_to_linear(l->color) : l->color;
    c = color_scale(c, l->intensity);
    if (apply_dimmer) c = color_scale(c, l->dimmer);
    c.a = l->alpha;
    return c;
}
```

#### `LightInstance::GetDirection` (iPad 0xa9100)
A directional light shines along its agent's forward direction (its rotation), not from its
position. The port's first try used the position. Port: `src/engine/render/renderer.cpp`.
```c
Vec3 light_direction(const Light *l) { return node_forward(agent_node(l->agent)); }
```

#### `T3EffectLightsInterface::SetLights` (iPad 0x3f5738), with `_SHClear` (iPad 0x3f4970) and `_SHProjectDirectionalLight` (iPad 0x3f52f8)
The iPad's lighting per drawn object: a soft "ambient" made of several numbers (spherical
harmonics) is cleared; every directional light of the object's group is folded into it (soft,
not a hard light-facing test); up to four point lights get slots, those with a partial weight
also folded into the soft term, the others lit per vertex with a squared fade by distance. Port:
`src/engine/render/renderer.cpp` (an approximation; the PC data uses the PC's simpler model).
```c
void set_lights(Object *o, LightGroup *g) {
    SH sh; sh_clear(&sh);
    for (Light *l = g->first; l; l = l->next)
        if (l->type == DIRECTIONAL)
            sh_add_directional(&sh, quat_unrotate(o->world.rot, light_direction(l)), light_final_color(l, true));
    Light *pts[4]; int n = find_lights(g, o, pts, 4);
    for (int i = 0; i < n; i++)
        if (point_weight(pts[i], o) < 1) sh_add_point(&sh, pts[i], o); else bind_point_light(i, pts[i]);
    bind_sh(&sh);
}
```

#### `LightGroup::FindLights` (iPad 0x31f5f4) and `FindLightLocalAmbient` (iPad 0x31f3dc)
Picks and sorts a group's lights for one object by position and reach, and picks an ambient light
near it. Lights are found per object per frame; the port caches them. Port:
`src/engine/render/renderer.cpp`.
```c
int find_lights(LightGroup *g, Object *o, Light **out, int max) {
    int n = 0;
    for (Light *l = g->first; l; l = l->next)
        if (l->type == POINT && vec_dist(light_pos(l), o->center) < l->max_distance + o->radius)
            out[n++] = l;
    sort_by_strength_at(out, n, o->center);
    return n < max ? n : max;
}
```

#### PC light parameter table (filled by PC 0x5f1cc0; names at PC 0x933600)
On the PC the shaders get one ambient colour, one directional light and three point lights; this
code fills the table of their parameter names. The code that picks a group's lights for them was
not found. Port: `src/engine/render/renderer.cpp` (`set_lights_pc`: the strongest directional
light in its slot, the three strongest point lights).
```c
void set_lights_pc(Object *o, LightGroup *g) {
    Color ambient = sum_ambient_lights(g);
    Light *dir = strongest_directional(g);
    Light *pts[3]; int n = strongest_points(g, o, pts, 3);
    shader_set(P_AMBIENT, ambient);
    shader_set_dir(P_LIGHT_DIR_COLOR, P_LIGHT_DIR_DIRECTION, dir);
    for (int i = 0; i < n; i++) shader_set_point(i, pts[i]);
}
```

#### `T3AfterEffectManager::PrepareActiveEffectsList` and `T3AfterEffectBufferManager::GetGaussBufferSize` (iPad, addresses not noted)
After-effects drawn over the finished picture. The iPad code would switch on depth of field when
the camera asks for it, but the iPad ships no blur shaders, so it never draws it; the port's
depth of field follows the PC's shaders. The blur buffer is square: a quarter of the screen's
long side, rounded up to 128, 256 or 512. Port: `src/engine/render/dof.cpp`.
```c
int gauss_buffer_size(int w, int h) {
    int want = (w > h ? w : h) / 4;
    return want <= 128 ? 128 : want <= 256 ? 256 : 512;
}
```

#### PC selection dimming: amount store (PC 0x68a8e0 -> 0x46b710), per-agent flag (PC 0x68b350), effect switch (PC 0x46bc60)
Holding the hotspot key darkens the picture except the objects you can use. On the PC the amount
is kept in a global, each usable agent's render object gets a flag, and the after-effects put a
darkening effect in place of the glow's last step (the iPad's versions are empty). Port:
`src/engine/script/api_misc.cpp`, `render/glow.cpp` (`World::select_dim`).
```c
Color dim_selection(Color scene, float mask, float amount) {
    Color dark = color_scale(scene, 0.2f);
    return color_lerp(scene, color_lerp(dark, scene, mask), amount);
}
```

#### `VTypeToGLenum` (iPad 0x24bed4), with `AddVertexComponent`
Reads a mesh's vertex layout: slot 0 position, 1 texture coordinate, 2 normal, 3 weights, 5
colour (one number: the vertex alpha), 7 tangent, 9 lightmap coordinate; the stored number types
1 float, 2 byte, 3 unsigned byte, 4 short, 5 unsigned short. Port: `src/engine/render/mesh.cpp`.
```c
GLenum vtype_to_gl(int t) {
    switch (t) {
    case 1: return GL_FLOAT;  case 2: return GL_BYTE;  case 3: return GL_UNSIGNED_BYTE;
    case 4: return GL_SHORT;  case 5: return GL_UNSIGNED_SHORT;
    default: return 0;
    }
}
```

### Resources, files and saves

Almost every data file of the game is a "meta stream": a list of the classes it contains,
then the objects, each written member by member. Most classes are read by one general rule; the
entries below are the ones the project had to read in detail.

#### `MetaStream::Open` (iPad, address not noted)
Opens a data file: the tag "ERTM", a class count, then for each class its name's hash and its
layout version. Beyond that, behaviour not written down; the port refuses more than 1,000
classes. Port: `src/engine/meta/meta.cpp`.
```c
bool meta_open(Reader *r) {
    if (!read_tag(r, "ERTM")) return false;
    uint32_t n = read_u32(r);
    if (n > 1000) return false;
    for (uint32_t i = 0; i < n; i++) { r->classes[i].hash = read_u64(r); r->classes[i].version = read_u32(r); }
    return true;
}
```

#### `Meta::MetaOperation_Serialize` (iPad 0x1e99cc)
The general rule for reading an object: its members in order. A member is skipped when its type
or the member is marked "not written"; otherwise it is wrapped in a size block, except for small
plain types (whole numbers, decimals, true/false, flags, Symbols). The member lists were taken
from the program by running its own set-up code in an emulator. Port: `src/engine/meta/meta.cpp`.
```c
void read_object(Reader *r, const ClassDesc *c, void *obj) {
    for (const Member *m = c->members; m; m = m->next) {
        int f = m->flags | m->type->flags;
        if (f & 1) continue;                       /* not written */
        if (f & 2) read_value(r, m->type, member_ptr(obj, m));
        else { begin_block(r); read_value(r, m->type, member_ptr(obj, m)); end_block(r); }
    }
}
```

#### `Meta::MetaSerialize_InitializeIntrinsics` (iPad 0x1e9480)
Sets up the readers of the basic types (whole numbers of each size, decimals, true/false,
strings); enumerations are stored as whole numbers. Port: `src/engine/meta/meta.cpp`.
```c
static const Prim prims[] = {
    {"int", 4, 'i'}, {"unsigned int", 4, 'u'}, {"long", 4, 'i'}, {"float", 4, 'f'},
    {"double", 8, 'f'}, {"bool", 1, 'b'}, {"unsigned char", 1, 'u'}, {"__int64", 8, 'i'} };
```

#### `MetaStream::serialize_bool` (iPad 0xb72a0)
True / false is stored as the **character** '0' or '1', not as 0 or 1. The first reader took
every stored false ('0' is not zero) as true. Port: `src/engine/meta/meta.cpp`.
```c
bool read_bool(Reader *r) { return read_u8(r) == '1'; }
```

#### `MetaStream::BeginBlock` / `EndBlock` (iPad 0x1ec628 / 0x1ebfe8)
A block starts with its size in bytes, counting the 4 bytes of the size itself; a reader can
skip a block it does not understand. Port: `src/engine/meta/meta.cpp`.
```c
size_t begin_block(Reader *r) { size_t start = r->pos; uint32_t size = read_u32(r); return start + size; }
void   end_block(Reader *r, size_t end) { r->pos = end; }
```

#### `Symbol::MetaOperation_Serialize` (iPad 0x10e250)
A Symbol (a name used as a key) is stored as its 64-bit hash (CRC-64 of the lower-case name),
then a text that is empty in the shipped files. Port: `src/engine/meta/meta.cpp`.
```c
uint64_t read_symbol(Reader *r) {
    uint64_t hash = read_u64(r);
    uint32_t len = read_u32(r); skip(r, len);      /* debug text, empty */
    return hash;
}
```

#### `HandleBase::MetaOperation_Serialize` (iPad 0x202a84)
A reference to another file is stored as its file name. Port: `src/engine/meta/meta_anim.cpp`.
```c
void read_handle(Reader *r, char *file_name) { read_string(r, file_name); }
```

#### `Vector3::MetaOperation_Serialize` (iPad 0x11e6e8) and `Quaternion` (iPad 0x11d870)
Just the numbers, with no blocks. Port: `src/engine/meta/meta.cpp`.
```c
Vec3 read_vec3(Reader *r) { Vec3 v; v.x = read_f32(r); v.y = read_f32(r); v.z = read_f32(r); return v; }
Quat read_quat(Reader *r) { Quat q; q.x = read_f32(r); q.y = read_f32(r); q.z = read_f32(r); q.w = read_f32(r); return q; }
```

#### `Scene::MetaOperation_Serialize` (iPad 0x32908c), with `LinkedList<Scene::AgentInfo>::OwnerSerialize` (iPad 0x32fa5c) and the AgentInfo reader (iPad 0x326f28)
A scene file: its members, then a block with the number of agents and, for each, its name and
property set. This order is the order scripts see a scene's agents in. Port:
`src/engine/meta/meta.cpp`.
```c
void read_scene(Reader *r, Scene *s) {
    read_object(r, scene_class, s);
    size_t end = begin_block(r);
    int n = read_i32(r);
    for (int i = 0; i < n; i++) {
        AgentInfo *ai = add_info(s);
        read_string_member(r, ai->name);
        read_property_set(r, ai->props);
    }
    end_block(r, end);
}
```

#### `Chore::MetaOperation_Serialize` (iPad 0x205788), `ChoreResource` (iPad 0x2113e0), `ChoreAgent` (iPad 0x20b714)
A chore file: its members (name, length, counts ...), then each resource and each agent entry,
with no block around them. A resource holds its control animation (time and strength curves) and,
when embedded, an object of its own (often a look-at, read like an animation). Port:
`src/engine/meta/meta_anim.cpp`.
```c
void read_chore(Reader *r, Chore *ch) {
    read_object(r, chore_class, ch);
    for (int i = 0; i < ch->resource_count; i++) {
        ChoreResource *res = &ch->resources[i];
        read_object(r, chore_resource_class, res);   /* includes the control animation */
        if (res->embedded) read_embedded_object(r, res);
    }
    for (int i = 0; i < ch->agent_count; i++) read_object(r, chore_agent_class, &ch->agents[i]);
}
```

#### `DependencyLoader<true>::MetaOperation_Serialize` (iPad 0xbe5e0), with `ReadHeapObjPtrToBase<DCArray<String>>` (iPad 0xb7744)
An optional list of files a chore depends on: a true/false, and when true the list's class name
and the list. No chapter 1 chore has one. Port: `src/engine/meta/meta_anim.cpp`.
```c
void read_dependencies(Reader *r, StringList *out) {
    if (!read_bool(r)) return;
    read_symbol(r);                    /* the list's class, e.g. DCArray<String> */
    read_string_list(r, out);
}
```

#### `Animation::MetaOperation_Serialize` (iPad 0x1f139c)
An animation file: its members, then a block with the values grouped by class (count and flags
per class), each value's flags, and each value's name (as Symbols, or packed bits). Every chapter
1 animation is version 4. Port: `src/engine/meta/meta_anim.cpp`.
```c
void read_animation(Reader *r, Animation *a) {
    read_object(r, animation_class, a);
    size_t end = begin_block(r);
    int nvalues = read_i32(r);
    read_i32(r);                                   /* buffer size (version 4) */
    int ntypes = read_i32(r);
    for (int t = 0; t < ntypes; t++) {
        Symbol cls = read_symbol(r); int n = read_u16(r); read_u16(r);
        for (int i = 0; i < n; i++) read_anim_value(r, cls, add_value(a));
    }
    for (int i = 0; i < nvalues; i++) a->values[i].flags = read_i32(r);
    read_value_names(r, a, nvalues);
    end_block(r, end);
}
```

#### `AnimationValueInterfaceBase::SerializeIn` (iPad 0xc7dbc), with the compressed classes' readers (`CompressedTransformKeys` 0x1fdb08, `CompressedQuaternionKeys2` 0x1fc394, `CompressedVector3Keys2` 0x1feecc, `CompressedPhonemeKeys` 0x1fb92c, time keys 0x1fd590, `CompressedVertexPositionKeys` / `NormalKeys` 0x200630 / 0x1ffc2c, `CompressedKeys<T>` 0x42f630 ...)
Each animated value reads itself. The packed kinds store a size (1 byte, or 0xff and 2 bytes)
and the packed bits, then their times the same way; `CompressedKeys<T>` stores a count, then
value-and-time pairs, then 2-bit curve modes; for true/false values there the byte is a real 0
or 1. Port: `src/engine/meta/meta_anim.cpp`.
```c
void read_packed_buffer(Reader *r, Buffer *out) {
    uint32_t size = read_u8(r);
    if (size == 0xff) size = read_u16(r);
    read_bytes(r, out, size);
}
void read_compressed_transform(Reader *r, PackedValue *v) {
    read_packed_buffer(r, &v->keys);
    read_packed_buffer(r, &v->times);
}
```

#### `KeyFramedValueSerializer` (iPad 0x1f7248), `SingleValue<Transform>` (iPad 0xc7b9c), `SingleVector3Value` (iPad 0x2014f4)
Keyed curves use the general layout; a single value is just the value; a single 3-number value is
a 4-byte code, where 0xffffffff means "three plain numbers follow", else the code itself is a
packed value. Port: `src/engine/meta/meta_anim.cpp`.
```c
Vec3 read_single_vec3(Reader *r) {
    uint32_t code = read_u32(r);
    if (code == 0xffffffff) return read_vec3(r);
    return unpack_vec3(code);
}
```

#### `Procedural_LookAt` reader (iPad 0x1f7880)
The look-at objects embedded in 844 chore resources are stored exactly like an animation. Port:
`src/engine/meta/meta_anim.cpp`.
```c
void read_look_at(Reader *r, LookAt *l) { read_animation(r, &l->as_animation); }
```

#### `MetaClassDescription_Typed<Skeleton>::GetMetaClassDescription` (iPad 0x64bf0), and the same for `UID::Generator` (iPad 0x10fcf8), `DlgObjID` (iPad 0x16f90c), `LocalizeInfo` (iPad 0x16fb54)
These classes build their member list inside this function, so the automatic list taken from
the program had none for them; they were added by hand: a skeleton is one list of bone entries,
the generator one whole number, the object id one Symbol, the localize info one set of flags.
Port: `src/engine/meta/meta_anim.cpp`, `meta/meta_dialog.cpp`.
```c
void add_hand_made_members(void) {
    add_member("Skeleton", "mEntries", "DCArray<Skeleton::Entry>");
    add_member("UID::Generator", "miNextUniqueID", "int");
    add_member("DlgObjID", "mID", "Symbol");
    add_member("LocalizeInfo", "mFlags", "Flags");
}
```

#### `DialogResource::MetaOperation_Serialize` (iPad 0x2a9ef0), with `ReadDialogElems<T>` (iPad 0x2ae378)
A `.dlg` dialog file: its members, six counts (dialogs, branches, items, exchanges, lines,
texts), then for each kind the ids and then the elements. Note: in this build `.dlg` is this
class and `.dlog` the newer one, the other way round from what the tools assumed. Port:
`src/engine/meta/meta_dialog.cpp`.
```c
void read_dialog_resource(Reader *r, DialogResource *d) {
    read_object(r, dialog_resource_class, d);
    int counts[6]; for (int k = 0; k < 6; k++) counts[k] = read_i32(r);
    for (int k = 0; k < 6; k++) {
        int *ids = read_i32_array(r, counts[k]);
        for (int i = 0; i < counts[k]; i++) read_dialog_element(r, k, ids[i], d);
    }
}
```

#### `DialogBase::MetaOperation_Serialize` (iPad 0x27ec28)
The common part of every dialog element: its members, then a rule when flag bit 0 is set, then a
list of style-guide references when it has any. Port: `src/engine/meta/meta_dialog.cpp`.
```c
void read_dialog_base(Reader *r, DialogBase *b) {
    read_object(r, dialog_base_class, b);
    if (b->flags & 1) read_object(r, rule_class, &b->rule);
    if (b->has_style_guides) read_style_guide_refs(r, b);
}
```

#### Dialog elements read by the general rule (iPad: `DialogBranch` 0x280f54, `DialogExchange` 0x28d460, `DialogItem` 0x298944, `DialogLine` 0x2a16b0, `Rule` 0x3326b4, `StyleGuideRef` 0x25ecdc, `LanguageDB` 0x3c558c, `LanguageDatabase` 0x3bf3b4, `LanguageResource` 0x3c0320, `LanguageResourceProxy` 0x3c5178, `TaskOwner` 0x417cd0, `DlgNode` 0x2ffa38, `DlgNodeChore` 0x3035bc, `DlgObjectPropsOwner` 0x2d300c)
Each has a reader of its own in the program, but it only adds bookkeeping to the general rule, so
the port reads them all with the general rule. Port: `src/engine/meta/meta_dialog.cpp`.
```c
void read_plain_dialog_class(Reader *r, const ClassDesc *c, void *obj) { read_object(r, c, obj); }
```

#### `NoteCollection` (iPad 0x41aeb8) and `Note` (iPad 0x418110) readers
Editor notes (author, date, category, text) that were left in the shipped files: a collection is
its members plus a count and the notes; a note is its members plus a count and its entries. Port:
`src/engine/meta/meta_dialog.cpp`.
```c
void read_note(Reader *r, Note *n) {
    read_object(r, note_class, n);
    int count = read_i32(r);
    for (int i = 0; i < count; i++) read_object(r, note_entry_class, add_entry(n));
}
```

#### `Dlg` (iPad 0x2b54b4), `DlgChildSet` (iPad 0x2bee98), `DlgConditionSet` (iPad 0x2bfcac), with `ReadHeapObjPtrToBase<T>` (iPad 0x2b7680)
The newer dialog format (`.dlog`, two files in chapter 1): folders, then nodes. Nodes, children
and conditions are stored with the name of their actual class first, then the object. Port:
`src/engine/meta/meta_dialog.cpp`.
```c
void *read_heap_object(Reader *r) {
    Symbol cls = read_symbol(r);                  /* the actual class */
    void *obj = new_object_of(cls);
    read_object(r, class_by_hash(cls), obj);
    return obj;
}
```

#### `DlgObjectProps` (iPad 0x2d2bdc / 0x2d2808), `DlgVisibilityConditions` (iPad 0x2d6d44), `DlgNodeExchange` (iPad 0x3056cc)
Parts of the newer format: a property set for each of flags 1, 2 and 4; a rule when flag bit 0
is set; a note collection and / or a line collection by the node's flags. Port:
`src/engine/meta/meta_dialog.cpp`.
```c
void read_dlg_object_props(Reader *r, DlgObjectProps *p) {
    read_object(r, dlg_object_props_class, p);
    for (int bit = 1; bit <= 4; bit <<= 1)
        if (p->flags & bit) read_property_set(r, &p->sets[bit >> 1]);
}
```

#### `D3DMesh::MetaOperation_Serialize` (iPad 0x2475bc)
A model file: its members, then by its flags the index buffer and the vertex buffers, in a fixed
order. Chapter 1 models use one combined vertex buffer (skinned ones a second for positions,
normals and weights). Port: `src/engine/meta/meta_render.cpp`.
```c
void read_mesh(Reader *r, Mesh *m) {
    read_object(r, mesh_class, m);
    if (m->flags & 1) read_index_buffer(r, &m->indices);
    static const unsigned order[] = {0x20, 0x800, 8, 0x200000, 0x400000};
    for (int i = 0; i < 5; i++)
        if ((m->flags & order[i]) && stream_present(m, order[i]))
            read_vertex_buffer(r, add_stream(m, order[i]));
}
```

#### `D3DMesh::TriangleSet::MetaOperation_Serialize` (iPad 0x246750)
One part of a model (a range of triangles with its textures and blend mode): its members, a
text, a second text when an old flag is set, and a search tree when it has one (none in chapter
1). Port: `src/engine/meta/meta_render.cpp`.
```c
void read_triangle_set(Reader *r, TriSet *t) {
    read_object(r, triangle_set_class, t);
    read_string(r, t->shader_name);
    if (t->has_pixel_shader_old) read_string(r, t->pixel_shader_name);
}
```

#### `T3IndexBuffer::Serialize` (iPad 0x24469c) and `Decompress` (iPad 0x24443c), with `BitBufferReadOffset` (iPad 0x24062c)
Triangle corner lists, all compressed in chapter 1: the first index, a byte count, then runs of
changes (a 4-bit width, a 7-bit count, then that many sign-and-size changes), each added to the
previous index. Bits are read from the lowest bit of each byte up. Port:
`src/engine/meta/meta_render.cpp`.
```c
void decompress_indices(BitReader *br, uint16_t first, uint16_t *out, int n) {
    int k = 0; out[k++] = first;
    while (k < n) {
        int width = read_bits(br, 4), count = read_bits(br, 7);
        for (int i = 0; i < count && k < n; i++) {
            int neg = read_bits(br, 1), mag = read_bits(br, width);
            out[k] = out[k - 1] + (neg ? -mag : mag); k++;
        }
    }
}
```

#### `PositionDecompress` (iPad 0x240758)
Reads separately compressed vertex positions. No chapter 1 model uses that form, so it was not
followed further: behaviour not written down.

#### `T3VertexBuffer::Serialize` (iPad 0x24bffc)
A vertex buffer: its members (count, size of one vertex, type), then the raw bytes. Port:
`src/engine/meta/meta_render.cpp`.
```c
void read_vertex_buffer(Reader *r, VertexBuffer *vb) {
    read_object(r, vertex_buffer_class, vb);
    read_bytes(r, &vb->data, vb->num_verts * vb->vert_size);
}
```

#### `T3Texture::MetaOperation_Serialize` (iPad 0xe8108)
A texture file: its members, then by its format flags some old data the game skips, the picture
itself as a PVR file (PVRTC 2 or 4 bits per pixel, or 16-bit colours), and nested textures. The
Vita's graphics chip reads PVRTC as it is; the PC port decodes it. Port:
`src/engine/meta/meta_render.cpp`, `render/texture.cpp`.
```c
void read_texture(Reader *r, Texture *t) {
    read_object(r, texture_class, t);
    if (t->has_texture_data) skip_sized(r);
    if ((t->formats & 2) && t->tpl_size > 0) skip(r, t->tpl_size);
    if (t->formats & 0x400) read_sized(r, &t->pvr_file);
    if (t->formats & 0x08) read_texture(r, add_sub(t));   /* nested textures */
    if (t->formats & 0x20) read_texture(r, add_sub(t));
    if (t->formats & 0x10) read_texture(r, add_sub(t));
}
```

#### `ToolProps::MetaOperation_Serialize` (iPad 0x4050f8)
Editor settings inside a texture: a true/false, and when true a property set that the game reads
and throws away. Port: `src/engine/meta/meta_render.cpp`.
```c
void read_tool_props(Reader *r) { if (read_bool(r)) { Props junk; read_property_set(r, &junk); } }
```

#### Style readers: `ActingOverridablePropOwner` (iPad 0x24fe94), `StyleGuide` (iPad 0x26010c), `ActingPaletteClass` (iPad 0x2587ac), `ActingPalette` (iPad 0x253140), and the pointer-list reader (iPad 0x18b310)
The mood files (`.style`): an optional marker 0xBEEFF00D with flags, then (unless flag 1) a
property set of overridable values; a style guide's members, then its moods when flag bit 1 is
set; a mood's palettes and groups; a palette's resources. A list of pointers stores the objects
themselves. Port: `src/engine/meta/meta.cpp`.
```c
void read_overridable_owner(Reader *r, Owner *o) {
    if (peek_u32(r) == 0xBEEFF00D) { read_u32(r); o->flags = read_u32(r); }
    if (!(o->flags & 1)) read_property_set(r, &o->values);
}
void read_style_guide(Reader *r, StyleGuide *g) {
    read_object(r, style_guide_class, g);
    if (g->flags & 2) { int n = read_i32(r); for (int i = 0; i < n; i++) read_palette_class(r, add_class(g)); }
}
```

#### PC readers: D3DMesh (PC 0x5cc020), vertex data (PC 0x5c0410), compressed vertex forms (PC 0x75ef30 / 0x75f040 / 0x75f7c0), index buffer (PC 0x772f30)
The PC model format differs from the iPad's: after the members, the index buffer, then one
vertex buffer per stream in a fixed order (positions, normals, weights, bone numbers, texture
coordinates, tangents, colours, smooth normals), each with raw bytes. The compressed forms are
not used by chapter 1. Port: `src/engine/meta/meta_render.cpp` (`d3dmesh_pc`).
```c
void read_mesh_pc(Reader *r, Mesh *m) {
    read_object(r, mesh_class_pc, m);
    if (m->flags & 1) read_index_buffer(r, &m->indices);
    static const unsigned order[] = {2, 4, 0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x400, 0x800, 8};
    for (int i = 0; i < 11; i++)
        if ((m->flags & order[i]) && stream_wanted(m, order[i]))
            read_vertex_buffer(r, add_stream(m, order[i]));     /* raw bytes */
}
```

#### PC readers: T3Texture (PC 0x5893b0), with the DDS loader (PC 0x5b8790)
A PC texture: its members, then a DDS picture (handed to Direct3D; decrypted first when marked
encrypted), then other optional data by its format flags, and nested textures. Port:
`src/engine/meta/meta_render.cpp`.
```c
void read_texture_pc(Reader *r, Texture *t) {
    read_object(r, texture_class_pc, t);
    if (t->has_texture_data) { read_sized(r, &t->dds); if (t->encrypted) decrypt(&t->dds); }
    read_optional_parts_by_flags(r, t);      /* Tpl, JPEG, nested textures ... */
}
```

#### PC class description builders (PC 0x4a12c0 mesh, 0x429a30 texture, 0x4fa240 style guide, 0x512290 / 0x5126b0 acting classes, 0x50fed0 ActingPaletteClass reader) and basic type getters (PC 0x42aeb0 int, 0x628440 float, 0x628480 bool, 0x427a20 unsigned int, 0x5b35d0 unsigned long, 0x40c300 64-bit)
The PC program builds each class's member list in code, as the iPad's does, but without names
for the functions. A tool walks these builders' member records (name, offset, flags, next, type)
to get the PC layouts that differ from the iPad's (meshes, textures, some style classes). Port:
`src/engine/meta/meta_schema_pc.inc` (made by `tools/ghidra/pc_layouts.py`).
```c
typedef struct MemberRec { const char *name; int offset; int flags; struct MemberRec *next; TypeGetter type; } MemberRec;
void collect_members(const MemberRec *first, ClassLayout *out) {
    for (const MemberRec *m = first; m; m = m->next) add_layout_member(out, m->name, m->offset, m->flags, m->type());
}
```

#### `SaveLoadManager::Save` (iPad 0x33a6b0)
What a save game holds: no Lua at all. The script to start again (the last one DoLoad ran), every
agent described by a scene file (place, rotation, attachment; not "transient" ones), and every
property set marked for saving that has keys (not those marked "don't save"). The game keeps its
progress in properties, and the chapter script reads them when it runs again. Port:
`src/engine/save/save_load.cpp` (its own file format).
```c
void save_game(const char *name) {
    SaveFile f = open_save(with_extension(name, ".save"));
    write_string(&f, most_recent_file);
    for (Agent *a = all_agents; a; a = a->next_global)
        if (scene_file_describes(a) && !is_transient(a)) write_agent_place(&f, a);
    for (Props *p = all_props; p; p = p->next)
        if ((p->flags & 0x10) && !(p->flags & 0x200) && props_key_count(p)) write_props(&f, p);
    close_save(&f);
}
```

#### `SaveLoadManager::Load` (iPad 0x338eb0) and `SaveLoadManager::Update` (iPad 0x339d1c)
LoadGame and NewGame only write the request down. At the start of the next frame (before the
scripts) everything goes: dialogs, scenes, the Lua state, run-time property sets, controllers,
the file cache; then the saved sets are put back and the script starts again with `loaded` set
to true (for a load). A new game is the same with a script name. Port:
`src/engine/save/save_load.cpp`.
```c
void save_load_update(void) {
    if (!request[0]) return;
    dialog_stop_all(); shutdown_all_scenes(); script_shutdown();
    clear_runtime_properties(); stop_all_controllers(); cache_flush_all();
    bool is_save = !has_extension(request, ".lua");
    const char *script = is_save ? restore_saved_sets(request) : request;
    script_request_load(script, is_save);
    request[0] = 0;
}
```

#### `SaveLoadManager::RestoreAgents` (iPad 0x338ed0)
At the end of agent set-up, each saved agent gets its place and attachment back, once. Port:
`src/engine/save/save_load.cpp` (`restore_agents`).
```c
void restore_saved_agents(void) {
    for (SavedAgent *s = saved_agents; s; s = s->next)
        if (!s->done && (s->agent = find_agent(s->name))) {
            s->agent->local = s->place;
            if (s->parent[0]) node_attach(agent_node(s->agent), agent_node(find_agent(s->parent)), false);
            s->done = true;
        }
}
```

#### `SaveLoadManager::GetRuntimeProperties` (iPad 0x33938c), `ClearRuntimeProperties` (iPad 0x339878), and `ObjCacheMgr::FlushAll` (iPad, address not noted)
Run-time property sets are made on first use; at a new game or load they are all thrown away,
and so are the loaded `.prop` files (read again when next used). The preferences, the player's
own files and the scene files' sets stay. This changed one call to match the PC game after a new
game. Port: `src/engine/props/property_set.cpp` (`PropCache::flush`).
```c
void cache_flush_all(void) {
    for (Props *p = all_props, *next; p; p = next) {
        next = p->next;
        if (p->origin == ORIGIN_FILE || p->origin == ORIGIN_RUNTIME) props_free(p);
    }
}
```

#### `PropertySet::ImportKeysValuesAndParents` (iPad, address not noted)
When a save is loaded, a `.prop` file that was saved gets the saved keys and parents put into
it. Port: `src/engine/save/save_load.cpp`.
```c
void import_keys(Props *dst, const Props *saved) {
    for (int i = 0; i < saved->key_count; i++) props_set_local(dst, saved->keys[i], &saved->values[i]);
    copy_parents(dst, saved);
}
```

#### `Scene::RestoreAgentToInitial` (iPad 0x323e54)
Puts an agent back as its scene file describes it: flag 1 its starting place, rotation and
attachment; flag 2 its starting visibility. Until it worked, the ship stayed where the opening
left it. Port: `src/engine/save/save_load.cpp` (`restore_to_initial`).
```c
void restore_agent_to_initial(Agent *a, unsigned flags) {
    Props *p = scene_info_props(a);
    if (flags & 1) {
        a->local.trans = props_get_vec3(p, "Scene: Start Position");
        a->local.rot   = props_get_quat(p, "Scene: Start Quaterion");
        reattach_as_scene_says(a, p);
    }
    if (flags & 2) agent_set_visible(a, props_get_bool_or(p, "Scene: Start Visibility", true));
}
```

### Input

#### `InputMapper::ProcessEvents` (iPad 0x215000)
Once a frame, before the scripts: newly switched-on input maps first see a "roll on" of the
agent under the cursor; when the agent under the cursor changes, "roll off" and "roll on"; then
every queued event goes to every active map. Port: `src/engine/input/input.cpp`.
```c
void input_process_events(void) {
    for (InputMap *m = take_newly_active(); m; m = m->next_new) send_roll(m, agent_under_cursor, ROLL_ON);
    Agent *now = agent_at_screen_pos(cursor_x, cursor_y);
    if (now != last_hover) { send_roll_all(last_hover, ROLL_OFF); send_roll_all(now, ROLL_ON); last_hover = now; }
    for (Event *e = take_queued_events(); e; e = e->next)
        for (InputMap *m = active_maps; m; m = m->next) input_map_process_event(m, e);
}
```

#### `InputMapper::ProcessEvent` (iPad 0x214198), with `PushInputEvent` (iPad 0x3b44d4) and `PushInputEventToHandler` (iPad 0x3b3f04)
When an event's code and kind (press / release) match an entry of the map, its script function
runs as a new thread with an event table (code, type, x, y, controller, agent, agentName); in the
function name "<AGENT>" is replaced by the agent's name (spaces as underscores). Handler tables
get `handler[fn](handler, event)`. Port: `src/engine/input/input.cpp`.
```c
void input_map_process_event(InputMap *m, const Event *e) {
    for (int i = 0; i < m->entry_count; i++) {
        MapEntry *en = &m->entries[i];
        if (en->code != e->code || en->type != e->type) continue;
        char fn[256]; replace(fn, en->function, "<AGENT>", underscored(e->agent_name));
        if (m->handler_count == 0) run_function_with_event(fn, e);          /* new thread */
        else for (int h = 0; h < m->handler_count; h++) run_handler_method(m->handlers[h], fn, e);
    }
}
```

#### `InputMapper::SetActive` (iPad 0x21484c)
Switching a map on puts it on a pending list (active from the next ProcessEvents); switching it
off lets go of its functions and handler tables. Port: `src/engine/input/input.cpp`.
```c
void input_map_set_active(InputMap *m, bool on) {
    if (on) list_push(&newly_active, m);
    else { list_remove(&active_maps, m); release_functions(m); release_handlers(m); }
}
```

#### `GameWindow_PlayMode::OnMouseDown` / `OnMouseUp` (iPad 0x334f30 / 0x334d84) and `OnKeyDown` / `OnKeyUp` (iPad, addresses not noted)
A mouse button, a tap or a key from the system: the cursor moves to the point (for the mouse),
and the event is queued with the game-selectable agent under the cursor. That is why Enter picks
the dialog choice under the cursor. Port: `src/engine/input/input.cpp/.h` (`InputSystem`).
```c
void on_button(int code, int type, float x, float y) {
    cursor_x = x; cursor_y = y;
    queue_event(code, type, x, y, agent_at_screen_pos(x, y));
}
void on_key(int vk, int type) { queue_event(vk, type, cursor_x, cursor_y, agent_at_screen_pos(cursor_x, cursor_y)); }
```

#### `GameWindow::GetAgentAtScreenPos` (iPad, address not noted)
The game-selectable agent under a screen point (see FindSelectableObject). Port:
`src/engine/scene/selection.cpp`.
```c
Agent *agent_at_screen_pos(float x, float y) { return find_selectable_object(x, y, GAME_SELECTABLE_ONLY); }
```

#### `GameWindow::IsAgentUnderCursor` (iPad 0x335c24) and `IsAgentUnderDevicePos` (iPad 0x3355b8)
Whether this agent's own selectable box is under the cursor, not only the topmost one. The
inventory tab slides out when the cursor is over a trigger at the right edge; until this was
ported the tab never came out. Port: `src/engine/script/api_input.cpp`,
`scene/selection.cpp`.
```c
bool agent_under_cursor(Agent *a) { return selectable_beneath(a, cursor_x, cursor_y); }
```

#### `Selectable::FindSelectableObject` (iPad 0x264960), `Selectable::IsBeneathDevicePos` (iPad 0x264db4), `BoundingBox::CollideWithLine` (iPad, address not noted)
Picking: for every selectable agent that is shown, in a shown scene, and is not the camera
itself, the ray from the view camera through the point is taken into the agent's own frame and
tested against its box; a camera inside the box does not pick it. The winner is the one in the
highest-priority scene, then the nearest. Port: `src/engine/scene/selection.cpp`.
```c
Agent *find_selectable_object(float x, float y, int filter) {
    Agent *best = NULL; int best_prio = INT_MIN; float best_dist = INFINITY;
    for (Agent *a = selectables; a; a = a->next_selectable) {
        if (a->hidden || a->scene->hidden || is_scene_camera(a) || !passes(a, filter)) continue;
        Ray ray = ray_into_agent_frame(a, viewport_ray(scene_view_camera(a->scene), x, y));
        float d;
        if (box_contains(agent_box(a), ray.origin) || !box_hit(agent_box(a), ray, &d)) continue;
        int prio = scene_priority(a->scene);
        if (prio > best_prio || (prio == best_prio && d < best_dist)) { best = a; best_prio = prio; best_dist = d; }
    }
    return best;
}
```

#### `WinVKeyToInputCode` (iPad 0x41b4f8)
Turns a Windows key code into the game's input code: codes 1, 2 and 4 (the mouse buttons) become
768, 769 and 770; keys keep their code. The touch-stick drag script asks whether the left button
is held this way. Port: `src/engine/script/api_input.cpp`.
```c
int vkey_to_input_code(int vk) {
    switch (vk) { case 1: return 768; case 2: return 769; case 4: return 770; default: return vk; }
}
```

### Changes since 2026-12-18

Changes made to the port after the entries above were written. Each says what the original does and
what the port did before; every one has a `TOMI_...` switch (or a `.txt` file in the data folder) that
brings the earlier behaviour back, listed in [Switches reference](Switches-reference).

#### Chores, animations and poses
- **Animations count by their keys at every moment**, not inside their blocks (`PlaybackController` /
  `AnimationMixer` entries). The contribution key says how much an animation counts and the time key
  where in it; before the first key the first value holds, after the last the last one holds, at the
  animation's own priority. Against the real game's bones this brought Guybrush's error in the opening
  from 12 to 1 mm on average. At its very end a clip shows its last frame, not its first (256 animations
  of chapter 1 rest there, such as the risen idols). Switches: `TOMI_BY_BLOCKS`, `TOMI_END_WRAPS`.
- **Chores inside chores**: an inner chore's keyed values, texture values and places count for each use,
  up to three levels deep (the cannon's hit effect was never shown before). Keyed colours and vectors go
  from key to key as numbers do; a keyed model changes the model; the 40 clips that key "Render Axis
  Scale" change the size of what Guybrush takes out of his coat. Switches: `TOMI_NESTED_ONCE`,
  `TOMI_KEYS_HELD`, `TOMI_NO_ANIM_SCALE`.
- **"default" in a nested chore** stands for whoever the chore is played on, and in a chore inside a chore
  for the agent that lists it (`ChoreInst::GetRemappedAgentName`), also for its bone animations; the
  seven pirate characters share their moods this way. Switch: `TOMI_DEFAULT_LOST`.
- **Look-ats** of inner chores and of idles are used (the speakers look at each other), counted by their
  contribution keys; a higher look-at switches lower ones off on a bone, a head turns before the eyes in
  it. Switch: `TOMI_LOOKATS_OWN_ONLY`. Look-ats yield to the head animations of higher controllers, and
  look-ats with no target hold and switch lower ones off.
- **The priority a script gives decides whose pose is on top**: `ChorePlay(chore, p)` and
  `PlayAnimation(agent, clip, p)` use `p` for the pose before the clips' own priorities; the engine's own
  heights are not known, so -999 (a trigger's chore) is put just over the walk animator's idle. Positions
  of agents that hang on a character's bone are the place at that bone. Switches:
  `TOMI_NO_SCRIPT_PRIORITY`, `TOMI_NO_BONE_PLACES`; `TOMI_POSE_CHECK` reports when a character jumps.
- **A location change ends what animated the old location's agents** (chores and animations; sounds go
  on). Before, a looping chore found the new location's Guybrush by name and put him at the old place.
- **Agents a chore has not animated yet** hold the first frame of their next pose resource; idle chores
  place their agent by the animation's constant node value; no T-pose at an idle's loop start; every
  agent with a walk animation walks.

#### Walk animator and styles
- **`WalkAnimator::SetIdleAnimation` and the idle slots.** The walk animator plays three idles at once:
  "Walk Animation - Idle", "Walk Animation - Idle Face" and "Walk Animation - Eyes" (from
  `module_walk_animator.prop`). The side idles fade with a walk that switches them off. "Idle Force
  Start" gives the second an idle starts at. A walk that is a chore goes round over the chore's length,
  and the walking speed is read from the clip however its file stores it (Guybrush walks at 1.6 m/s and
  runs at 3.2). Switches: `TOMI_NO_SIDE_IDLES`, `TOMI_WALK_FACE_CUT`, `TOMI_WALK_CHORE_1S`,
  `TOMI_WALK_SPEED_SINGLE`, `TOMI_NO_FORCE_START`.
- **"User Idle 1" to "User Idle 5"** (`Style::StyleIdleChanged`): while the player chooses a line, a
  talk's waiting chore sets the speakers' "Style Idle" to one of these. They are no mood of the style
  guide; the agent's own property of that name says what to play. Before, the style system found no such
  mood and stopped the idle, so Nipperkin sat down at every choice. Switch: `TOMI_NO_USER_IDLES`.

#### Triggers, selection and scripts
- **`Trigger::UpdateTriggers`**: the trigger lists are kept between frames. They are rebuilt only when
  agents or inheritance change, with each agent's answer kept; before, they were rebuilt whenever any key
  was made anywhere (45 to 130 ms a frame on the Vita after arrivals). No triggers run in a scene's
  first frames.
- **Selectable** is one flag in the original, the property "Game Selectable". `AgentSetSelectable`
  writes it; before, the port kept a second flag, so the map's unlocked places and the jungle's idols
  could not be clicked. A save made before the change is read as intended. Switch:
  `TOMI_SELECTABLE_FLAG`.
- **Script handles**: a script's handle to a thread is its number, not its address; a closed scene's
  agents leave the scripts' object table (a reused address had given a new agent a dead handle, which
  made the map's effect scripts fail after several openings).
- **Cameras**: a chore's keyed view lasts only while it plays; navigation cameras without an animation
  look at their target (the dock's follow camera); a damping of 0 moves at once.
- **`WalkBoxes::FindPath`**: a point was read out of a list that had just grown (a wrong path or none,
  at random); fixed by copying the point first.

#### Sound
- **`Sound::SetController` and flags**: time sync (`ControllerDisableTimeSync`, flag 0x8000) and drift
  (`ControllerDrift`, flag 0x40000) work. In the real game a location change, which makes the Lua state
  anew, ends every sound a script started unless it drifts (music and ambience do). `SoundPlay`'s volume
  and fade-in are used as `LuaHelperPlaySound` does. A looping sound's drift is measured around the loop.
  Switches: `TOMI_NO_CONTROLLER_FLAGS`, `TOMI_KEEP_OLD_SOUNDS`, `TOMI_SOUNDPLAY_FULL`.
- **`SoundSystem::Update` cost**: a sound that cannot be heard is not unpacked, only its time goes on;
  short sounds (up to 1.3 MB of samples, 16 MB in all) keep their samples once played through; music
  files from 96 KB on are read and opened by a background thread; a sound's length is read from the
  file's first 4 KB. Switches: `TOMI_SOUND_UNPACK_SILENT`, `TOMI_SOUND_NO_KEEP`, `TOMI_HEAD_WHOLE`.

#### Drawing
- **Text backgrounds**: "Text Background" (a box in "Text Background Color", at least "Text Min Width" x
  "Text Min Height") is drawn. The game uses it as a sheet over the whole picture: fades to black, the
  white flash of the explosions, the dark behind the inventory and the menu, and the black of "To Be
  Continued in Chapter 2".
- **Text layers**: a text has a "Text Render Layer" (`RenderObject_Text` entries) and is drawn among its
  scene's parts by it, not last. This puts the Save & Load page's "story so far" under its overlay.
- **A part's own ambient colour** (`mAmbientColor`) is the part's ambient light when its light group has
  none of its own, as in the real game (48 parts: the finale's sea, LeChuck's beard, candle flames). The
  dark band on the finale's horizon is gone. Switch: `TOMI_NO_OWN_AMBIENT`.
- **Draw order**: opaque parts are drawn in the order their models and pictures were first asked for, as
  the original does; before, by graphics-library name and address, which differs when things are loaded
  ahead.
- **Texture and mesh work for the Vita**: the smaller sizes of compressed pictures are made from the
  blocks directly (a quarter to a fifth of the processor's work; same bytes, `TOMI_SLOW_MIPS`); compressed
  pictures are stored by the processor rather than copied by the graphics chip, which had refused some
  copies (the docks' broken background); pictures are handed to the chip only while it does not draw;
  parts of a model that differ only in their triangles go in one draw call (`TOMI_DRAW_EACH`); the
  drawing's list keeps what did not change between frames (`TOMI_DRAW_ANEW`); only values that differ are
  sent to the shaders (`TOMI_SEND_ALL`); a scene's lights are read again only when they changed; the
  Vita does not load relief pictures its shaders do not use (`TOMI_RELIEF_LOADED`). Timings are in
  [Vita performance](Vita-performance).

#### Loading and saving
- **Background work**: models and pictures that are shown later are loaded by the background thread
  instead of in the frame that first shows them (`TOMI_LOAD_WHEN_SHOWN`); the first words with someone
  and every line's start are made ready there too (`TOMI_NO_READY_CHORES`); a new place's files are read
  by a thread of their own beside the unpacking (`TOMI_READ_INLINE`); chunks of the archives that lie
  one behind the other come in one read of up to 512 KB (`TOMI_SMALL_READS`); the background thread reads
  only while nobody else does (`TOMI_READ_ANY_TURN`); the scripts' text stays in memory across a
  location change (`TOMI_SCRIPTS_READ_AGAIN`).
- **Loading screen**: it ends half a smooth second (frames under 70 ms) after the new place is drawn, or
  1.5 s after when no frame of the last half second took over 250 ms; the old place's things that the
  new place also uses stay loaded; a loading screen under which nothing loads ends by itself after 8 s.
  Seconds with the loading screen no longer count against Frame Rate "Auto".
- **Saving**: most of the work of a save is done before, not in the frame that saves. A save keeps the
  bone a thing hangs on, so an idol answers after loading a game saved next to it.
- **GPU wait**: the wait for the graphics chip polls the counter the chip writes at the end of each scene
  every 0.1 ms instead of sleeping on its signal (half-second freezes were seen with `sceGxmFinish`);
  after a second without the counter it asks `sceGxmFinish` after all.
- **Map hotspot key**: the key that shows the names of usable objects (the Vita's L, F4 on a PC) also
  names the places on the island's map.

### Other

Nothing left over: every named function in the notes fits one of the groups above. Left out on
purpose: the `lua...` functions of the script API (their own list), Direct3D's `CreateDevice` /
`Present` and FMOD's own functions (not the engine's; the oracle hooks the first two), and plain
data tables and global variables the notes give addresses for (such as the preferences' globals
or the key tables), which are not functions.

---

[Home](Home)
