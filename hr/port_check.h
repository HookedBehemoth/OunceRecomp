// The port check: one port output against the engine's value handed over for it (a check value), logged per item and
// present as "hr port check: <item> at present P: equal (N words)" or "... differs at word W (port X, engine Y), D of N
// words differ" (words 4 bytes; a tail shorter than a word is compared as its bytes). A size mismatch is logged as such.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace hr {

/// Logs the comparison to stderr and returns true when the two are byte-equal
inline bool port_check(const char* item, long long present, const void* port, size_t port_size, const void* engine,
                       size_t engine_size) {
    if (port_size != engine_size) {
        std::fprintf(stderr, "hr port check: %s at present %lld: size differs (port %zu bytes, engine %zu)\n", item, present,
                     port_size, engine_size);
        return false;
    }
    const auto* a = static_cast<const uint8_t*>(port);
    const auto* b = static_cast<const uint8_t*>(engine);
    const size_t words = (port_size + 3) / 4;
    size_t first = words, diff = 0;
    uint32_t fa = 0, fb = 0;
    for (size_t w = 0; w < words; w++) {
        const size_t n = port_size - 4 * w < 4 ? port_size - 4 * w : 4;
        uint32_t x = 0, y = 0;
        std::memcpy(&x, a + 4 * w, n), std::memcpy(&y, b + 4 * w, n);
        if (x == y) continue;
        if (diff++ == 0) first = w, fa = x, fb = y;
    }
    if (!diff) {
        std::fprintf(stderr, "hr port check: %s at present %lld: equal (%zu words)\n", item, present, words);
        return true;
    }
    std::fprintf(stderr, "hr port check: %s at present %lld: differs at word %zu (+%#zx: port %08x, engine %08x), %zu of %zu words differ\n",
                 item, present, first, 4 * first, fa, fb, diff, words);
    return false;
}

}  // namespace hr
