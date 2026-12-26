// See load_many.h.
#include "render/load_many.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <new>
#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#else
#include <chrono>
#include <condition_variable>
#include <system_error>
#include <thread>
#endif

extern "C" {
#include "jobs.h"
}
#include "platform.h"
#include "resource.h"

namespace tt {

namespace {

struct File {
    size_t index = 0;                   // in the caller's names
    ResourceSystem::Where at{};
    FileBytes bytes;
    std::atomic<int> left{0};           // pieces of the batch that still bring bytes of it
    std::atomic<bool> bad{false};
    int p0 = 0, p1 = 0;                 // those pieces
};

// chunks that lie one behind the other and are all wanted, brought by one read (TTArchive::read_at_once)
struct Run {
    bool has(const TTArchive *a, size_t c) const { return ar == a && c >= first && c < first + n; }
    TTArchive *ar = nullptr;
    int order = 0;                      // (the archive's)
    size_t first = 0, n = 0, bytes = 0;
    TTArchive::Packed packed;
    bool ok = false;
    std::atomic<bool> there{false};     // read (`ok`: well)
    std::atomic<int> left{1};           // who still needs it: pieces, the reader, and the batches to come as one
};

void nap() {
#ifdef __vita__
    sceKernelDelayThread(200);
#else
    std::this_thread::sleep_for(std::chrono::microseconds(200));
#endif
}

// The thread that reads, one job at a time. Made the first time it is wanted, it stays and waits for the next (the Vita:
// the way of the update's thread, app/update_worker.h).
class ReadingThread {
public:
    // false: there is no thread to be had
    bool run(void (*job)(void *), void *ctx) {
        if (!tried_) {
            tried_ = true;
            made_ = make();
            if (!made_) plat_log(PLAT_LOG_WARN, "reading thread: not started");
        }
        if (!made_) return false;
        job_ = job;
        ctx_ = ctx;
#ifdef __vita__
        sceKernelSignalSema(go_, 1);
#else
        { std::lock_guard<std::mutex> g(m_); go_ = true; }
        cv_.notify_all();
#endif
        return true;
    }
    // until the job is done
    void wait() {
#ifdef __vita__
        sceKernelWaitSema(done_, 1, nullptr);
#else
        std::unique_lock<std::mutex> g(m_);
        cv_.wait(g, [this] { return done_; });
        done_ = false;
#endif
    }

private:
    bool tried_ = false, made_ = false;
    void (*job_)(void *) = nullptr;
    void *ctx_ = nullptr;
#ifdef __vita__
    SceUID go_ = -1, done_ = -1;
    bool make() {
        go_ = sceKernelCreateSema("tomi_reader_go", 0, 0, 1, nullptr);
        done_ = sceKernelCreateSema("tomi_reader_done", 0, 0, 1, nullptr);
        // (before the helpers' 0x10000100, for it hardly computes; any core, 64 KB stack)
        const SceUID t = go_ >= 0 && done_ >= 0 ? sceKernelCreateThread("tomi_reader", entry, 0x100000fc, 0x10000, 0, 0, nullptr) : -1;
        ReadingThread *self = this;
        return t >= 0 && sceKernelStartThread(t, sizeof self, &self) >= 0;
    }
    static int entry(SceSize, void *argp) {
        ReadingThread *r = *(ReadingThread **)argp;
        for (;;) {
            sceKernelWaitSema(r->go_, 1, nullptr);
            r->job_(r->ctx_);
            sceKernelSignalSema(r->done_, 1);
        }
        return 0;
    }
#else
    std::mutex m_;
    std::condition_variable cv_;
    bool go_ = false, done_ = false;
    bool make() {
        try {
            std::thread([this] {
                for (;;) {
                    {
                        std::unique_lock<std::mutex> g(m_);
                        cv_.wait(g, [this] { return go_; });
                        go_ = false;
                    }
                    job_(ctx_);
                    { std::lock_guard<std::mutex> g(m_); done_ = true; }
                    cv_.notify_all();
                }
            }).detach();
        } catch (const std::system_error &) {
            return false;
        }
        return true;
    }
#endif
};
ReadingThread &g_reading = *new ReadingThread;   // (never taken down: its thread waits in it when the program ends)

// Reads the runs one after the other on a thread of its own, a few of them ahead of the unpacking: so the card and the
// cores work at the same time (read by the thread that needs it first, a run held up the others too, and the card
// stood still while they unpacked). Without that thread the first piece of a run reads it: for a thing or two in play,
// chunk by chunk (small-reads.txt), or with read-inline.txt in the data folder / TOMI_READ_INLINE=1
class Reader {
public:
    Reader(ResourceSystem &res, size_t most) : res_(res), most_(most) {}
    ~Reader() { finish(); }
    void finish() {
        stop_ = true;
        if (on_) g_reading.wait();
        on_ = false;
    }
    std::vector<std::unique_ptr<Run>> runs;
    ReadCost cost;                      // (the reading thread's, or under the archives' lock)

    void start() {
        static const bool off = [] {
            if (getenv("TOMI_READ_INLINE")) return true;
            PlatFile *f = plat_file_open("read-inline.txt");
            if (f) plat_file_close(f);
            if (f) plat_log(PLAT_LOG_INFO, "read-inline.txt: on");
            return f != nullptr;
        }();
        if (off || runs.size() < 4 || !TTArchive::read_at_once()) return;
        for (auto &r : runs) r->left.fetch_add(1, std::memory_order_relaxed);
        on_ = g_reading.run([](void *me) { ((Reader *)me)->loop(); }, this);
        if (!on_) for (auto &r : runs) r->left.fetch_sub(1, std::memory_order_relaxed);
    }
    // the run is there when this returns
    void wait(Run &r) {
        if (!on_) {
            ResourceSystem::Turn g(res_);
            if (!r.there) read(r);
        }
        if (r.there.load(std::memory_order_acquire)) return;
        waiting_.fetch_add(1);
        while (!r.there.load(std::memory_order_acquire)) nap();
        waiting_.fetch_sub(1);
    }
    // one of those who need it does no more
    void done(Run &r) {
        if (r.left.fetch_sub(1, std::memory_order_acq_rel) != 1) return;
        r.packed = TTArchive::Packed();
        if (r.there) ahead_.fetch_sub(r.bytes, std::memory_order_relaxed);
    }

private:
    void read(Run &r) {   // (under the archives' lock)
        const uint64_t t0 = plat_ticks_us();
        r.ok = r.ar->read_packed(r.first, r.n, r.packed);
        cost.reads++;
        cost.bytes += r.bytes;
        cost.us += plat_ticks_us() - t0;
        ahead_.fetch_add(r.bytes, std::memory_order_relaxed);
        r.there.store(true, std::memory_order_release);
    }
    void loop() {
        for (auto &r : runs) {
            // (never while somebody waits for a run: that could be one that lets nobody go on)
            while (!stop_ && !waiting_ && ahead_.load(std::memory_order_relaxed) > 0 &&
                   ahead_.load(std::memory_order_relaxed) + r->bytes > most_) nap();
            if (stop_) return;
            if (r->left.load(std::memory_order_acquire) == 1) continue;   // (its files found no memory: nobody waits for it)
            {
                ResourceSystem::Turn g(res_);
                read(*r);
            }
            done(*r);
            if (res_.wanted()) nap();   // (the game's own small reads: not behind all of this)
        }
    }
    ResourceSystem &res_;
    const size_t most_;                 // so much read and not yet unpacked, at most
    std::atomic<size_t> ahead_{0};
    std::atomic<int> waiting_{0};       // who waits for a run now
    std::atomic<bool> stop_{false};
    bool on_ = false;
};

// a chunk of a compressed archive, with the files of the batch that have bytes in it; or (chunk -1) one
// file of an archive that is not compressed
struct Piece {
    TTArchive *ar = nullptr;
    long chunk = -1;
    size_t f0 = 0, f1 = 0;
    Run *run = nullptr;
};

struct Batch {
    ResourceSystem *res = nullptr;
    Reader *reader = nullptr;
    std::vector<std::unique_ptr<File>> files;
    std::vector<Piece> pieces;
    const std::function<void(size_t, FileBytes &)> *work = nullptr;
};

void read_piece(Batch &b, const Piece &p) {
    if (p.chunk < 0) {
        File &f = *b.files[p.f0];
        ResourceSystem::Turn g(*b.res);
        if (!p.ar->read_range(f.at.e->offset, f.at.e->size, f.bytes.data.get())) f.bad = true;
        return;
    }
    Run &run = *p.run;
    struct Done {   // (its memory goes with the last who needs it, however this ends)
        Reader &reader;
        Run &r;
        ~Done() { reader.done(r); }
    } done{*b.reader, run};
    b.reader->wait(run);
    bool ok = run.ok;
    const uint8_t *packed = ok ? run.packed.bytes((size_t)p.chunk) : nullptr;
    const size_t packed_size = p.ar->packed_size((size_t)p.chunk);
    const uint64_t size = p.ar->chunk_size(), c0 = (uint64_t)p.chunk * size;
    const File &first = *b.files[p.f0];
    const uint64_t a0 = first.at.e->offset, a1 = a0 + first.at.e->size;
    size_t got = 0;
    if (ok && p.f1 == p.f0 + 1 && a0 <= c0 && a1 >= c0 + size) {   // all of it one file's: unpacked in its place
        ok = p.ar->unpack(packed, packed_size, first.bytes.data.get() + (c0 - a0), (size_t)size, got) && got == size;
    } else if (ok) {
        std::unique_ptr<uint8_t[]> buf(new uint8_t[(size_t)size]);
        ok = p.ar->unpack(packed, packed_size, buf.get(), (size_t)size, got);
        for (size_t k = p.f0; ok && k < p.f1; k++) {
            File &f = *b.files[k];
            const uint64_t f0 = f.at.e->offset, f1 = f0 + f.at.e->size;
            const uint64_t from = std::max(f0, c0), to = std::min(f1, c0 + size);
            if (from >= to) continue;
            if (to - c0 > got) { f.bad = true; continue; }
            memcpy(f.bytes.data.get() + (from - f0), buf.get() + (from - c0), (size_t)(to - from));
        }
    }
    if (!ok)
        for (size_t k = p.f0; k < p.f1; k++) b.files[k]->bad = true;
}

void run_piece(void *ctx, int i) {
    Batch &b = *(Batch *)ctx;
    const Piece &p = b.pieces[(size_t)i];
    try {
        read_piece(b, p);
    } catch (const std::bad_alloc &) {   // (no room to unpack in: these files are read again when they are drawn)
        for (size_t k = p.f0; k < p.f1; k++) b.files[k]->bad = true;
    }
    for (size_t k = p.f0; k < p.f1; k++) {
        File &f = *b.files[k];
        if (f.left.fetch_sub(1, std::memory_order_acq_rel) != 1) continue;
        // its last bytes: worked on right here
        if (f.bad) f.bytes = FileBytes();
        try {
            (*b.work)(f.index, f.bytes);
        } catch (const std::bad_alloc &) {
        }
        f.bytes = FileBytes();
    }
}

}  // namespace

void load_many(ResourceSystem &res, const std::vector<std::string> &names,
               const std::function<void(size_t i, FileBytes &bytes)> &work,
               const std::function<void(size_t i)> &take, size_t at_once, ReadCost *read) {
    struct Ref { size_t index; ResourceSystem::Where at; };
    std::vector<Ref> refs;
    std::vector<size_t> missing;
    for (size_t i = 0; i < names.size(); i++) {
        ResourceSystem::Where w{};
        if (res.find(names[i], w)) refs.push_back({i, w});
        else missing.push_back(i);
    }
    std::sort(refs.begin(), refs.end(), [](const Ref &a, const Ref &b) {
        if (a.at.order != b.at.order) return a.at.order < b.at.order;
        return a.at.e->offset != b.at.e->offset ? a.at.e->offset < b.at.e->offset : a.index < b.index;
    });
    // a file's chunks, the first and the last (-1: read whole, as one piece - a file of an archive that is not compressed,
    // or one of more chunks than a batch has pieces, 16 MB)
    auto span = [](const Ref &r, long &c0, long &c1) {
        const TTArchive::Entry &e = *r.at.e;
        const uint64_t size = r.at.ar->chunk_size();
        const bool chunks = r.at.ar->compressed() && size && e.size && (e.offset + (uint64_t)e.size - 1) / size - e.offset / size < JOBS_MAX;
        c0 = chunks ? (long)(e.offset / size) : -1;
        c1 = chunks ? (long)((e.offset + (uint64_t)e.size - 1) / size) : -1;
        return chunks;
    };
    // all the reading there will be
    Reader reader(res, at_once / 2);
    {
        const TTArchive *ar = nullptr;
        long last = -2, c0, c1;
        for (const Ref &r : refs) {
            if (!span(r, c0, c1)) continue;
            if (r.at.ar == ar && c0 == last) c0++;   // (it begins in the chunk where the one before ends)
            for (long c = c0; c <= c1; c++) {
                const size_t bytes = r.at.ar->packed_size((size_t)c);
                if (r.at.ar != ar || c != last + 1 || reader.runs.back()->bytes + bytes > TTArchive::read_at_once()) {
                    auto run = std::make_unique<Run>();
                    run->ar = r.at.ar;
                    run->order = r.at.order;
                    run->first = (size_t)c;
                    reader.runs.push_back(std::move(run));
                }
                reader.runs.back()->n++;
                reader.runs.back()->bytes += bytes;
                ar = r.at.ar;
                last = c;
            }
        }
    }
    reader.start();
    size_t run_at = 0, held = 0;   // the run that the next piece comes from; the first that batches to come may need
    for (size_t at = 0; at < refs.size();) {
        Batch b;
        b.res = &res;
        b.reader = &reader;
        b.work = &work;
        size_t bytes = 0;
        for (; at < refs.size(); at++) {
            const Ref &r = refs[at];
            const TTArchive::Entry &e = *r.at.e;
            long c0, c1;
            const bool chunks = span(r, c0, c1);
            const bool shares = chunks && !b.pieces.empty() && b.pieces.back().ar == r.at.ar && b.pieces.back().chunk == c0;
            const size_t more = (chunks ? (size_t)(c1 - c0 + 1) : 1) - (shares ? 1 : 0);
            if (!b.files.empty() && (bytes + e.size > at_once || b.pieces.size() + more > JOBS_MAX)) break;
            auto f = std::make_unique<File>();
            f->index = r.index;
            f->at = r.at;
            f->bytes.data.reset(new (std::nothrow) uint8_t[e.size ? e.size : 1]);
            f->bytes.size = e.size;
            if (!f->bytes.data) {   // (no room now: read when it is drawn; the files taken so far go first)
                if (!b.files.empty()) break;
                missing.push_back(r.index);
                continue;
            }
            const size_t me = b.files.size();
            f->p0 = (int)b.pieces.size() - (shares ? 1 : 0);
            if (shares) b.pieces.back().f1 = me + 1;
            for (long c = c0 + (shares ? 1 : 0); c <= c1; c++) {
                Piece p{r.at.ar, c, me, me + 1};
                if (chunks) {
                    while (!reader.runs[run_at]->has(r.at.ar, (size_t)c)) run_at++;
                    p.run = reader.runs[run_at].get();
                    p.run->left.fetch_add(1, std::memory_order_relaxed);
                }
                b.pieces.push_back(p);
            }
            f->p1 = (int)b.pieces.size();
            f->left = f->p1 - f->p0;
            bytes += e.size;
            b.files.push_back(std::move(f));
        }
        for (long c0, c1; held < reader.runs.size(); held++) {   // (the runs that end before the next batch begins)
            Run &r = *reader.runs[held];
            if (at < refs.size() && r.order >= refs[at].at.order &&
                (r.order > refs[at].at.order || !span(refs[at], c0, c1) || r.first + r.n > (size_t)c0)) break;
            reader.done(r);
        }
        if (b.files.empty()) continue;
        jobs_start(run_piece, &b, (int)b.pieces.size());
        for (const auto &f : b.files) {
            for (int p = f->p0; p < f->p1; p++) jobs_wait(p);
            take(f->index);
        }
        jobs_finish();
    }
    reader.finish();   // (nobody needs what it may not have read)
    if (read) {
        read->reads += reader.cost.reads;
        read->bytes += reader.cost.bytes;
        read->us += reader.cost.us;
    }
    for (size_t i : missing) take(i);
}

}  // namespace tt
