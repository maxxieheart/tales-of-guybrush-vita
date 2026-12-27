#include "sound/sound_system.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>

#include "anim/mixer.h"
#include "anim/read_ahead.h"
#include "dialog/dialog_manager.h"
#include "meta/meta.h"
#include "platform.h"
#include "profile.h"
#include "props/property_set.h"
#include "resource.h"
#include "scene/chore_ready.h"
#include "scene/world.h"
#include "script/script_manager.h"
#include "sound/voice.h"

#include <vorbis/vorbisfile.h>

namespace tt {

// ---- sources ----------------------------------------------------------------------------------

struct SoundSystem::Source {
    int channels = 1, rate = kRate;
    virtual ~Source() {}
    // up to `frames` frames, interleaved int16 of `channels`; 0 at the end
    virtual int read(int16_t *out, int frames) = 0;
    virtual void seek(double seconds) = 0;
    virtual double seconds() { return 0; }   // the whole length (0: not known)
};

namespace {

// Short sounds once they were unpacked from beginning to end: their samples kept, so a place's noises
// (loops of 3 - 10 s, a dozen at a time) and the footsteps are unpacked once, not on and on - each took
// ~4 % of the core that the sound shares with the drawing's helper and the update on the Vita.
// TOMI_SOUND_NO_KEEP=1: unpacked every time, as before.
struct Pcm {
    std::vector<int16_t> s;   // interleaved
    int channels = 1, rate = SoundSystem::kRate;
    size_t frames() const { return s.size() / (size_t)channels; }
};
class PcmStore {
public:
    static const size_t kOne = 1300 * 1024, kAll = 16 << 20;   // a sound's / all sounds' samples at most, in bytes
    static bool on() {
        static const bool off = getenv("TOMI_SOUND_NO_KEEP") != nullptr;
        return !off;
    }
    std::shared_ptr<const Pcm> get(const std::string &name) {
        std::lock_guard<std::mutex> g(lock_);
        for (size_t i = 0; i < kept_.size(); i++)
            if (kept_[i].first == name) {   // (the list: the ones used last at its end)
                auto e = kept_[i];
                kept_.erase(kept_.begin() + (long)i);
                kept_.push_back(e);
                return e.second;
            }
        return nullptr;
    }
    std::shared_ptr<const Pcm> put(const std::string &name, std::shared_ptr<const Pcm> p) {
        std::lock_guard<std::mutex> g(lock_);
        for (auto &e : kept_) if (e.first == name) return e.second;
        const size_t add = p->s.size() * 2;
        for (size_t i = 0; i < kept_.size() && bytes_ + add > kAll;) {   // (room: the oldest that nothing plays)
            if (kept_[i].second.use_count() > 1) { i++; continue; }
            bytes_ -= kept_[i].second->s.size() * 2;
            kept_.erase(kept_.begin() + (long)i);
        }
        if (bytes_ + add <= kAll) { kept_.push_back({name, p}); bytes_ += add; }
        return p;
    }
private:
    std::mutex lock_;
    std::vector<std::pair<std::string, std::shared_ptr<const Pcm>>> kept_;
    size_t bytes_ = 0;
};
PcmStore &pcm_store() { static PcmStore &s = *new PcmStore; return s; }   // (never destroyed: the audio thread may still play)

// an Ogg Vorbis stream in memory (the part of a .aud after its header), or its kept samples
struct OggSource : SoundSystem::Source {
    std::shared_ptr<std::string> bytes;
    size_t start = 0, pos = 0;
    OggVorbis_File vf;
    bool open = false;
    std::shared_ptr<const Pcm> pcm;     // its samples, all of them: nothing is unpacked any more
    size_t at = 0;                      // (the frame it stands at then)
    std::string name;                   // to keep them under; empty: not kept (a voice line, music)
    std::shared_ptr<Pcm> rec;           // what was unpacked so far, from the beginning on

    static size_t rd(void *p, size_t size, size_t n, void *ds) {
        OggSource *s = (OggSource *)ds;
        size_t avail = s->bytes->size() - s->pos, want = size * n;
        if (want > avail) want = avail;
        memcpy(p, s->bytes->data() + s->pos, want);
        s->pos += want;
        return size ? want / size : 0;
    }
    static int sk(void *ds, ogg_int64_t off, int whence) {
        OggSource *s = (OggSource *)ds;
        int64_t base = whence == SEEK_SET ? (int64_t)s->start : whence == SEEK_CUR ? (int64_t)s->pos : (int64_t)s->bytes->size();
        int64_t p = base + off;
        if (p < (int64_t)s->start || p > (int64_t)s->bytes->size()) return -1;
        s->pos = (size_t)p;
        return 0;
    }
    static long tl(void *ds) { OggSource *s = (OggSource *)ds; return (long)(s->pos - s->start); }

    bool init(std::shared_ptr<std::string> b, size_t ogg_start) {
        bytes = std::move(b);
        start = pos = ogg_start;
        ov_callbacks cb = {rd, sk, nullptr, tl};
        if (ov_open_callbacks(this, &vf, nullptr, 0, cb) != 0) return false;
        open = true;
        vorbis_info *vi = ov_info(&vf, -1);
        channels = vi ? vi->channels : 1;
        rate = vi ? (int)vi->rate : SoundSystem::kRate;
        return true;
    }
    ~OggSource() override { if (open) ov_clear(&vf); }
    // from kept samples
    void init(std::shared_ptr<const Pcm> p) {
        channels = p->channels;
        rate = p->rate;
        pcm = std::move(p);
    }
    // keep its samples under this name once all of them were unpacked (when they are few enough)
    void keep(const std::string &as) {
        const ogg_int64_t n = open ? ov_pcm_total(&vf, -1) : 0;
        if (!PcmStore::on() || pcm || n <= 0 || (uint64_t)n * (uint64_t)channels * 2 > PcmStore::kOne || plat_heap_free() < ((size_t)60 << 20)) return;
        name = as;
        begin_rec();
    }
    void begin_rec() {
        if (name.empty() || pcm) return;
        if (!rec) rec = std::make_shared<Pcm>();
        rec->channels = channels;
        rec->rate = rate;
        rec->s.clear();
        rec->s.reserve((size_t)ov_pcm_total(&vf, -1) * (size_t)channels);
    }
    int read(int16_t *out, int frames) override {
        if (pcm) {
            const size_t n = std::min<size_t>((size_t)frames, pcm->frames() - at);
            memcpy(out, pcm->s.data() + at * (size_t)channels, n * (size_t)channels * 2);
            at += n;
            return (int)n;
        }
        int got = 0, bs = 0;
        long n = 1;
        while (got < frames) {
            n = ov_read(&vf, (char *)(out + got * channels), (frames - got) * channels * 2, 0, 2, 1, &bs);
            if (n <= 0) break;
            got += (int)(n / (2 * channels));
        }
        if (rec) {
            rec->s.insert(rec->s.end(), out, out + got * channels);
            if (n < 0) rec = nullptr;        // (a hole in it: not kept)
            else if (n == 0 && !rec->s.empty()) {   // the end: from here on, the samples
                at = rec->frames();
                pcm = pcm_store().put(name, std::move(rec));
                rec = nullptr;
            }
        }
        return got;
    }
    void seek(double s) override {
        const ogg_int64_t to = (ogg_int64_t)(s * rate);
        if (pcm) { at = to < 0 ? 0 : std::min<size_t>((size_t)to, pcm->frames()); return; }
        ov_pcm_seek(&vf, to);
        rec = nullptr;
        if (to == 0) begin_rec();
    }
    double seconds() override {
        if (pcm) return rate > 0 ? (double)pcm->frames() / rate : 0;
        const ogg_int64_t n = ov_pcm_total(&vf, -1);
        return n > 0 && rate > 0 ? (double)n / rate : 0;
    }
};

// a decoded voice line (mono)
struct PcmSource : SoundSystem::Source {
    std::vector<int16_t> pcm;
    size_t pos = 0;
    int read(int16_t *out, int frames) override {
        int n = (int)std::min<size_t>(frames, pcm.size() - pos);
        memcpy(out, pcm.data() + pos, (size_t)n * 2);
        pos += n;
        return n;
    }
    void seek(double s) override {
        size_t p = (size_t)(s * rate);
        pos = p > pcm.size() ? pcm.size() : p;
    }
};

// a voice line (.vox), decoded a packet at a time as the mixer asks (VoiceStream); `total`: the
// line's first mLength seconds. TOMI_VOICE_WHOLE=1: decoded whole when it starts (PcmSource), as before.
struct SpeexSource : SoundSystem::Source {
    VoiceStream vs;
    std::vector<int16_t> buf;
    size_t bpos = 0, total = 0, done = 0;
    int read(int16_t *out, int frames) override {
        int n = 0;
        while (n < frames && done < total) {
            if (bpos >= buf.size()) {
                buf.resize((size_t)vs.frame());
                if (!vs.next(buf.data())) { buf.clear(); break; }
                bpos = 0;
            }
            const size_t k = std::min({(size_t)(frames - n), buf.size() - bpos, total - done});
            memcpy(out + n, buf.data() + bpos, k * 2);
            n += (int)k;
            bpos += k;
            done += k;
        }
        return n;
    }
    void seek(double s) override {   // (a drift seek: decoded again from the start up to there)
        size_t target = (size_t)(s * rate);
        if (target > total) target = total;
        if (target < done) {
            if (!vs.restart()) { done = total; return; }
            done = 0;
            buf.clear();
            bpos = 0;
        }
        while (done < target) {
            if (bpos >= buf.size()) {
                buf.resize((size_t)vs.frame());
                if (!vs.next(buf.data())) { buf.clear(); done = total; return; }
                bpos = 0;
            }
            const size_t k = std::min(buf.size() - bpos, target - done);
            bpos += k;
            done += k;
        }
    }
};

std::string base_name(const std::string &n) {
    std::string l = lower(n);
    size_t dot = l.rfind('.');
    return dot == std::string::npos ? l : l.substr(0, dot);
}

}  // namespace

// ---- channels ---------------------------------------------------------------------------------

// A big sound file (a location's music: 1 - 1.4 MB, ~0.12 s from the memory card) read and opened on the
// background thread (read_ahead_job) while the game goes on; its channel is silent until then. It
// was read in the frame that asked for it, and once more before that for its length alone: 0.24 s
// frames on the Vita at the first bars of each part of the town. TOMI_SOUND_READ_INLINE=1: as before.
struct SoundFileJob {
    std::string name;
    std::shared_ptr<std::string> bytes;
    std::unique_ptr<OggSource> src;
    std::atomic<bool> done{false};
};
static const size_t kReadApart = 96 * 1024;   // files from this size on

struct SoundSystem::Channel {
    std::unique_ptr<Source> src;               // (null: `job` is still on its way)
    std::shared_ptr<SoundFileJob> job;
    std::string file;
    std::string base;                          // ... without its ending: one of each is heard
    int controller = 0, key = 0;   // key: -1 SoundPlay, >= 0 chore resource index, voice: line id
    bool voice = false, loop = false, paused = false, ended = false, alive = true;
    float volume = 0, target = 0, pitch = 1, pan = 0, curve_pitch = 1;
    float send = 0;                // to the reverb (Sound::ConfigureChannel's Room level)
    double played = 0;             // seconds of the source consumed (the mixer's count, as of its last block)
    bool seek_pending = false;     // the game asks the mixer to go to seek_to (drift; Parameterize)
    double seek_to = 0;
    // the mixer's own (only the audio thread touches these once the channel is in the list):
    // decoded, interleaved source frames, the fractional frame index into them, the seconds consumed
    std::vector<int16_t> buf;
    int buf_frames = 0;
    double buf_pos = 0;
    double mix_played = 0;
    double whole = 0;              // the source's length in seconds (0: not known, always unpacked)
    bool skipped = false;          // silent, so not unpacked: the source stands elsewhere than mix_played
    bool fresh = true;             // nothing of it mixed yet
    // the game's: a sound of a chore is heard until here (in its chore's time; ChoreSound::plan); how much of that is left
    // (from the source's end it starts again only if there is more to come); its place in the sound at the last update
    float plan_end = 1e9f, left = 1e9f;
    double want = -1;
    bool over = false;             // played to its end (the mixer's word, as of its last block)
};

// TOMI_SOUND_LOOP_OLD=1: every sound above 0.5 s starts again at its end until the game takes it away, as before - a clash of
// swords was heard twice, its first 1/30 s again right behind it (the frame in which its place in the chore ends comes up to
// a frame after the sound's own end), and a sound held at its end by its time keys began again and again: the opening's music
// under the main theme in chapter 1's end cut-scene. The original's fight, recorded: not one of 80 clashes starts again.
static bool loop_old() {
    static const bool v = getenv("TOMI_SOUND_LOOP_OLD") != nullptr;
    return v;
}

SoundSystem::SoundSystem() : reverb_(new Reverb(kRate)) {}
SoundSystem::~SoundSystem() {}

// The files read stay for the next time, but not all of them for good: an hour of play had 26 MB (124 sounds and pieces of music, 310
// voice lines) in the Vita's heap of 200 MB, and the animations were thrown away for it at every change of place. kKeep bytes at most;
// the big ones go first, those used longest ago (they are read in the background when they are needed again: kReadApart), then the small
// ones; a voice line does not stay. TOMI_SOUND_KEEP_FILES=1: all of them, as before.
static bool keep_all_files() {
    static const bool v = getenv("TOMI_SOUND_KEEP_FILES") != nullptr;
    return v;
}
void SoundSystem::keep_file(const std::string &name, std::shared_ptr<std::string> bytes) {
    static const size_t kKeep = 8 << 20;
    files_[name] = {std::move(bytes), ++file_uses_};
    if (keep_all_files()) return;
    size_t sum = 0;
    for (const auto &f : files_) if (f.second.bytes) sum += f.second.bytes->size();
    for (const bool big : {true, false})
        while (sum > kKeep) {
            auto oldest = files_.end();
            for (auto it = files_.begin(); it != files_.end(); ++it) {
                if (!it->second.bytes || it->second.used == file_uses_ || (it->second.bytes->size() >= kReadApart) != big) continue;
                if (oldest == files_.end() || it->second.used < oldest->second.used) oldest = it;
            }
            if (oldest == files_.end()) break;
            sum -= oldest->second.bytes->size();   // (what plays holds on to its own)
            files_.erase(oldest);
        }
}

std::shared_ptr<std::string> SoundSystem::file(const std::string &name, ScriptManager &sm, bool voice) {
    auto it = files_.find(name);
    if (it != files_.end()) {
        it->second.used = ++file_uses_;
        return it->second.bytes;
    }
    std::vector<uint8_t> buf;
    std::shared_ptr<std::string> s;
    if (sm.resources().load(name, buf)) s = std::make_shared<std::string>((const char *)buf.data(), buf.size());
    if (!voice || keep_all_files()) keep_file(name, s);
    return s;
}

void SoundSystem::take_loaded() {
    std::lock_guard<std::mutex> lk(mutex_);
    for (auto &ch : channels_) {
        if (!ch->job || !ch->job->done.load(std::memory_order_acquire)) continue;
        std::shared_ptr<SoundFileJob> job = std::move(ch->job);
        ch->job = nullptr;
        keep_file(job->name, job->bytes);
        if (job->src) {
            ch->whole = job->src->seconds();
            ch->src = std::move(job->src);
        } else {
            plat_log(PLAT_LOG_WARN, "sound: cannot decode %s", job->name.c_str());
            ch->alive = false;
        }
    }
}

float SoundSystem::length(const std::string &name, ScriptManager &sm) {
    std::string aud = base_name(name) + ".aud";
    auto it = lengths_.find(aud);
    if (it != lengths_.end()) return it->second;
    float len = 0;
    MetaValue v;
    if (load_described(sm.resources(), aud, "AudioData", v))
        if (const MetaValue *l = v.member("mLength")) len = (float)l->f;
    return lengths_[aud] = len;
}

// a channel for `name` ("x.wav" / "x.mid" / "x.aud": the .aud; "<id>.vox": a voice line)
SoundSystem::Channel *SoundSystem::start(const std::string &name, int controller, int key, ScriptManager &sm) {
    auto ch = std::make_unique<Channel>();
    std::string l = lower(name);
    // a voice line: "<id>.vox" (VoiceData, the iPad's and some of the PC's) - most of the PC's are
    // "<id>.aud" (Ogg AudioData, as the effects): played from there, once
    bool voice_aud = false;
    if (l.size() > 4 && l.compare(l.size() - 4, 4, ".vox") == 0 && !sm.resources().exists(l) &&
        sm.resources().exists(base_name(l) + ".aud"))
        voice_aud = true;
    if (!voice_aud && l.size() > 4 && l.compare(l.size() - 4, 4, ".vox") == 0) {
        std::vector<uint8_t> buf;
        MetaReader r;
        MetaValue v;
        VoiceData vd;
        if (!sm.resources().load(l, buf) || !r.parse(buf.data(), buf.size(), "VoiceData", v) || !vd.from_meta(v))
            return nullptr;
        size_t keep = (size_t)(vd.length * vd.sample_rate + 0.5);   // the line is its first mLength seconds
        static const bool whole = getenv("TOMI_VOICE_WHOLE") != nullptr;
        if (whole) {
            auto src = std::make_unique<PcmSource>();
            if (!vd.decode(src->pcm)) return nullptr;
            if (keep < src->pcm.size()) src->pcm.resize(keep);
            src->rate = vd.sample_rate;
            src->channels = 1;
            ch->src = std::move(src);
        } else {
            auto src = std::make_unique<SpeexSource>();
            src->rate = vd.sample_rate;
            src->channels = 1;
            // (decode() keeps every decoded sample up to `keep`: all packets' samples, at most keep)
            src->total = vd.packet_samples > 0 ? std::min(keep, vd.positions.size() * (size_t)vd.packet_samples) : keep;
            if (!src->vs.open(std::move(vd))) return nullptr;
            ch->src = std::move(src);
        }
        ch->voice = true;
    } else {
        std::string aud = base_name(name) + ".aud";
        static const bool read_inline = getenv("TOMI_SOUND_READ_INLINE") != nullptr;
        ResourceSystem::Where at;
        if (auto kept = voice_aud ? nullptr : pcm_store().get(aud)) {
            auto src = std::make_unique<OggSource>();
            src->init(std::move(kept));
            ch->src = std::move(src);
        } else if (!read_inline && !voice_aud && !files_.count(aud) && sm.resources().find(aud, at) && at.e->size >= kReadApart) {
            auto job = std::make_shared<SoundFileJob>();
            job->name = aud;
            ch->job = job;
            ResourceSystem *res = &sm.resources();
            read_ahead_job(*res, [job, res] {
                auto bytes = std::make_shared<std::string>();
                if (res->load_apart(job->name, *bytes)) {
                    const size_t ogg = bytes->find("OggS");
                    auto src = std::make_unique<OggSource>();
                    if (ogg != std::string::npos && src->init(bytes, ogg)) {
                        src->keep(job->name);
                        job->src = std::move(src);
                    }
                    job->bytes = std::move(bytes);
                }
                job->done.store(true, std::memory_order_release);
            });
        } else {
            auto bytes = file(aud, sm, voice_aud);
            if (!bytes) return nullptr;
            size_t ogg = bytes->find("OggS");
            auto src = std::make_unique<OggSource>();
            if (ogg == std::string::npos || !src->init(bytes, ogg)) {
                plat_log(PLAT_LOG_WARN, "sound: cannot decode %s", aud.c_str());
                return nullptr;
            }
            if (!voice_aud) src->keep(aud);
            ch->src = std::move(src);
        }
        ch->loop = !voice_aud && length(aud, sm) > 0.5f;   // SoundDataAudImpl::Open: loop count -1 above 0.5 s
        ch->voice = voice_aud;
    }
    ch->file = l;
    ch->base = base_name(l);
    ch->controller = controller;
    ch->key = key;
    if (ch->src) ch->whole = ch->src->seconds();
    plat_log(PLAT_LOG_DEBUG, "sound %s (controller %d%s)", l.c_str(), controller, ch->loop ? ", looping" : "");
    std::lock_guard<std::mutex> lk(mutex_);
    channels_.push_back(std::move(ch));
    return channels_.back().get();
}

Controller *SoundSystem::play(const std::string &name, ScriptManager &sm) {
    ProfileScope prof("sound start");   // (SoundPlay: the file read and the decoder opened)
    float len = length(name, sm);
    if (len <= 0) return nullptr;
    Controller *c = sm.world().play_sound(name, len);
    if (!start(name, c->id, -1, sm)) return nullptr;
    seen_controllers_[c->id] = true;
    return c;
}

void SoundSystem::set_pitch(int controller, float pitch) {
    std::lock_guard<std::mutex> lk(mutex_);
    pitch_[controller] = pitch;
    for (auto &c : channels_) if (c->controller == controller) c->pitch = pitch;
}

// KeyframedValue<float>: before the first key its value, after the last the last; between two
// keys linear when the first says so, else held (tangent modes are not followed yet)
float SoundSystem::Curve::at(float t, float dflt) const {
    if (keys.empty()) return dflt;
    if (t <= keys.front().t) return keys.front().v;
    for (size_t i = 0; i + 1 < keys.size(); i++) {
        const Key &a = keys[i], &b = keys[i + 1];
        if (t < b.t) {
            if (!a.lerp || b.t <= a.t) return a.v;
            return a.v + (b.v - a.v) * (t - a.t) / (b.t - a.t);
        }
    }
    return keys.back().v;
}

namespace {
// the curve named `crc` among a control animation's values (KeyframedValue<float>: mSamples);
// without names, the n-th value (the chore editor writes time, contribution, pan, pitch)
void read_curve(const MetaValue *anim, uint64_t crc, size_t nth, SoundSystem::Curve &out) {
    const MetaValue *vals = anim ? anim->member("mValues") : nullptr;
    if (!vals) return;
    const MetaValue *v = nullptr;
    for (const MetaValue &x : vals->items)
        if (const MetaValue *n = x.member("mName")) if (n->sym() == crc) v = &x;
    if (!v && !anim->member("mValueNamesPacked") ) return;
    if (!v && nth < vals->items.size()) v = &vals->items[nth];
    const MetaValue *s = v ? v->member("mSamples") : nullptr;
    if (!s) return;
    for (const MetaValue &k : s->items) {
        const MetaValue *t = k.member("mTime"), *val = k.member("mValue"), *l = k.member("mbInterpolateToNextKey");
        if (t && val) out.keys.push_back({(float)t->f, (float)val->f, l ? l->i != 0 : true});
    }
}
}  // namespace

const std::vector<SoundSystem::ChoreSound> &SoundSystem::chore_sounds(const std::string &chore, ScriptManager &sm) {
    std::string key = lower(chore);
    auto it = chores_.find(key);
    if (it != chores_.end()) return it->second;
    std::vector<ChoreSound> &out = chores_[key];
    if (key.size() < 6 || key.compare(key.size() - 6, 6, ".chore") != 0) return out;
    if (ready_chore_sounds(key, out)) return out;   // (made in the background already)
    if (const std::shared_ptr<const MetaValue> v = parsed_chore(sm.resources(), key)) {
        std::vector<ChoreSound> made = make_chore_sounds(*v, load_chore_anims(sm.resources(), key), [&](const std::string &sub) { return chore_sounds(sub, sm); });
        out = std::move(made);
    }
    return out;
}

void SoundSystem::ChoreSound::plan(float from, float to, float length, float &end, bool &rounds) const {
    rounds = false;
    if (time.keys.empty()) {
        rounds = to - from > length + 0.05f;
        end = rounds ? to : std::min(to, from + length);
        return;
    }
    end = from;
    const Curve::Key *b = nullptr;
    for (const auto &k : time.keys) {
        if (b && b->t >= to - 0.001f) break;
        if (b && b->t >= from - 0.01f) {
            if (k.v > b->v) end = std::min(k.t, to);
            else if (k.v < b->v - 0.01f && k.t < to - 0.01f) rounds = true;
        } else if (b && k.t > from && k.v > b->v) {
            end = std::min(k.t, to);
        }
        b = &k;
    }
}

bool SoundSystem::ChoreSound::inner_at(float &t, float &volume) const {
    for (const InnerUse &u : way) {   // (as nested_at, chore_play.cpp)
        bool inside = u.blocks.empty();
        for (const auto &b : u.blocks) if (t >= b.first && t <= b.second) inside = true;
        if (!inside && (!u.pose || u.contribution.empty() || keys_by_blocks())) return false;
        const float w = u.contribution.empty() ? 1.0f : sample(u.contribution, t, 1.0f);
        if (w <= 0.001f) return false;
        volume *= w;
        if (!u.time.empty()) t = sample(u.time, t, 0.0f) * (u.length > 0 ? u.length : u.inner_length);
    }
    return true;
}

// the sound resources of a chore ("x.wav", "x.mid", "x.aud" handles) with their time blocks, and behind them those of the
// chores played inside it. The port left these out: 502 sounds of chapter 1 were not heard (Nipperkin's pencil, D'Oro's
// shovel, De Singe's knives, the cheese being eaten), and of chapter 2 434 (the clashing swords of the fight with Morgan,
// played as a row of sk23_action_guybrushExchangeA - E.chore). TOMI_INNER_SOUNDS_OFF=1: as before.
std::vector<SoundSystem::ChoreSound> SoundSystem::make_chore_sounds(const MetaValue &v, const ChoreAnims *anims,
                                                                   const std::function<std::vector<ChoreSound>(const std::string &)> &inner) {
    std::vector<ChoreSound> out;
    std::map<int64_t, std::vector<std::string>> listed;
    if (const MetaValue *ags = v.member("mAgents"))
        for (const MetaValue &ag : ags->items) {
            const MetaValue *n = ag.member("mAgentName"), *rs = ag.member("mResources");
            if (n && rs) for (const MetaValue &i : rs->items) listed[i.i].push_back(lower(n->s));
        }
    if (const MetaValue *res = v.member("mResources"))
        for (const MetaValue &cr : res->items) {
            ChoreSound s;
            s.agents = listed[(int64_t)out.size()];
            const MetaValue *h = cr.member("mhObject");
            std::string n = h ? lower(h->s) : "";
            size_t dot = n.rfind('.');
            std::string ext = dot == std::string::npos ? "" : n.substr(dot);
            if (ext == ".wav" || ext == ".mid" || ext == ".aud") {
                s.file = n;
                if (const MetaValue *bl = cr.member("mBlocks"))
                    for (const MetaValue &b : bl->items) {
                        const MetaValue *st = b.member("mStartTime"), *en = b.member("mEndTime"), *lp = b.member("mbLoopingBlock");
                        s.blocks.push_back({st ? (float)st->f : 0.f, en ? (float)en->f : 0.f});
                        if (lp && lp->i) s.loop = true;
                    }
                if (const MetaValue *fl = cr.member("mFlags")) {
                    const MetaValue *fv = fl->member("mFlags");
                    s.music = fv && (fv->i & 4);
                }
                const MetaValue *ca = cr.member("mControlAnimation");
                read_curve(ca, crc64("time"), 0, s.time);
                read_curve(ca, crc64("contribution"), 1, s.contribution);
                read_curve(ca, crc64("pan"), 2, s.pan);
                read_curve(ca, crc64("pitch"), 3, s.pitch);
            }
            out.push_back(std::move(s));   // keeps the resource index
        }
    static const bool own_only = getenv("TOMI_INNER_SOUNDS_OFF") != nullptr;
    static thread_local int depth = 0;
    if (!anims || own_only || depth >= 4) return out;
    std::set<int> done;   // (one entry per agent that lists the inner chore: once each)
    for (const ChoreAnims::Res &r : anims->res) {
        if (r.anm.size() < 7 || r.anm.compare(r.anm.size() - 6, 6, ".chore") != 0 || !done.insert(r.index).second) continue;
        std::set<std::string> by;
        for (const ChoreAnims::Res &q : anims->res) if (q.index == r.index) by.insert(q.agent);
        depth++;
        const std::vector<ChoreSound> sounds = inner(r.anm);
        depth--;
        for (const ChoreSound &is : sounds) {
            if (is.file.empty()) continue;
            // (whom it counts for: InnerFor)
            bool counts = inner_for_all() || is.agents.empty() || by.count(std::string());
            for (const std::string &a : is.agents) if (a == "default" || by.count(a)) counts = true;
            if (!counts) continue;
            InnerUse u;
            u.blocks = r.blocks;
            u.time = r.time;
            u.contribution = r.contribution;
            u.length = r.length;
            u.pose = r.pose;
            u.inner_length = r.resolved.v.load(std::memory_order_acquire) && r.sub ? r.sub->length : 0;
            out.push_back(is);
            out.back().way.insert(out.back().way.begin(), std::move(u));
        }
    }
    return out;
}

// SoundSystem::Update 0x278840: the master and each group's channel-group volume are products of
// the user's setting ("Volume X", menusettings.lua) and the project's mix ("Audio Mix X",
// _project.lua: iPad master 1, music 0.15, sound 0.6, voice 1, ambient 0.5); both in prefs_audio
float SoundSystem::group_volume(uint32_t flags, ScriptManager &sm) {
    World &w = sm.world();
    PropertySet *prefs = w.preferences(), *audio = w.props().get("prefs_audio.prop");
    auto get = [&](const char *k) {
        uint64_t crc = crc64(k);
        const PropertySetKey *p = audio ? audio->find(crc, w.props()) : nullptr;
        if (!p && prefs) p = prefs->find(crc, w.props());
        if (!p) return 1.0f;
        return p->value.kind == MetaValue::Float ? (float)p->value.f : p->value.kind == MetaValue::Int ? (float)p->value.i : 1.0f;
    };
    const char *g = (flags & 0x2000) ? "Voice" : (flags & 0x10000) ? "Music" : (flags & 0x80000) ? "Ambient" : "Sound";
    float sc = (flags & 0x2000) ? scene_.voice : (flags & 0x10000) ? scene_.music : (flags & 0x80000) ? scene_.ambient : scene_.sfx;
    std::string vol = std::string("Volume ") + g, mix = std::string("Audio Mix ") + g;
    return get("Volume Master") * get("Audio Mix Master") * scene_.master * get(vol.c_str()) * get(mix.c_str()) * sc;
}

// SceneInstData::SceneInstData 0x329274 hooks the scene agent's properties to Scene::SetSceneGroup_*
// and SetSceneReverb / Scale, which keep only values that are not negative (module_scene.prop
// has -1 everywhere). The port reads them every frame, scenes in their order (the last wins).
void SoundSystem::scene_audio(ScriptManager &sm) {
    World &w = sm.world();
    for (const auto &s : w.scenes()) {
        Agent *a = s->scene_agent;
        if (!a || !a->props) continue;
        static const uint64_t kReverb = crc64("Scene Audio Reverb"), kScale = crc64("Scene Audio Reverb Scale"), kMaster = crc64("Scene Audio: Master"),
                              kVoice = crc64("Scene Audio: Voice"), kSfx = crc64("Scene Audio: SFX"), kMusic = crc64("Scene Audio: Music"),
                              kAmbient = crc64("Scene Audio: Ambient");
        auto num = [&](uint64_t k, float &out) {
            const PropertySetKey *p = a->props->find(k, w.props());
            if (!p) return;
            float v = p->value.kind == MetaValue::Float ? (float)p->value.f : (float)p->value.i;
            if (v >= 0) out = v;
        };
        float rv = -1;
        num(kReverb, rv);
        if (rv >= 0) scene_.reverb = (int)rv;
        num(kScale, scene_.reverb_scale);
        num(kMaster, scene_.master);
        num(kVoice, scene_.voice);
        num(kSfx, scene_.sfx);
        num(kMusic, scene_.music);
        num(kAmbient, scene_.ambient);
    }
    static SceneAudio last;
    if (getenv("TOMI_SOUND_LOG") && memcmp(&last, &scene_, sizeof last) != 0) {
        last = scene_;
        plat_log(PLAT_LOG_DEBUG, "scene audio: reverb %d x%.2f, master %.2f voice %.2f sfx %.2f music %.2f ambient %.2f",
                 scene_.reverb, scene_.reverb_scale, scene_.master, scene_.voice, scene_.sfx, scene_.music, scene_.ambient);
    }
}

void SoundSystem::update(ScriptManager &sm) {
    World &w = sm.world();
    scene_audio(sm);
    take_loaded();
    // chore sound resources: a channel while the chore's time is inside a block
    auto begin = [&](Controller &c) {
        if (!c.sounds) c.sounds = &chore_sounds(c.chore, sm);   // (kept: a hundred idles and chores, each looked for by name every frame)
        const auto &sounds = *(const std::vector<ChoreSound> *)c.sounds;
        for (int i = 0; i < (int)sounds.size(); i++) {
            if (sounds[i].file.empty()) continue;
            const std::pair<float, float> *in = nullptr;
            float at = c.time, volume = 1;
            if (sounds[i].way.empty() || sounds[i].inner_at(at, volume))
                for (const auto &b : sounds[i].blocks) if (at >= b.first && at < b.second) in = &b;
            if (!in) continue;
            bool have = false;
            {
                std::lock_guard<std::mutex> lk(mutex_);
                for (auto &ch : channels_) if (ch->controller == c.id && ch->key == i) have = true;
            }
            if (!have) {
                if (Channel *ch = start(sounds[i].file, c.id, i, sm)) {
                    std::lock_guard<std::mutex> lk(mutex_);
                    if (loop_old()) { ch->loop = ch->loop || sounds[i].loop; continue; }
                    bool rounds = false;
                    sounds[i].plan(in->first, in->second, length(sounds[i].file, sm), ch->plan_end, rounds);
                    // (or as long as a chore that goes round itself, from its start to its end: on without a gap)
                    const bool whole = c.looping && sounds[i].way.empty() && in->first < 0.02f && in->second > c.length - 0.02f && ch->plan_end > c.length - 0.05f;
                    if (whole) ch->plan_end = 1e9f;
                    ch->loop = rounds || whole || sounds[i].loop;
                }
            }
        }
    };
    for (const auto &c : w.controllers()) if (c->playing) begin(*c);
    // ... and an agent's idle's as any other chore's. The port left them out: the whole sword fight with Morgan is her idle
    // (41 sounds in 17 s, all of them in chores played inside it), and in chapter 1 Nipperkin's scribbling at the map, Elaine
    // struggling with her ropes and the paper at the beach were not heard. TOMI_IDLE_SOUNDS_OFF=1: as before
    static const bool no_idles = getenv("TOMI_IDLE_SOUNDS_OFF") != nullptr;
    auto idle_on = [](const Agent *a, const Controller *c) { return c && c->playing && !a->hidden; };
    if (!no_idles)
        for (const auto &kv : w.idle_controllers) if (idle_on(kv.first, kv.second.get())) begin(*kv.second);
    auto controller_of = [&](int id) -> Controller * {
        if (id >= 0) return w.find_controller(id);
        for (const auto &kv : w.idle_controllers) if (kv.second && kv.second->id == id) return idle_on(kv.first, kv.second.get()) ? kv.second.get() : nullptr;
        return nullptr;
    };
    // voice lines
    auto voices = dialog_system(sm).subtitles.voices();
    for (const auto &v : voices) {
        bool have = false;
        {
            std::lock_guard<std::mutex> lk(mutex_);
            for (auto &ch : channels_) if (ch->voice && ch->key == v.lang_id) have = true;
        }
        if (!have) start(std::to_string(v.file) + ".vox", 0, v.lang_id, sm);
    }
    // Sound::Parameterize: every channel follows its controller (or its voice line)
    std::lock_guard<std::mutex> lk(mutex_);
    reverb_->set(scene_.reverb);
    for (auto &ch : channels_) {
        double want = -1;
        uint32_t flags = 0;
        float contrib = 1;
        bool paused = false, alive = true;
        if (ch->voice) {
            alive = false;
            for (const auto &v : voices) if (v.lang_id == ch->key) { alive = true; want = v.position; }
            flags = 0x2000;
        } else {
            Controller *c = controller_of(ch->controller);
            if (!c || !c->playing) {
                alive = false;
            } else {
                flags = c->sound_flags;
                contrib = c->contribution;
                paused = c->paused;
                want = c->time;
                if (ch->key < 0 && !loop_old()) ch->loop = c->looping && c->length > 0.5f;   // (SoundPlay: round again as its controller, ControllerSetLooping)
                if (ch->key >= 0) {   // a chore resource: inside a block, with its curves
                    if (!c->sounds) c->sounds = &chore_sounds(c->chore, sm);
                    const auto &sounds = *(const std::vector<ChoreSound> *)c->sounds;
                    alive = false;
                    // (the script's marks "voice", "ambience" and "music" are the controller's own; a chore's sounds are effects, or
                    // music by their resource's flag. Measured in the original's chapter 2: the muttering in the throne room,
                    // Game_SetAgentIdles' chore marked as voice, plays at the effects' 0.6. TOMI_CHORE_SOUND_MARKS=1: as before)
                    static const bool marks = getenv("TOMI_CHORE_SOUND_MARKS") != nullptr;
                    if (!marks) flags &= ~(0x2000u | 0x10000u | 0x80000u);
                    if (ch->key < (int)sounds.size()) {
                        const ChoreSound &cs = sounds[ch->key];
                        float t = c->time;
                        if (cs.way.empty() || cs.inner_at(t, contrib))
                            for (const auto &b : cs.blocks)
                                if (t >= b.first && t < b.second) { alive = true; want = t - b.first; }
                        ch->left = ch->plan_end - t;
                        if (cs.music) flags |= 0x10000;
                        if (!cs.time.empty()) want = cs.time.at(t, 0) * length(cs.file, sm);
                        contrib *= cs.contribution.at(t, 1);
                        ch->pan = cs.pan.at(t, 0);
                        ch->curve_pitch = cs.pitch.at(t, 1);
                    }
                }
            }
        }
        if (!alive) { ch->alive = false; continue; }
        ch->target = contrib * group_volume(flags, sm);
        // Sound::ConfigureChannel: effects and voices send to the reverb at Room = (1 - scale) x
        // -10000 mB; music and ambience do not
        bool dry = (flags & 0x10000) || (flags & 0x80000);
        float mb = (1 - scene_.reverb_scale) * -10000.0f;
        ch->send = dry || mb <= -10000.0f ? 0.0f : powf(10.0f, mb / 2000.0f);
        ch->paused = paused;
        // drift: back to the controller's time beyond 0.65 s (Parameterize). A looping sound is
        // compared around its loop: the mixer wraps at the file's end while the controller's time
        // may still be just short of it (or past it), and "played 0.01 s, the game's 4.67 s" made
        // it jump back near its end - the jungle's amb_monkey.wav restarted 369 times in 16 minutes
        // of a play-through (and amb_flags_lp 551, amb_beebuzz 374...). Looping music and
        // ambience also allow 2 s before a jump: when frames stall, the game's clock lags the audio
        // by ~0.66 s and every loop restarted audibly. TOMI_SOUND_DRIFT_STRICT=1: as before.
        static const bool strict = getenv("TOMI_SOUND_DRIFT_STRICT") != nullptr;
        double drift = want >= 0 ? std::fabs(ch->played - want) : 0;
        double target_pos = want;
        float loop_len = (!strict && ch->loop) ? length(ch->file, sm) : 0;
        if (loop_len > 0.5f && want >= 0) {
            drift = std::fmod(drift, (double)loop_len);
            drift = std::min(drift, loop_len - drift);
            target_pos = std::fmod(want, (double)loop_len);
        }
        const double limit = (loop_len > 0.5f && (flags & (0x10000 | 0x80000))) ? 2.0 : 0.65;
        // ... and never with time sync off (ControllerDisableTimeSync, 0x8000: Sound_PlayAndUpdate, the music and
        // the ambience): in the original its controller runs on the unscaled clock (UpdatePlaybackControllers
        // 0x337ae0), as the audio does, so the two never part. Here it ran on the game's: a play-through's 6 minutes
        // on the Vita had 3,023 jumps, the dock's flags, presses and sea and the jungle's monkeys several a second.
        const bool own_clock = !strict && (flags & 0x8000);
        // (played to its end: only if the game's clock went back, a chore that goes round)
        const bool ended = !loop_old() && ch->over && !(ch->want >= 0 && want < ch->want - 0.05);
        const bool again = !loop_old() && ch->over && !ended;
        ch->want = want;
        if (ch->src && want >= 0 && ((drift > limit && !ended) || again) && !own_clock) {   // (the mixer goes there)
            plat_log(PLAT_LOG_INFO, "sound drift: %s played %.2f s, the game's %.2f s: jumped", ch->file.c_str(), ch->played, want);
            ch->seek_to = target_pos;
            ch->seek_pending = true;
            ch->played = target_pos;
            ch->over = false;
        }
        auto p = pitch_.find(ch->controller);
        if (p != pitch_.end()) ch->pitch = p->second;
    }
    for (size_t i = 0; i < channels_.size();)
        if (!channels_[i]->alive) channels_.erase(channels_.begin() + i);
        else i++;
    // Of the sounds of one file only the one begun last is heard; when it ends, the one before it goes on, where it would be by
    // then. Those of the scripts (SoundPlay) and those of the chores each for themselves: one of each can be heard at once.
    // Measured in the original's chapter 2: the three waterfalls of Spinner Cay are one waterfall there, not three on top of each
    // other, louder than the music. TOMI_SOUND_ALL_COPIES=1: all are heard, as before.
    static const bool all_copies = getenv("TOMI_SOUND_ALL_COPIES") != nullptr;
    if (!all_copies)
        for (size_t i = channels_.size(); i-- > 1;) {
            const Channel &later = *channels_[i];
            if (later.voice || later.over || !later.src) continue;   // (over: played to its end; no src: its file is still being read)
            for (size_t j = 0; j < i; j++) {
                Channel &c = *channels_[j];
                if (!c.voice && (c.key < 0) == (later.key < 0) && c.base == later.base) c.target = 0;
            }
        }
    static int frame = 0;
    if (getenv("TOMI_SOUND_LOG") && ++frame % 150 == 0) {
        std::string l;
        for (auto &ch : channels_)
            l += " " + ch->file + "=" + std::to_string(ch->target).substr(0, 4) + (ch->paused ? "(p)" : "") + (ch->over ? "(over)" : "");
        plat_log(PLAT_LOG_DEBUG, "sound mix t=%ds:%s", frame / 30, l.c_str());
    }
}

void SoundSystem::reset() {
    std::lock_guard<std::mutex> lk(mutex_);
    channels_.clear();
    seen_controllers_.clear();
    pitch_.clear();
}

void SoundSystem::render(int16_t *out, int frames) {
    // The game's settings are taken under the lock, the sources decoded and mixed without it (the
    // game's per-frame sound update waited for the whole mix before - several ms a frame on the Vita
    // with voices, music and effects playing), the seconds played given back under it.
    // TOMI_SOUND_MIX_LOCKED=1: the mix under the lock, as before.
    static const bool mix_locked = getenv("TOMI_SOUND_MIX_LOCKED") != nullptr;
    struct Job { std::shared_ptr<Channel> ch; float target, pan, send, pitch, curve_pitch; bool paused, seek, round; double seek_to; };
    static std::vector<Job> jobs;   // (the audio thread's alone)
    std::vector<float> acc((size_t)frames * 2, 0.f), send((size_t)frames, 0.f);
    std::unique_lock<std::mutex> lk(mutex_);
    jobs.clear();
    for (auto &chp : channels_) {
        Channel &c = *chp;
        if (!c.src) continue;   // (its file is still being read)
        jobs.push_back(Job{chp, c.target, c.pan, c.send, c.pitch, c.curve_pitch, c.paused, c.seek_pending, c.loop && c.left > 0.1f, c.seek_to});
        c.seek_pending = false;
    }
    if (!mix_locked) lk.unlock();
    {
        for (const Job &j : jobs) {
            Channel &ch = *j.ch;
            if (j.seek) {
                ch.src->seek(j.seek_to);
                ch.mix_played = j.seek_to;
                ch.buf_frames = 0;
                ch.buf_pos = 0;
                ch.ended = false;
                ch.skipped = false;
            }
            if (j.paused || ch.ended) continue;
            Source &s = *ch.src;
            double step = (double)s.rate * j.pitch * j.curve_pitch / kRate;
            // nothing of it can be heard (a place's noise with Guybrush far from it): only its time goes on, it is
            // not unpacked - half the dock's sounds, most of the time. TOMI_SOUND_UNPACK_SILENT=1: as before.
            static const bool unpack_silent = getenv("TOMI_SOUND_UNPACK_SILENT") != nullptr;
            if (!unpack_silent && ch.whole > 0 && ch.volume <= 0.0001f && j.target <= 0.0001f) {
                ch.mix_played += frames * step / s.rate;
                if (ch.mix_played >= ch.whole) {
                    if (j.round) ch.mix_played = std::fmod(ch.mix_played, ch.whole);
                    else ch.ended = true;
                }
                ch.volume = j.target;
                ch.skipped = true;
                ch.fresh = false;   // (it stands somewhere in the sound: up from nothing, no click)
                continue;
            }
            if (ch.skipped) {   // heard again: from where it would be now
                s.seek(ch.mix_played);
                ch.buf_frames = 0;
                ch.buf_pos = 0;
                ch.skipped = false;
            }
            // pan -1 (left) .. 1 (right): the far side goes down
            float gl = j.pan > 0 ? 1 - j.pan : 1, gr = j.pan < 0 ? 1 + j.pan : 1;
            // A sound of one channel at constant power, 71% on each side in the middle, one of two as it is (FMOD's setPan). The
            // port played both alike: the voices and effects (all of one) stood 3 dB too loud against the music and the
            // places' noises (all of two), and several clashes at once were cut off at full scale. The original's 61 sounds of
            // chapter 2's opening, recorded: voices 0.64 - 0.70 of the port's, effects 0.62 - 0.72, music 0.97.
            // TOMI_MONO_FULL=1: as before
            static const bool mono_full = getenv("TOMI_MONO_FULL") != nullptr;
            float mono = 1;
            if (s.channels == 1 && !mono_full) {
                mono = 0.70710678f;
                if (j.pan != 0) {
                    const float a = (std::max(-1.0f, std::min(1.0f, j.pan)) + 1) * 0.78539816f;
                    gl = std::cos(a) * 1.41421356f;
                    gr = std::sin(a) * 1.41421356f;
                }
            }
            // (its first block at its volume at once: it rose over the block from nothing, and a clash of swords, a step, a door
            // lost its start - the clashes were half as loud as the original's. TOMI_SOUND_SOFT_START=1: as before)
            static const bool soft_start = getenv("TOMI_SOUND_SOFT_START") != nullptr;
            if (ch.fresh && !soft_start) ch.volume = j.target;
            ch.fresh = false;
            float v0 = ch.volume * mono, v1 = j.target * mono;   // a ramp over the block: no clicks
            const double per = step / s.rate;
            const int nc = s.channels;
            for (int i = 0; i < frames;) {
                // two source frames around buf_pos
                while ((int)ch.buf_pos + 1 >= ch.buf_frames) {
                    // keep the last frame, read more after it
                    int keepf = ch.buf_frames > 0 ? 1 : 0;
                    std::vector<int16_t> last;
                    // (the last one unpacked, not the buffer's last: that one was 0 after a sound's first part and
                    // at a loop's end - a tick at 0.09 s of every sound and at every round of a loop).
                    // TOMI_SOUND_TICKS=1: as before
                    static const bool ticks = getenv("TOMI_SOUND_TICKS") != nullptr;
                    const size_t end = ticks ? ch.buf.size() : (size_t)ch.buf_frames * (size_t)s.channels;
                    if (keepf) last.assign(ch.buf.begin() + (long)(end - (size_t)s.channels), ch.buf.begin() + (long)end);
                    const int chunk = 4096;
                    ch.buf.assign((size_t)(chunk + 1) * s.channels, 0);
                    if (keepf) memcpy(ch.buf.data(), last.data(), (size_t)s.channels * 2);
                    int n = s.read(ch.buf.data() + keepf * s.channels, chunk);
                    if (n <= 0 && j.round) { s.seek(0); ch.mix_played = 0; n = s.read(ch.buf.data() + keepf * s.channels, chunk); }
                    if (n <= 0) { ch.ended = true; break; }
                    ch.buf_pos -= (ch.buf_frames > 0 ? ch.buf_frames - 1 : 0);
                    if (ch.buf_pos < 0) ch.buf_pos = 0;
                    ch.buf_frames = n + keepf;
                }
                if (ch.ended) break;
                // as many as lie in the unpacked part (two divisions a sample went before, on the Vita
                // more than all the rest of it)
                const int16_t *src = ch.buf.data();
                const int from = i, last = ch.buf_frames - 1;
                double pos = ch.buf_pos;
                if (step == 1.0 && pos == (double)(int)pos && v0 == v1) {   // sample for sample, at one volume
                    const int k = (int)pos, n = std::min(frames - i, last - k);
                    const int16_t *l = src + (size_t)k * nc, *r = nc == 1 ? l : l + 1;
                    float *o = &acc[(size_t)i * 2], *sd = &send[(size_t)i];
                    for (int m = 0; m < n; m++, l += nc, r += nc) {
                        const float xl = (float)*l * v0, xr = (float)*r * v0;
                        o[2 * m] += xl * gl;
                        o[2 * m + 1] += xr * gr;
                        sd[m] += 0.5f * xl * j.send;
                        sd[m] += 0.5f * xr * j.send;
                    }
                    i += n;
                    pos += n;
                } else {
                    for (; i < frames; i++) {
                        const int k = (int)pos;
                        if (k + 1 > last) break;
                        const float f = (float)(pos - k);
                        const float vol = v0 == v1 ? v0 : v0 + (v1 - v0) * (float)i / frames;
                        for (int c = 0; c < 2; c++) {
                            const int sc = nc == 1 ? 0 : c;
                            const float a = src[(size_t)k * nc + sc], b = src[(size_t)(k + 1) * nc + sc];
                            const float x = (a + (b - a) * f) * vol;
                            acc[(size_t)i * 2 + c] += x * (c ? gr : gl);
                            send[i] += 0.5f * x * j.send;
                        }
                        pos += step;
                    }
                }
                ch.buf_pos = pos;
                ch.mix_played += (i - from) * per;
            }
            ch.volume = j.target;
        }
    }
    if (!mix_locked) lk.lock();
    reverb_->run(send.data(), acc.data(), frames & ~1);   // (its settings are the game's: under the lock)
    for (const Job &j : jobs)
        if (!j.ch->seek_pending) { j.ch->played = j.ch->mix_played; j.ch->over = j.ch->ended; }
    lk.unlock();
    jobs.clear();
    for (int i = 0; i < frames * 2; i++) {
        float x = acc[i];
        out[i] = (int16_t)(x > 32767.f ? 32767 : x < -32768.f ? -32768 : x);
    }
}

SoundSystem &sound_system(ScriptManager &m) {
    static std::unique_ptr<SoundSystem> s;
    static ResourceSystem *owner = nullptr;
    if (!s || owner != &m.resources()) {
        owner = &m.resources();
        s.reset(new SoundSystem());
    }
    return *s;
}

}  // namespace tt
