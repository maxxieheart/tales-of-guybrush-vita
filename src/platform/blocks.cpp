// operator new and delete: each thread keeps the small blocks that it gives back, and takes its next ones from there.
//
// Everything that the game asks for in C++ came from the C library's one heap, behind its one lock (newlib's malloc, dlmalloc 2.6.5; two
// threads that meet there go through the kernel). The background reader asks for and gives back a million small blocks at a place (a chore taken
// apart is forty times its file), and a block of 512 bytes or more goes back into a list sorted by size that is walked from its largest: after
// some megabytes of animations had gone, thousands of gaps stood in those lists. While the reader walked them, the drawing and the update waited
// with each of their own requests, a few hundred a frame. A play-through on the Vita (play9, 2026-12-24): three seconds at 7 to 12 pictures a second after
// each time that old animations had made room, "idle apply" 72 ms instead of 3, "pose layers" 53 instead of 1; and 21 to 28 instead of 30
// pictures a second as long as a place's animations were read.
//
// Every block is an ordinary one of malloc's, so blocks may go from thread to thread, into libraries and back, and this can be switched on and off
// at any moment (plat_blocks_use). blocks-off.txt in the data folder, or TOMI_NO_BLOCKS=1: as before.
#include "blocks.h"

#include <cstdio>

#include "platform.h"

// (the memory checker and the thread checker have their own operator new. TOMI_BLOCKS_ANYWAY: these all the same, to check them;
// TOMI_NO_BLOCK_STORES: a build without any of this)
#if defined(TOMI_NO_BLOCK_STORES) || ((defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)) && !defined(TOMI_BLOCKS_ANYWAY))
extern "C" {
void plat_blocks_use(int) {}
void plat_blocks_keep(size_t) {}
void plat_blocks_give_back(void) {}
void plat_blocks_line(char *buf, size_t n) { if (n) buf[0] = 0; }
}
#else

#include <malloc.h>

#include <atomic>
#include <cstdlib>
#include <new>

#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#endif

namespace {

using namespace blocks;

struct Block { Block *next; };
struct Store {
    Block *first[kClasses];
    size_t bytes, most;                   // kept now; at most (0: kUsual)
    unsigned turn;                        // the class that makes room next
    uint32_t taken, asked, given;         // blocks: from here; from malloc; back to the heap, as there was no room
};
enum : size_t { kUsual = 1 << 20 };       // a thread's store, unless it asked for more (plat_blocks_keep)

std::atomic<bool> g_on{true};

#ifdef __vita__
// malloc's word before a block: its size, with the word, in the upper 29 bits (malloc_usable_size looks at the next block's as well)
inline size_t block_size(void *p) {
    asm("" : "+r"(p));   // (the compiler must not reason about what lies before a block of malloc's)
    return (((const uint32_t *)p)[-1] & ~7u) - 4;
}
bool as_expected() {
    static const size_t some[] = {1, 12, 13, 100, 508, 1000, 5000, 8188, 20000};
    for (size_t n : some) {
        void *p = malloc(n);
        const bool ok = p && block_size(p) == malloc_usable_size(p) && block_size(p) >= n;
        free(p);
        if (!ok) return false;
    }
    return true;
}

// Whose store: by the address of the thread's own storage (thread_local is a library call and a search there). A place in this list is never given
// up: a thread that gets the address of one that has ended goes on with its blocks
enum : unsigned { kStores = 32 };
Store g_stores[kStores];
std::atomic<uintptr_t> g_whose[kStores];
inline Store *mine() {
    const uintptr_t id = (uintptr_t)sceKernelGetTLSAddr(0x89);
    unsigned i = (unsigned)(id >> 11) % kStores;
    for (unsigned k = 0; k < kStores; k++, i = (i + 1) % kStores) {
        uintptr_t w = g_whose[i].load(std::memory_order_relaxed);
        if (w == id) return &g_stores[i];
        if (w) continue;
        if (!as_expected()) { g_on.store(false); return nullptr; }   // (another malloc: as before)
        if (g_whose[i].compare_exchange_strong(w, id)) return &g_stores[i];
    }
    return nullptr;
}
#else
#ifdef _WIN32
inline size_t block_size(void *p) { return _msize(p); }
#else
inline size_t block_size(void *p) { return malloc_usable_size(p); }
#endif
enum : unsigned { kStores = 64 };
Store g_stores[kStores];
std::atomic<int> g_taken[kStores];
struct Mine {   // (a thread's end: its store is another's then, with the blocks in it)
    Store *s = nullptr;
    bool asked = false;
    ~Mine() { if (s) { const size_t i = (size_t)(s - g_stores); s = nullptr; g_taken[i].store(0, std::memory_order_release); } }
};
thread_local Mine t_mine;
inline Store *mine() {
    Mine &m = t_mine;
    if (m.asked) return m.s;
    m.asked = true;
    if (getenv("TOMI_NO_BLOCKS")) g_on.store(false);
    for (unsigned i = 0; i < kStores; i++) {
        int free_one = 0;
        if (!g_taken[i].load(std::memory_order_relaxed) && g_taken[i].compare_exchange_strong(free_one, 1, std::memory_order_acquire)) return m.s = &g_stores[i];
    }
    return nullptr;
}
#endif

void empty(Store &s) {
    for (unsigned c = 0; c < kClasses; c++)
        while (Block *b = s.first[c]) { s.first[c] = b->next; free(b); s.given++; }
    s.bytes = 0;
}

void *none_left(size_t n) {   // the heap is full: this thread's store goes, then as the usual operator new does it
    if (Store *s = mine()) empty(*s);
    for (;;) {
        if (void *p = malloc(n)) return p;
        const std::new_handler h = std::get_new_handler();
        if (!h) throw std::bad_alloc();
        h();
    }
}

inline void *take(size_t n) {
    if (n <= kLargest && g_on.load(std::memory_order_relaxed)) {
        const unsigned c = class_for(n);
        if (Store *s = mine()) {
            if (Block *b = s->first[c]) {
                s->first[c] = b->next;
                s->bytes -= class_size(c);
                s->taken++;
                return b;
            }
            s->asked++;
        }
        n = class_size(c);
    }
    void *p = malloc(n ? n : 1);
    return p ? p : none_left(n ? n : 1);
}

inline void give(void *p) {
    if (!p) return;
    const int c = g_on.load(std::memory_order_relaxed) ? class_of(block_size(p)) : -1;
    Store *s = c >= 0 ? mine() : nullptr;
    if (!s) { free(p); return; }
    const size_t most = s->most ? s->most : (size_t)kUsual, size = class_size((unsigned)c);
    // full: blocks of the other sizes go for it, one of each in its turn (what the end of a place gives back would fill it for good otherwise)
    for (unsigned k = 0; k < kClasses && s->bytes + size > most; k++, s->turn = (s->turn + 1) % kClasses)
        if (Block *b = s->turn == (unsigned)c ? nullptr : s->first[s->turn]) {
            s->first[s->turn] = b->next;
            s->bytes -= class_size(s->turn);
            s->given++;
            free(b);
        }
    if (s->bytes + size > most) { s->given++; free(p); return; }
    Block *b = (Block *)p;
    b->next = s->first[c];
    s->first[c] = b;
    s->bytes += size;
}

}  // namespace

extern "C" {
void plat_blocks_use(int on) { g_on.store(on != 0); }
void plat_blocks_keep(size_t bytes) { if (Store *s = mine()) s->most = bytes; }
void plat_blocks_give_back(void) { if (Store *s = mine()) empty(*s); }
void plat_blocks_line(char *buf, size_t n)
{
    // (the other threads' numbers as they happen to be: for the log)
    double taken = 0, asked = 0, given = 0, bytes = 0;
    for (const Store &s : g_stores) { taken += s.taken; asked += s.asked; given += s.given; bytes += (double)s.bytes; }
    snprintf(buf, n, "small blocks%s: %.2f million asked for, %.2f from the heap, %.2f back to it, %.1f MB kept", g_on.load() ? "" : " (off)",
             (taken + asked) / 1e6, asked / 1e6, given / 1e6, bytes / 1048576.0);
}
}

void *operator new(size_t n) { return take(n); }
void *operator new[](size_t n) { return take(n); }
void operator delete(void *p) noexcept { give(p); }
void operator delete[](void *p) noexcept { give(p); }
void operator delete(void *p, size_t) noexcept { give(p); }
void operator delete[](void *p, size_t) noexcept { give(p); }

#endif
