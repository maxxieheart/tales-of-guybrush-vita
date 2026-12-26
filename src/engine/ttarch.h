// Telltale .ttarch archives, versions 8 (PC 2011) and 9 (iPad / iPhone).
// Format: docs/formats.md section 1 (worked out from the files; tools/formats/ttarch.py is the
// Python twin used for surveys). The original reader is TTArchive (iPad build:
// GameEngine/TTArchive*.cpp); names here follow the file layout, not yet its code.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct PlatFile;

namespace tt {

class TTArchive {
public:
    struct Entry {
        std::string name;    // as stored (lower case in all archives seen so far)
        uint32_t offset;     // into the uncompressed data block
        uint32_t size;
    };

    TTArchive() = default;
    ~TTArchive();
    TTArchive(const TTArchive &) = delete;
    TTArchive &operator=(const TTArchive &) = delete;

    // Opens an archive under the data root (plat_file_open). false + error() on failure.
    bool open(const char *rel_path);
    void close();

    const std::vector<Entry> &entries() const { return entries_; }
    const std::vector<std::string> &folders() const { return folders_; }
    const Entry *find(const char *name) const;   // case-insensitive
    // Reads a whole file; false on a read / inflate error.
    bool read(const Entry &e, std::vector<uint8_t> &out);
    bool read_range(uint32_t offset, uint32_t size, uint8_t *dst);

    uint32_t version() const { return version_; }
    bool compressed() const { return !chunks_.empty(); }
    // A compressed archive's chunks, read and unpacked apart (render/load_many.h): read_packed one
    // reader at a time, like read(); unpack from any thread.
    uint32_t chunk_size() const { return chunk_size_; }   // unpacked
    size_t packed_size(size_t i) const { return i < chunks_.size() ? chunks_[i] : 0; }
    // chunks first .. first + n - 1 in one read (they lie one behind the other)
    struct Packed {
        const uint8_t *bytes(size_t i) const { return at_ + (off_[i] - off_[first]); }   // chunk i's
        size_t first = 0, n = 0;
    private:
        friend class TTArchive;
        std::unique_ptr<uint8_t[]> room_;
        const uint8_t *at_ = nullptr;     // where the first one starts
        const long *off_ = nullptr;
    };
    bool read_packed(size_t first, size_t n, Packed &out);
    bool unpack(const uint8_t *packed, size_t size, uint8_t *dst, size_t cap, size_t &got) const;
    // How much is read at once where more than one chunk is wanted: a read of the Vita's memory card has its price
    // however little it brings, and a chunk is ~40 KB of it - the dock's models and pictures were 540 reads, now 130.
    // small-reads.txt in the data folder / TOMI_SMALL_READS=1: chunk by chunk, as before
    static size_t read_at_once();
    const std::string &error() const { return error_; }

private:
    bool fail(const char *what);

    PlatFile *f_ = nullptr;
    uint32_t version_ = 0, chunk_size_ = 0;
    bool encrypted_ = false;             // the chunks, with the scripts' key (script/lenc.h)
    long data_start_ = 0;
    std::vector<uint32_t> chunks_;       // compressed sizes
    std::vector<long> chunk_off_;        // file offsets
    std::vector<std::string> folders_;
    std::vector<Entry> entries_;
    std::vector<uint8_t> cache_;         // one inflated chunk
    long cached_ = -1;
    std::string error_;
};

}  // namespace tt
