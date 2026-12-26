#include "profile.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <vector>

#include "platform.h"

namespace tt {

namespace {

struct Entry {
    const char *name;
    uint64_t us;
};
// One table per thread (the update runs beside the drawing, the posing helpers beside both): adding
// takes no lock; profile_report sums them - it is called while the other threads add nothing
// (game_main: at the frame's sync point). Few names: a linear search, by pointer (the same text from
// another source file gets an entry of its own; the reports add them up).
struct Table { std::vector<Entry> entries; };
std::mutex g_tables_lock;
std::vector<Table *> g_tables;
Table &my_table() {
    thread_local Table *t = [] {
        Table *n = new Table;   // (kept for the program's life: a thread's numbers outlive it until reported)
        std::lock_guard<std::mutex> g(g_tables_lock);
        g_tables.push_back(n);
        return n;
    }();
    return *t;
}

}  // namespace

uint64_t profile_now_us() { return plat_ticks_us(); }

const char *profile_name(const std::string &name) {
    static std::mutex lock;
    std::lock_guard<std::mutex> g(lock);
    static std::set<std::string> names;
    return names.insert(name).first->c_str();
}

bool profile_scripts() {
    static const bool on = getenv("TOMI_SCRIPT_PROFILE") != nullptr;
    return on;
}

void profile_add(const char *name, uint64_t us) {
    std::vector<Entry> &entries = my_table().entries;
    for (auto &e : entries)
        if (e.name == name) { e.us += us; return; }
    entries.push_back({name, us});
}

namespace {
std::vector<Entry> g_since;   // profile_since_last: the totals at its last call
}

std::string profile_since_last(size_t max_entries) {
    std::vector<Entry> now;
    {
        std::lock_guard<std::mutex> g(g_tables_lock);
        for (Table *t : g_tables)
            for (const auto &e : t->entries) {
                bool found = false;
                for (auto &x : now)
                    if (x.name == e.name || !strcmp(x.name, e.name)) { x.us += e.us; found = true; break; }
                if (!found) now.push_back(e);
            }
    }
    std::vector<Entry> diff;
    for (const auto &e : now) {
        uint64_t before = 0;
        for (const auto &x : g_since)
            if (x.name == e.name || !strcmp(x.name, e.name)) { before = x.us; break; }
        if (e.us > before) diff.push_back({e.name, e.us - before});
    }
    g_since = std::move(now);
    std::sort(diff.begin(), diff.end(), [](const Entry &a, const Entry &b) { return a.us > b.us; });
    std::string out;
    char buf[96];
    size_t shown = 0;
    for (const auto &e : diff) {
        if (shown++ >= max_entries || e.us < 1000) break;
        snprintf(buf, sizeof buf, "%s%s %.0f", out.empty() ? "" : ", ", e.name, e.us / 1000.0);
        out += buf;
    }
    return out;
}

std::string profile_report(int frames, size_t max_entries) {
    if (frames < 1) frames = 1;
    g_since.clear();   // (the totals start again from 0)
    std::vector<Entry> sorted;
    {
        std::lock_guard<std::mutex> g(g_tables_lock);
        for (Table *t : g_tables)
            for (auto &e : t->entries) {
                bool found = false;
                for (auto &x : sorted)
                    if (x.name == e.name || !strcmp(x.name, e.name)) { x.us += e.us; found = true; break; }
                if (!found) sorted.push_back(e);
                e.us = 0;
            }
    }
    std::sort(sorted.begin(), sorted.end(), [](const Entry &a, const Entry &b) { return a.us > b.us; });
    std::string out;
    char buf[96];
    size_t shown = 0;
    for (const auto &e : sorted) {
        if (shown++ >= max_entries || e.us == 0) break;
        snprintf(buf, sizeof buf, "%s%s %.1f", out.empty() ? "" : ", ", e.name, e.us / 1000.0 / frames);
        out += buf;
    }
    return out;
}

}  // namespace tt
