// The sizes of the small blocks that each thread keeps for itself (blocks.cpp; apart for tests/blocks_check.cpp).
//
// malloc puts one word before each block and hands them out in units of two: what it gives for n bytes is unit x k - word. The classes up to 512
// bytes are exactly those, so nothing is given away; above there are eight steps to each doubling, up to 8 KB.
#pragma once

#include <cstddef>
#include <cstdint>

namespace blocks {

enum : unsigned { kWord = sizeof(void *), kUnit = 2 * kWord, kSmall = 512 / kUnit - 1, kClasses = kSmall + 32 };
enum : size_t { kLeast = 2 * kUnit - kWord, kLargest = 8192 - kWord };   // (the smallest class's blocks; the largest's)

inline unsigned octave(uint32_t x) { return 31 - (unsigned)__builtin_clz(x); }   // (the highest bit of x)

// the smallest class whose blocks hold n bytes (n <= kLargest)
inline unsigned class_for(size_t n) {
    if (n <= kLeast) return 0;
    if (n <= 512 - kWord) return (unsigned)((n + kWord + kUnit - 1) / kUnit) - 2;
    const uint32_t x = (uint32_t)n + kWord - 1;
    const unsigned e = octave(x);
    return kSmall + (e - 9) * 8 + (x >> (e - 3)) - 8;
}
// how many bytes its blocks hold, at least
inline size_t class_size(unsigned c) {
    if (c < kSmall) return (size_t)kUnit * (c + 2) - kWord;
    c -= kSmall;
    return ((size_t)(c % 8 + 9) << (c / 8 + 6)) - kWord;
}
// the largest class that a block of `have` bytes can serve; -1: none (too small, or so large that it would be given away)
inline int class_of(size_t have) {
    if (have < kLeast || have >= kLargest + 1024) return -1;
    const uint32_t x = (uint32_t)have + kWord;
    if (x < 576) return x >= 512 ? (int)kSmall - 1 : (int)(x / kUnit) - 2;
    const unsigned e = octave(x), c = kSmall + (e - 9) * 8 + (x >> (e - 3)) - 9;
    return (int)(c < kClasses ? c : kClasses - 1);
}

}  // namespace blocks
