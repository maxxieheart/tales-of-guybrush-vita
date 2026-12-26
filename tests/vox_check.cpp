// Decodes every voice line (.vox) of the given archives with the vendored Speex decoder and
// checks the result against the file's own length; -w <dir> also writes each line as a .wav
// (game data: keep it out of the repository).
//   vox_check <data root> <archive>... [-w out_dir] [-n max_files]
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "meta/meta.h"
#include "platform.h"
#include "sound/voice.h"
#include "ttarch.h"

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: vox_check <data root> <archive>... [-w out_dir] [-n max]\n"); return 2; }
    plat_set_data_root(argv[1]);
    std::string out;
    int max = 1 << 30;
    std::vector<const char *> archives;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "-w") && i + 1 < argc) out = argv[++i];
        else if (!strcmp(argv[i], "-n") && i + 1 < argc) max = atoi(argv[++i]);
        else archives.push_back(argv[i]);
    }
    int ok = 0, bad = 0, done = 0;
    double seconds = 0, worst = 0;
    for (const char *a : archives) {
        tt::TTArchive ar;
        if (!ar.open(a)) { printf("%s: %s\n", a, ar.error().c_str()); return 1; }
        std::vector<uint8_t> buf;
        for (const auto &e : ar.entries()) {
            if (e.name.size() < 4 || e.name.compare(e.name.size() - 4, 4, ".vox") != 0) continue;
            if (done++ >= max) break;
            tt::MetaReader r;
            tt::MetaValue v;
            tt::VoiceData vd;
            std::vector<int16_t> pcm;
            std::string err;
            if (!ar.read(e, buf) || !r.parse(buf.data(), buf.size(), "VoiceData", v) || !r.problems().empty() ||
                !vd.from_meta(v) || !vd.decode(pcm, &err)) {
                if (bad++ < 10) printf("  FAIL %s: %s%s\n", e.name.c_str(), r.error().c_str(), err.c_str());
                continue;
            }
            // decoded duration vs mLength: whole packets and the codec's padding make it a few
            // packets longer (Ch. 1: up to 0.072 s); the line is its first mLength seconds
            // (GetPCMData maps time straight to the sample index)
            double dur = (double)pcm.size() / vd.sample_rate;
            double diff = dur - vd.length;
            if (std::fabs(diff) > std::fabs(worst)) worst = diff;
            if (diff < -0.001 || diff > 0.1) {
                if (bad++ < 10) printf("  LENGTH %s: decoded %.3f s, mLength %.3f s\n", e.name.c_str(), dur, vd.length);
                continue;
            }
            size_t keep = (size_t)(vd.length * vd.sample_rate + 0.5);
            if (keep < pcm.size()) pcm.resize(keep);
            seconds += vd.length;
            ok++;
            if (!out.empty()) tt::write_wav(out + "/" + e.name.substr(0, e.name.size() - 4) + ".wav", pcm, vd.sample_rate);
        }
    }
    printf(".vox: %d decoded (%.0f s of speech), %d failed; largest length difference %.3f s\n", ok, seconds, bad, worst);
    return bad ? 1 : 0;
}
