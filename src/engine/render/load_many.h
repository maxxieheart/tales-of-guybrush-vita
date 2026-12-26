// Many files read, unpacked and worked on by all the processor's cores at once (platform/jobs.h): a new
// location's models and pictures while the loading screen is up (Renderer::load_ahead).
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace tt {

class ResourceSystem;

// a file's bytes as read; `data` null: missing, or not readable
struct FileBytes {
    std::unique_ptr<uint8_t[]> data;
    size_t size = 0;
};

// For every names[i]: work(i, bytes) on whichever thread finished reading it (it may let go of `bytes`
// before it is done), then take(i) on the calling thread, one file after another. Files that are not there:
// take(i) alone. The files are read in the order they lie in the archives, each chunk of a
// compressed archive once; at most `at_once` bytes of files are on their way from reading to take(i).
// One call at a time, from the thread that uses the job threads otherwise (the drawing's).
// The reading itself is done by one thread more: the card and the cores work at the same time (read-inline.txt: by
// the thread that needs the bytes first).
// `read`: what reading alone took (for the log) is added there: beside the rest, not on top of it.
struct ReadCost { size_t reads = 0, bytes = 0; uint64_t us = 0; };
void load_many(ResourceSystem &res, const std::vector<std::string> &names,
               const std::function<void(size_t i, FileBytes &bytes)> &work,
               const std::function<void(size_t i)> &take, size_t at_once, ReadCost *read = nullptr);

}  // namespace tt
