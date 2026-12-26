// blocks_check: the threads' own stores of small blocks (src/platform/blocks.cpp).
//   blocks_check [rounds]   the sizes' arithmetic; then some threads ask for blocks, write into them, give them back or hand them to each
//                           other, and look whether anybody else wrote into theirs; then how long it takes. Exit 0: all well.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "blocks.h"
#include "platform.h"

static std::atomic<long> bad{0};

static void sizes() {
    using namespace blocks;
    for (size_t n = 0; n <= kLargest; n++) {
        const unsigned c = class_for(n);
        if (c >= kClasses || class_size(c) < n || (c && class_size(c - 1) >= n)) { bad++; printf("class_for(%zu) = %u of %zu bytes\n", n, c, class_size(c)); }
    }
    for (unsigned c = 0; c < kClasses; c++)
        if (class_of(class_size(c)) != (int)c || (c && class_size(c) <= class_size(c - 1))) { bad++; printf("class %u: %zu bytes, class_of %d\n", c, class_size(c), class_of(class_size(c))); }
    for (size_t h = 0; h <= kLargest + 2000; h++) {
        const int c = class_of(h);
        if (c < 0 ? h >= kLeast && h < kLargest + 1024 : class_size((unsigned)c) > h || ((unsigned)c + 1 < kClasses && class_size((unsigned)c + 1) <= h)) { bad++; printf("class_of(%zu) = %d\n", h, c); }
    }
}

struct Held { unsigned char *p; size_t n; unsigned char mark; };
static std::mutex g_lock;
static std::vector<Held> g_passed;   // from thread to thread

static Held ask(std::mt19937 &r) {
    size_t n = r() % 8 ? r() % 200 : r() % 8 ? r() % 4000 : r() % 20000;
    Held h{(unsigned char *)::operator new(n), n, (unsigned char)r()};
    if (((uintptr_t)h.p) % (2 * sizeof(void *) > 8 ? 16 : 8)) { bad++; printf("a block at %p\n", (void *)h.p); }
    memset(h.p, h.mark, n);
    return h;
}
static void give(const Held &h, std::mt19937 &r) {
    for (size_t i = 0; i < h.n; i++) if (h.p[i] != h.mark) { bad++; break; }
    if (r() % 2) ::operator delete(h.p); else ::operator delete(h.p, h.n);
}

static void work(unsigned seed, int rounds) {
    std::mt19937 r(seed);
    std::vector<Held> mine;
    if (seed % 3 == 0) plat_blocks_keep((size_t)6 << 20);
    for (int i = 0; i < rounds; i++) {
        const unsigned what = r() % 100;
        if (what < 50 || mine.empty()) mine.push_back(ask(r));
        else if (what < 92) { const size_t k = r() % mine.size(); give(mine[k], r); mine[k] = mine.back(); mine.pop_back(); }
        else if (what < 96) { std::lock_guard<std::mutex> g(g_lock); g_passed.push_back(mine.back()); mine.pop_back(); }
        else { Held h{}; { std::lock_guard<std::mutex> g(g_lock); if (!g_passed.empty()) { h = g_passed.front(); g_passed.front() = g_passed.back(); g_passed.pop_back(); } } if (h.p) give(h, r); }
        if (mine.size() > 3000) while (mine.size() > 500) { give(mine.back(), r); mine.pop_back(); }
        if (r() % 200000 == 0) plat_blocks_use((int)(r() % 4) != 0);   // (switched off and on in the middle of it)
        if (r() % 100000 == 0) plat_blocks_give_back();
    }
    for (const Held &h : mine) give(h, r);
}

int main(int argc, char **argv) {
    const int rounds = argc > 1 ? atoi(argv[1]) : 400000;
    sizes();
    for (int turn = 0; turn < 3; turn++) {   // (threads end and new ones take over)
        std::vector<std::thread> t;
        for (unsigned i = 0; i < 6; i++) t.emplace_back(work, turn * 100 + i + 1, rounds);
        for (auto &x : t) x.join();
    }
    std::mt19937 r(1);
    for (const Held &h : g_passed) give(h, r);
    plat_blocks_use(1);
    std::string big(100000, 'x');   // (a library's own use of it)
    big += big;
#if !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
    volatile size_t far_too_much = (size_t)-1 / 2 + 4096;
    try { void *p = ::operator new(far_too_much); printf("%p?\n", p); bad++; } catch (const std::bad_alloc &) {}
#endif
    for (int on = 1; on >= 0; on--) {
        plat_blocks_use(on);
        const auto t0 = std::chrono::steady_clock::now();
        std::vector<std::thread> t;
        for (int k = 0; k < 2; k++) t.emplace_back([] { void *p[64] = {}; for (unsigned i = 0; i < 20000000; i++) { void *&q = p[(i * 7) % 64]; ::operator delete(q); q = ::operator new((i * 13) % 600); } for (void *q : p) ::operator delete(q); });
        for (auto &x : t) x.join();
        printf("%s: %.1f ns for a block asked for and given back, two threads side by side\n", on ? "the threads' own" : "the heap alone", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 20000000 * 1e9);
    }
    char line[200];
    plat_blocks_line(line, sizeof line);
    printf("%s\n%ld wrong\n", line, bad.load());
    return bad ? 1 : 0;
}
