/* The saves' background writer, the same for the PC and the Vita: plat_pc.c and plat_vita.c include this file after what it
 * needs of them - save_write_now and save_delete_now, later_lock / later_unlock, later_start (a thread that runs later_work; 0 = it does)
 * and later_join (until it has ended).
 *
 * What is to be written and the disk does not have yet stays here, and whoever reads a file, asks for one or lists them finds it here: nobody
 * waits for the memory card. Before, one write went on at a time and everything else waited for its end; and right after a save the game's
 * scripts look for the file that they just saved, and save the preferences. The game stood still for it at every save, 0.1 to 1.9 s
 * (a play-through on the Vita, play8, 2026-12-24: 15 saves). TOMI_SAVE_WAITS=1 (PC): as before.
 */
typedef struct { char name[64]; void *data; size_t bytes; } SaveLater;   /* data NULL: the file goes */
enum { kSaveLater = 16 };
static SaveLater g_later[kSaveLater];   /* in the order they came; the first is being done while g_later_on */
static int g_later_n, g_later_on;       /* (under the lock) */
static int g_later_made;                /* the thread was started and not joined yet (the callers') */

static void later_work(void)            /* the thread: until nothing is left */
{
    later_lock();
    while (g_later_n) {
        const SaveLater w = g_later[0];
        later_unlock();
        if (w.data ? save_write_now(w.name, w.data, w.bytes) : save_delete_now(w.name))
            plat_log(PLAT_LOG_ERROR, "SaveGame: cannot %s %s in %s (in the background)", w.data ? "write" : "delete", w.name, g_save_root);
        later_lock();
        free(g_later[0].data);
        memmove(g_later, g_later + 1, sizeof g_later[0] * (size_t)--g_later_n);
    }
    g_later_on = 0;
    later_unlock();
}

static int later_find(const char *name)  /* the last one of that name, -1: none (under the lock) */
{
    for (int i = g_later_n - 1; i >= 0; i--) if (!strcmp(g_later[i].name, name)) return i;
    return -1;
}

void plat_save_flush(void)
{
    if (!g_later_made) return;
    later_join();
    g_later_made = 0;
}

static void later_as_before(void) { if (getenv("TOMI_SAVE_WAITS")) plat_save_flush(); }

static void later_add(const char *name, void *data, size_t bytes)
{
    static int registered;
    if (!registered) { registered = 1; atexit(plat_save_flush); }   /* (a quit waits for the writer) */
    later_lock();
    int i = later_find(name);
    if (i > 0 || (i == 0 && !g_later_on)) {                          /* (not begun yet: the newer one in its place) */
        free(g_later[i].data);
    } else {
        if (g_later_n == kSaveLater) { later_unlock(); plat_save_flush(); later_lock(); }
        i = g_later_n++;
        snprintf(g_later[i].name, sizeof g_later[i].name, "%s", name);
    }
    g_later[i].data = data;
    g_later[i].bytes = bytes;
    const int start = !g_later_on;
    g_later_on = 1;
    later_unlock();
    if (!start) return;
    plat_save_flush();                                               /* (the thread before, which has ended) */
    if (later_start() == 0) g_later_made = 1;
    else later_work();                                               /* (none to be had: now) */
}

int plat_save_write(const char *name, const void *data, size_t bytes)
{
    later_lock();
    const int waits = later_find(name) >= 0;
    later_unlock();
    if (waits) plat_save_flush();
    return save_write_now(name, data, bytes);
}

int plat_save_write_async(const char *name, const void *data, size_t bytes)
{
    char path[PLAT_PATH_MAX];
    if (save_path(name, "", path, sizeof path)) return -1;
    later_as_before();
    void *copy = strlen(name) < sizeof g_later[0].name ? malloc(bytes ? bytes : 1) : NULL;
    if (!copy) return plat_save_write(name, data, bytes);
    memcpy(copy, data, bytes);
    later_add(name, copy, bytes);
    return 0;
}

/* what waits under that name: 1 - it is there (`out`, when given: a copy of it), 0 - it goes, -1 - nothing waits, see the disk */
static int later_has(const char *name, void **out, size_t *size_out)
{
    int r = -1;
    later_as_before();
    later_lock();
    const int i = later_find(name);
    if (i >= 0) {
        r = g_later[i].data != NULL;
        if (r && out) {
            *out = plat_alloc(g_later[i].bytes + 1);
            memcpy(*out, g_later[i].data, g_later[i].bytes);
            if (size_out) *size_out = g_later[i].bytes;
        }
    }
    later_unlock();
    return r;
}

/* for plat_save_list: the names that wait, each once - the disk's own of that name do not count */
typedef struct { char name[kSaveLater][64]; int there[kSaveLater]; int n; } LaterNames;
static void later_names(LaterNames *l)
{
    l->n = 0;
    later_as_before();
    later_lock();
    for (int i = 0; i < g_later_n; i++) {
        if (later_find(g_later[i].name) != i) continue;              /* (a later one of the same name) */
        memcpy(l->name[l->n], g_later[i].name, sizeof l->name[0]);
        l->there[l->n++] = g_later[i].data != NULL;
    }
    later_unlock();
}
static int later_named(const LaterNames *l, const char *name)
{
    for (int i = 0; i < l->n; i++) if (!strcmp(l->name[i], name)) return 1;
    return 0;
}
static int later_list(const LaterNames *l, void (*fn)(const char *name, void *user), void *user)
{
    int n = 0;
    for (int i = 0; i < l->n; i++)
        if (l->there[i] && save_root_of(l->name[i]) == (const char *)g_save_root) { fn(l->name[i], user); n++; }
    return n;
}
