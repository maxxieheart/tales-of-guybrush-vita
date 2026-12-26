#include "ttarch.h"
#include "meta/meta.h"
#include "script/lenc.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <new>
#include <strings.h>
#include <zlib.h>

#include "platform.h"

namespace tt {

namespace {

uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

bool inflate_raw(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, size_t *out) {
    z_stream z{};
    if (inflateInit2(&z, -15) != Z_OK) return false;
    z.next_in = const_cast<uint8_t *>(src);
    z.avail_in = (uInt)n;
    z.next_out = dst;
    z.avail_out = (uInt)cap;
    int r = inflate(&z, Z_FINISH);
    *out = z.total_out;
    inflateEnd(&z);
    return r == Z_STREAM_END;
}

// The same for a chunk of an encrypted archive: every whole 8 bytes of it are Blowfish with the scripts' key, what is
// left over at its end is not. Decrypted piece by piece, so nothing of the chunk's size is needed (any thread).
bool inflate_encrypted(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, size_t *out) {
    z_stream z{};
    if (inflateInit2(&z, -15) != Z_OK) return false;
    z.next_out = dst;
    z.avail_out = (uInt)cap;
    uint8_t piece[2048];
    int r = Z_OK;
    while (n && r == Z_OK) {
        const size_t k = std::min(n, sizeof piece);
        memcpy(piece, src, k);
        lenc::decrypt(piece, k);
        src += k;
        n -= k;
        z.next_in = piece;
        z.avail_in = (uInt)k;
        r = inflate(&z, Z_NO_FLUSH);
    }
    *out = z.total_out;
    inflateEnd(&z);
    return r == Z_STREAM_END;
}

// Little reader over the file table.
struct Cursor {
    const uint8_t *p, *end;
    bool ok = true;
    uint32_t u32() {
        if (end - p < 4) { ok = false; return 0; }
        uint32_t v = le32(p); p += 4; return v;
    }
    std::string str() {
        uint32_t n = u32();
        if (!ok || (uint32_t)(end - p) < n) { ok = false; return {}; }
        std::string s((const char *)p, n); p += n; return s;
    }
};

}  // namespace

TTArchive::~TTArchive() { close(); }

void TTArchive::close() {
    if (f_) plat_file_close(f_);
    f_ = nullptr;
    chunks_.clear(); chunk_off_.clear(); folders_.clear(); entries_.clear(); cache_.clear();
    cached_ = -1;
}

bool TTArchive::fail(const char *what) {
    error_ = what;
    close();
    return false;
}

bool TTArchive::open(const char *rel_path) {
    close();
    f_ = plat_file_open(rel_path);
    if (!f_) return fail("cannot open file");
    auto rd = [&](uint32_t &v) {
        uint8_t b[4];
        if (plat_file_read(f_, b, 4) != 4) return false;
        v = le32(b); return true;
    };
    uint32_t info_mode, type2, files_mode, nchunks;
    // version 7: the Wii build's archives (a Wii copy, read only to compare its data with
    // the PC's): no flag byte before the table size, table and blocks zlib-wrapped
    if (!rd(version_) || (version_ != 7 && version_ != 8 && version_ != 9)) return fail("not a ttarch version 7/8/9");
    if (version_ == 8) meta_use_pc_layouts(true);   // the PC 2011 build's data: its class layouts
    // (version 7, the Wii: TOMI_WII_PC_LAYOUTS=1 tries the PC's layouts for its files - a test)
    if (version_ == 7 && getenv("TOMI_WII_PC_LAYOUTS")) meta_use_pc_layouts(true);
    if (!rd(info_mode) || !rd(type2) || !rd(files_mode) || !rd(nchunks)) return fail("short header");
    // 1 (chapters 3 and 4, PC): encrypted with the scripts' key, the chunks as they are packed, the file table unpacked
    if (info_mode > 1) return fail("unknown kind of encryption");
    encrypted_ = info_mode == 1;
    std::string why;
    if (encrypted_ && !lenc::ready() && !lenc::init_from_data(&why)) return fail("encrypted, and no MonkeyIsland10<n>.exe with its key");
    if (nchunks > 1u << 20) return fail("bad chunk count");
    if (encrypted_ && !nchunks) return fail("encrypted, but not in chunks");
    chunks_.resize(nchunks);
    for (auto &c : chunks_) if (!rd(c)) return fail("short chunk table");
    uint32_t data_size, prio, prio2, z1, z2, chunk_kb, crc = 0, info_size, zsize = 0;
    if (!rd(data_size) || !rd(prio) || !rd(prio2) || !rd(z1) || !rd(z2) || !rd(chunk_kb)) return fail("short header");
    uint8_t b1 = 0;
    if (version_ >= 8 && plat_file_read(f_, &b1, 1) != 1) return fail("short header");
    if (version_ >= 9 && !rd(crc)) return fail("short header");
    if (!rd(info_size) || info_size > 64u << 20) return fail("bad file table size");
    chunk_size_ = chunk_kb * 1024;

    std::vector<uint8_t> info(info_size);
    if (files_mode == 2) {                       // compressed archive: table is raw deflate
        if (!rd(zsize) || zsize > 64u << 20) return fail("bad compressed table size");
        std::vector<uint8_t> z(zsize);
        size_t got;
        if (plat_file_read(f_, z.data(), zsize) != zsize) return fail("cannot inflate file table");
        const size_t zh = zsize > 2 && z[0] == 0x78 ? 2 : 0;   // zlib-wrapped (version 7)
        if (!inflate_raw(z.data() + zh, zsize - zh, info.data(), info.size(), &got) || got != info_size)
            return fail("cannot inflate file table");
    } else if (plat_file_read(f_, info.data(), info_size) != info_size) {
        return fail("short file table");
    }
    if (encrypted_) lenc::decrypt(info.data(), info.size());
    data_start_ = 4 * 5 + 4 * (long)nchunks + 4 * 6 + (version_ >= 8 ? 1 : 0) + (version_ >= 9 ? 4 : 0) + 4 +
                  (files_mode == 2 ? 4 + (long)zsize : (long)info_size);

    Cursor c{info.data(), info.data() + info.size()};
    uint32_t nf = c.u32();
    for (uint32_t i = 0; c.ok && i < nf; i++) folders_.push_back(c.str());
    uint32_t n = c.u32();
    for (uint32_t i = 0; c.ok && i < n; i++) {
        Entry e;
        e.name = c.str();
        c.u32();                                 // always 0
        e.offset = c.u32();
        e.size = c.u32();
        entries_.push_back(std::move(e));
    }
    if (!c.ok) return fail("truncated file table");

    long o = data_start_;
    for (uint32_t s : chunks_) { chunk_off_.push_back(o); o += s; }
    return true;
}

const TTArchive::Entry *TTArchive::find(const char *name) const {
    for (const auto &e : entries_)
        if (strcasecmp(e.name.c_str(), name) == 0) return &e;
    return nullptr;
}

size_t TTArchive::read_at_once() {
    static const size_t n = [] {
        PlatFile *f = plat_file_open("small-reads.txt");
        if (f) plat_file_close(f);
        if (f) plat_log(PLAT_LOG_INFO, "small-reads.txt: on");
        return f || getenv("TOMI_SMALL_READS") ? (size_t)0 : (size_t)512 << 10;
    }();
    return n;
}

bool TTArchive::read_packed(size_t first, size_t n, Packed &out) {
    if (!f_ || !n || first + n > chunks_.size()) return false;
    // (from a whole 4 KB of the file, into memory that starts at a whole 64 bytes: how a storage device likes it)
    const long from = chunk_off_[first], at = read_at_once() ? from & ~4095L : from;
    const size_t bytes = (size_t)(chunk_off_[first + n - 1] + (long)chunks_[first + n - 1] - at);
    out.room_.reset(new (std::nothrow) uint8_t[bytes + 63]);
    if (!out.room_) return false;
    uint8_t *p = (uint8_t *)(((uintptr_t)out.room_.get() + 63) & ~(uintptr_t)63);
    out.first = first;
    out.n = n;
    out.at_ = p + (from - at);
    out.off_ = chunk_off_.data();
    return plat_file_seek(f_, at) == 0 && plat_file_read(f_, p, bytes) == bytes;
}

bool TTArchive::unpack(const uint8_t *z, size_t size, uint8_t *dst, size_t cap, size_t &got) const {
    if (encrypted_) return inflate_encrypted(z, size, dst, cap, &got);
    const size_t zh = version_ == 7 && size > 2 && z[0] == 0x78 ? 2 : 0;   // zlib-wrapped (version 7)
    return inflate_raw(z + zh, size - zh, dst, cap, &got);
}

bool TTArchive::read_range(uint32_t offset, uint32_t size, uint8_t *dst) {
    if (!f_) return false;
    if (chunks_.empty()) {
        return plat_file_seek(f_, data_start_ + (long)offset) == 0 && plat_file_read(f_, dst, size) == size;
    }
    Packed z;
    while (size) {
        const size_t ci = offset / chunk_size_, co = offset % chunk_size_;
        if ((long)ci != cached_) {
            if (ci < z.first || ci >= z.first + z.n) {   // the chunks it still needs, as many as go into one read
                const size_t last = std::min<size_t>((size_t)(((uint64_t)offset + size - 1) / chunk_size_), chunks_.size() - 1);
                size_t n = 1;
                for (size_t bytes = packed_size(ci); ci + n <= last && bytes + packed_size(ci + n) <= read_at_once(); n++) bytes += packed_size(ci + n);
                if (!read_packed(ci, n, z)) return false;
            }
            if (!co && size >= chunk_size_) {   // all of the chunk is wanted: unpacked in its place
                size_t got;
                if (!unpack(z.bytes(ci), packed_size(ci), dst, chunk_size_, got) || got != chunk_size_) return false;
                dst += chunk_size_; offset += chunk_size_; size -= chunk_size_;
                continue;
            }
            cached_ = -1;
            cache_.resize(chunk_size_);
            size_t got;
            if (!unpack(z.bytes(ci), packed_size(ci), cache_.data(), cache_.size(), got)) return false;
            cache_.resize(got);
            cached_ = (long)ci;
        }
        if (co >= cache_.size()) return false;
        size_t k = cache_.size() - co;
        if (k > size) k = size;
        memcpy(dst, cache_.data() + co, k);
        dst += k; offset += (uint32_t)k; size -= (uint32_t)k;
    }
    return true;
}

bool TTArchive::read(const Entry &e, std::vector<uint8_t> &out) {
    out.resize(e.size);
    return read_range(e.offset, e.size, out.data());
}

}  // namespace tt
