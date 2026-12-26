// Headless check of the .ttarch reader: opens every archive named on the command line (paths
// below the data root), reads every file and counts them by their first four bytes.
//   ttarch_check <data root> <archive> [<archive>...]
// e.g. ttarch_check disc/ios-ch1/Pack 0_mesh.ttarch 1_MonkeyIsland101_english_iphone_data.ttarch
// Every file must read and inflate; the totals can be compared with tools/formats/ttarch.py types.
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "platform.h"
#include "ttarch.h"

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: ttarch_check <data root> <archive>...\n"); return 2; }
    plat_set_data_root(argv[1]);
    int bad = 0;
    for (int a = 2; a < argc; a++) {
        tt::TTArchive ar;
        if (!ar.open(argv[a])) { printf("%s: %s\n", argv[a], ar.error().c_str()); bad++; continue; }
        std::map<std::string, int> magic;
        uint64_t bytes = 0;
        std::vector<uint8_t> buf;
        int fails = 0;
        for (const auto &e : ar.entries()) {
            if (!ar.read(e, buf)) { if (fails++ < 5) printf("  read failed: %s\n", e.name.c_str()); continue; }
            bytes += buf.size();
            std::string m = buf.size() >= 4 ? std::string((const char *)buf.data(), 4) : "(short)";
            for (auto &c : m) if (c < 0x20 || c > 0x7e) c = '.';
            magic[m]++;
        }
        printf("%s: v%u %s, %zu folders, %zu files, %llu bytes, %d failed\n", argv[a], ar.version(),
               ar.compressed() ? "compressed" : "raw", ar.folders().size(), ar.entries().size(),
               (unsigned long long)bytes, fails);
        for (auto &kv : magic) printf("    %-8s %d\n", kv.first.c_str(), kv.second);
        bad += fails != 0;
    }
    return bad ? 1 : 0;
}
