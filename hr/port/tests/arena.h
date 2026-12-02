// Test support for the hosts of arena.py's cases: the arena mapped at the emulator's address, the call log replayed in
// order, this program's vtables put in for the call and taken out again, every word compared: exactly, unless the host
// declares it as a float with floats().
#pragma once
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

#include "agl/agl_DrawContext.h"
#include "port/tests/libs_compare.h"

namespace arena {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x200000;
constexpr uint32_t kTagFlush = 100;

struct Entry {
    uint32_t tag;
    std::vector<uint64_t> w;
};
inline std::vector<Entry> g_log;
inline size_t g_pos;
inline std::string g_why;
inline uint32_t g_align;
inline std::vector<uint8_t> g_want;   // the arena after the engine
inline uint32_t g_want_word;   // the engine's word of the offset skip is asked about
inline bool g_exact;   // (no effect: every word that is not declared with floats() is compared exactly)
struct FloatRange { uint64_t begin, end; float tolerance, absolute; };
inline std::vector<FloatRange> g_floats;   // the case's words compared as floats
inline std::FILE* g_file;
inline std::vector<std::pair<uint64_t, uint64_t>> g_saved;

inline void rd(void* p, size_t n) {
    if (n && std::fread(p, 1, n, g_file) != n) std::puts("short read"), std::exit(2);
}
template <class T> T take() {
    T v;
    rd(&v, sizeof v);
    return v;
}
template <class T> T& at(uint64_t a) { return *reinterpret_cast<T*>(a); }
inline uint64_t u(const void* p) { return reinterpret_cast<uint64_t>(p); }
inline uint32_t fb(float x) { return std::bit_cast<uint32_t>(x); }
inline float bf(uint64_t w) { return std::bit_cast<float>(static_cast<uint32_t>(w)); }
/// The engine's float at an offset of the arena
inline float wanted(uint32_t off) {
    float x;
    std::memcpy(&x, &g_want[off], 4);
    return x;
}
inline bool in(uint64_t a) { return a >= kData && a < kData + kDataSize; }
inline void fail(const char* why) {
    if (g_why.empty()) g_why = why;
}

/// Declares words of the arena as floats, compared by tolerance (call it in the case's callback; outside the arena it has no
/// effect). Every other word is compared exactly.
inline void floats(const void* p, size_t words, float tolerance = libs_compare::tolerance, float absolute = libs_compare::absolute) {
    if (in(u(p)) && words) g_floats.push_back({u(p), u(p) + 4 * words, tolerance, absolute});
}
template <class T> void floats(const T& x) { static_assert(sizeof(T) % 4 == 0); floats(&x, sizeof x / 4); }
inline bool near_float(uint64_t a, uint32_t g, uint32_t w) {
    for (const FloatRange& r : g_floats)
        if (a >= r.begin && a < r.end && libs_compare::near(g, w, r.tolerance, r.absolute)) return true;
    return false;
}

/// The next call's words when it has the tag and its first words are `args` (floatMask: those by tolerance)
inline const uint64_t* next(uint32_t tag, std::initializer_list<uint64_t> args, uint32_t floatMask = 0) {
    static const uint64_t zero[256] = {};
    if (g_pos >= g_log.size() || g_log[g_pos].tag != tag) return fail("call order"), zero;
    const Entry& e = g_log[g_pos++];
    size_t i = 0;
    for (uint64_t a : args) {
        const bool ok = i < e.w.size() && (e.w[i] == a || ((floatMask >> i & 1) && libs_compare::near(static_cast<uint32_t>(e.w[i]), static_cast<uint32_t>(a))));
        if (!ok) {
            if (std::getenv("ARENA_DEBUG")) std::printf("tag %u argument %zu: engine %#lx libs %#lx\n", tag, i, i < e.w.size() ? (unsigned long)e.w[i] : 0ul, (unsigned long)a);
            fail("call arguments");
        }
        i++;
    }
    return e.w.empty() ? zero : e.w.data();
}

struct Block final : agl::UniformBlock {
    u32 GetAlignment() const override { return g_align; }
};
inline void put_vtable(uint64_t a, const void* object) {
    g_saved.push_back({a, at<uint64_t>(a)});
    std::memcpy(reinterpret_cast<void*>(a), object, 8);
}
inline void block(const void* p) {
    static const Block b;
    put_vtable(u(p), &b);
}

struct Case {
    uint32_t kind;
    std::vector<uint64_t> a;
    uint64_t result;   // the engine's x0
};

/// Runs every case. skip(offset): a word that is not the engine's is passed over; edge(case): the case set apart when it differs.
inline int run(int argc, char** argv, const std::function<void(const Case&)>& call,
               const std::function<bool(const Case&, uint32_t)>& skip = {},
               const std::function<bool(const Case&)>& edge = {}) {
    g_file = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    if (!g_file) return 2;
    if (mmap(reinterpret_cast<void*>(kData), kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
             -1, 0) != reinterpret_cast<void*>(kData))
        return std::perror("mmap"), 2;
    const uint32_t n = take<uint32_t>();
    uint32_t bad = 0, inexact = 0, apart = 0;
    for (uint32_t c = 0; c < n; c++) {
        Case k;
        k.kind = take<uint32_t>();
        k.a.resize(take<uint32_t>());
        rd(k.a.data(), 8 * k.a.size());
        const uint32_t size = take<uint32_t>();
        std::memset(reinterpret_cast<void*>(kData), 0, kDataSize);
        rd(reinterpret_cast<void*>(kData), size);
        std::vector<uint8_t>& want = g_want;
        want.assign(reinterpret_cast<uint8_t*>(kData), reinterpret_cast<uint8_t*>(kData) + size);
        for (uint32_t i = take<uint32_t>(); i; i--) {
            const uint32_t off = take<uint32_t>(), word = take<uint32_t>();
            std::memcpy(&want[off], &word, 4);
        }
        g_log.assign(take<uint32_t>(), {});
        for (auto& e : g_log) {
            e.tag = take<uint32_t>();
            e.w.resize(take<uint32_t>());
            rd(e.w.data(), 8 * e.w.size());
        }
        k.result = take<uint64_t>();
        g_pos = 0, g_why.clear(), g_saved.clear(), g_floats.clear();
        g_align = at<uint32_t>(kData);   // (the case's, at the arena's start)
        call(k);
        for (auto it = g_saved.rbegin(); it != g_saved.rend(); ++it) at<uint64_t>(it->first) = it->second;
        if (g_pos != g_log.size()) fail("calls missing");
        bool near = false;
        size_t where = 0;
        uint32_t ws = 0, gs = 0;
        for (uint32_t off = 0; off < size; off += 4) {
            uint32_t w;
            std::memcpy(&w, &want[off], 4);
            const uint32_t g = at<uint32_t>(kData + off);
            g_want_word = w;
            if (g == w || (skip && skip(k, off))) continue;
            if (near_float(kData + off, g, w)) near = true;
            else if (g_why.empty()) g_why = "word", where = off, ws = w, gs = g;
        }
        if (g_why.empty()) inexact += near;
        else if (edge && edge(k)) apart++;
        else if (bad++ < 8)
            std::printf("case %u kind %u: %s at +%#zx: engine %#x (%g) libs %#x (%g)\n", c, k.kind, g_why.c_str(), where, ws, bf(ws), gs, bf(gs));
    }
    if (edge) std::printf("set apart: %u\n", apart);
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}

}  // namespace arena

namespace agl::detail {
void FlushMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    arena::next(arena::kTagFlush, {arena::u(pPool), static_cast<uint64_t>(offset), static_cast<uint64_t>(size)});
}
}  // namespace agl::detail
