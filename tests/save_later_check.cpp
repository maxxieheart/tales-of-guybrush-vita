// The saves' background writer (platform/save_later.h) against a plain list of what must be there: thousands of saves, looks, reads,
// deletions and lists in any order, each answer compared at once - while the "memory card" is slow - and the folder itself at the end.
// To be run under a thread checker, too (-fsanitize=thread).
//   save_later_check <empty folder> [steps]
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <set>
#include <string>

#ifdef _WIN32
#include <thread>
#include <windows.h>
#endif

#include "platform.h"

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "save_later_check <empty folder> [steps]\n"); return 2; }
    const int steps = argc > 2 ? atoi(argv[2]) : 20000;
    plat_set_save_root(argv[1]);
    std::map<std::string, std::string> want;   // what must be there
    std::mt19937 rnd(7);
    int bad = 0;
    long reads = 0, lists = 0;
    auto wrong = [&](int i, const char *what, const std::string &name) {
        if (bad++ < 20) printf("step %d: %s %s\n", i, what, name.c_str());
    };
    auto check_list = [&](int i) {
        std::multiset<std::string> got;
        const int n = plat_save_list([](const char *name, void *u) { ((std::multiset<std::string> *)u)->insert(name); }, &got);
        lists++;
        if (n != (int)got.size() || got.size() != want.size()) wrong(i, "the list has another length", std::to_string(got.size()) + " for " + std::to_string(want.size()));
        for (const auto &w : want) if (got.count(w.first) != 1) wrong(i, "not once in the list:", w.first);
        for (const auto &g : got) if (!want.count(g)) wrong(i, "in the list, but it is gone:", g);
    };
    auto check_read = [&](int i, const std::string &name) {
        size_t size = 0;
        char *d = (char *)plat_save_read(name.c_str(), &size);
        reads++;
        const auto w = want.find(name);
        if (!d != (w == want.end())) wrong(i, d ? "read, but it is gone:" : "not read:", name);
        else if (d && std::string(d, size) != w->second) wrong(i, "read something else:", name);
        plat_free(d);
        if (plat_save_exists(name.c_str()) != (w != want.end())) wrong(i, "exists says something else:", name);
    };
    for (int i = 0; i < steps; i++) {
        const std::string name = "s" + std::to_string(rnd() % 9) + (rnd() % 5 ? ".save" : ".txt");
        const unsigned what = rnd() % 100;
        if (what < 45) {
            std::string v((rnd() % 20 ? rnd() % 3000 : rnd() % 900000) + 1, (char)('a' + rnd() % 26));
            v += std::to_string(i);
            if ((what < 40 ? plat_save_write_async : plat_save_write)(name.c_str(), v.data(), v.size()) != 0) wrong(i, "cannot write", name);
            want[name] = v;
        } else if (what < 60) {
            if (plat_save_delete(name.c_str()) != 0) wrong(i, "cannot delete", name);
            want.erase(name);
        } else if (what < 90) {
            check_read(i, name);
        } else if (what < 99) {
            check_list(i);
        } else {
            plat_save_flush();
        }
    }
    check_list(steps);
    plat_save_flush();
    check_list(steps);
    for (const auto &w : want) {   // the folder itself
        FILE *f = fopen((std::string(argv[1]) + "/" + w.first).c_str(), "rb");
        std::string got;
        char buf[4096];
        for (size_t n; f && (n = fread(buf, 1, sizeof buf, f)) > 0;) got.append(buf, n);
        if (f) fclose(f);
        if (got != w.second) wrong(steps, "the disk has something else:", w.first);
    }
#ifdef _WIN32
    // a file that somebody else holds for a moment (a virus scanner does, right after it was written) is there all the same
    for (int round = 0; round < 3; round++) {
        const std::string name = "held.save", path = std::string(argv[1]) + "/" + name;
        plat_save_write(name.c_str(), "one", 3);
        HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) { wrong(steps, "cannot hold", name); break; }
        std::thread lets_go([h] { Sleep(150); CloseHandle(h); });
        if (round == 0) {
            if (!plat_save_exists(name.c_str())) wrong(steps, "held by another, exists says no:", name);
            if (plat_save_delete(name.c_str()) != 0) wrong(steps, "held by another, cannot delete", name);
        } else if (round == 1) {
            size_t size = 0;
            char *d = (char *)plat_save_read(name.c_str(), &size);
            if (!d || std::string(d, size) != "one") wrong(steps, "held by another, not read:", name);
            plat_free(d);
        } else if (plat_save_write(name.c_str(), "two", 3) != 0) {
            wrong(steps, "held by another, cannot write", name);
        }
        lets_go.join();
        plat_save_flush();
        size_t size = 0;
        char *d = (char *)plat_save_read(name.c_str(), &size);
        const std::string now = d ? std::string(d, size) : "(gone)", then = round == 0 ? "(gone)" : round == 1 ? "one" : "two";
        plat_free(d);
        if (now != then) wrong(steps, "held by another, afterwards:", now + " for " + then);
    }
    plat_save_delete("held.save");
    plat_save_flush();
#endif
    printf("%d steps, %ld reads, %ld lists: %d wrong\n", steps, reads, lists, bad);
    return bad != 0;
}
