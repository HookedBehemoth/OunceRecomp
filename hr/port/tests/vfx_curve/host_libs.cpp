// libs' curves (vfx_Curve) against the engine's curve functions, f_812f5340 and f_812c9aa0 run by emu.py. In the update and
// integer cases the curve's own function is a stub: the region holds emu.py's stub addresses, replaced by host functions
// for the call. Values computed by the curve functions are compared as floats, all else exactly.
// A looped curve's value may also be off by its slope times the rounding error of its time (time_error).
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_curve [seed]
#include <sys/mman.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <utility>
#include <vector>

#include "nn/vfx/vfx_Curve.h"
#include "nn/vfx/vfx_Emission.h"
#include "port/tests/libs_compare.h"

namespace {
using namespace nn::vfx;
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x3000, STUB = 0x20000000;
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (n && std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
struct Entry { uint32_t w[9]; };
std::vector<Entry> g_log, g_want;
uint32_t bits(f32 v) { uint32_t u; std::memcpy(&u, &v, 4); return u; }
template <class V>
V stub(uint32_t type, bool looped, const void* keys, f32 time, f32 random, f32 period) {
    Entry e{{type * 2 + looped, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(keys)), bits(time), looped ? bits(random) : 0, looped ? bits(period) : 0}};
    const size_t i = g_log.size();
    if (i < g_want.size()) std::memcpy(e.w + 5, g_want[i].w + 5, 12);
    g_log.push_back(e);
    V v;
    std::memcpy(&v, e.w + 5, sizeof v);
    return v;
}
template <class Key, uint32_t Type>
decltype(Key::value) plain(const Key* k, f32 t) { return stub<decltype(Key::value)>(Type, false, k, t, 0, 0); }
template <class Key, uint32_t Type>
decltype(Key::value) looped(const Key* k, f32 t, f32 r, f32 p) { return stub<decltype(Key::value)>(Type, true, k, t, r, p); }
template <class Key>
void evaluate(u64 id, bool loop, const uint8_t* keys, f32 t, f32 r, f32 p, uint32_t out[4]) {
    const AnyCurveFunction f = FindCurveFunction(id);
    if (!f) return;
    const auto* k = reinterpret_cast<const Key*>(keys);
    const auto v = loop ? reinterpret_cast<LoopedCurveFunction<Key>>(f)(k, t, r, p) : reinterpret_cast<CurveFunction<Key>>(f)(k, t);
    std::memcpy(out, &v, sizeof v);
}
// A looped curve's time is fmod(random * period + time, period). The engine rounds the sum once (a fused multiply-add),
// libs rounds the product and the sum, so the two sums are at most this far apart: half a unit in the last place of the
// product, and of each sum.
f32 time_error(f32 time, f32 random, f32 period) {
    const f32 product = std::fabs(random * period), sum = std::fabs(random * period + time);
    return 0x1p-24f * (product + 2 * sum);
}
// How far a value may then be off: the time's error times the slope of the keys around the time
bool within_slope(f32 got, f32 want, const uint8_t* keys, int keyCount, int keySize, int timeAt, int component, f32 time, f32 error) {
    const auto read = [&](int key, int at) { f32 v; std::memcpy(&v, keys + key * keySize + at, 4); return v; };
    for (int i = 0; i + 1 < keyCount; i++) {
        const f32 t0 = read(i, timeAt), t1 = read(i + 1, timeAt);
        if (t0 > time + error) break;   // (the bytes after the real keys are random)
        if (!(t1 > t0) || time < t0 - error || time > t1 + error) continue;
        const f32 slope = std::fabs(read(i + 1, 4 * component) - read(i, 4 * component)) / (t1 - t0);
        // (the mix of the two keys adds its own rounding: four roundings of the keys' size)
        if (std::fabs(got - want) <= slope * error + 4 * 0x1p-24f * (std::fabs(read(i, 4 * component)) + std::fabs(read(i + 1, 4 * component)))) return true;
    }
    return false;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x4000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0, cases[3] = {};
    std::set<u64> ids;
    const uint64_t host[8] = {
        reinterpret_cast<uint64_t>(&plain<FloatKey, 0>), reinterpret_cast<uint64_t>(&looped<FloatKey, 0>),
        reinterpret_cast<uint64_t>(&plain<Float2Key, 1>), reinterpret_cast<uint64_t>(&looped<Float2Key, 1>),
        reinterpret_cast<uint64_t>(&plain<Float3Key, 2>), reinterpret_cast<uint64_t>(&looped<Float3Key, 2>),
        reinterpret_cast<uint64_t>(&plain<IntKey, 3>), reinterpret_cast<uint64_t>(&looped<IntKey, 3>)};
    std::vector<uint8_t> after(SIZE);
    for (uint32_t c = 0; c < n; c++) {
        const uint32_t kind = rd32();
        cases[kind]++;
        bool ok;
        if (kind == 0) {
            u64 id;
            rd(&id, 8);
            const uint32_t type = rd32(), loop = rd32();
            f32 v[3];
            alignas(16) uint8_t keys[0x400];
            uint32_t want[4], got[4] = {};
            rd(v, 12), rd(keys, 0x400), rd(want, 16);
            ids.insert(id);
            if (type == 0) evaluate<FloatKey>(id, loop, keys, v[0], v[1], v[2], got);
            if (type == 1) evaluate<Float2Key>(id, loop, keys, v[0], v[1], v[2], got);
            if (type == 2) evaluate<Float3Key>(id, loop, keys, v[0], v[1], v[2], got);
            if (type == 3) evaluate<IntKey>(id, loop, keys, v[0], v[1], v[2], got);
            ok = FindCurveFunction(id) != nullptr;
            for (int i = 0; i < 4 && ok; i++) {
                ok = type == 3 ? got[i] == want[i] : libs_compare::near(got[i], want[i]);
                if (!ok && type != 3 && loop && i <= static_cast<int>(type)) {
                    static constexpr int KeySize[] = {8, 0x10, 0x20}, TimeAt[] = {4, 8, 0x10};
                    const f32 time = std::fmod(v[1] * v[2] + v[0], v[2]);
                    f32 g, w;
                    std::memcpy(&g, &got[i], 4), std::memcpy(&w, &want[i], 4);
                    ok = within_slope(g, w, keys, 32, KeySize[type], TimeAt[type], i, time, time_error(v[0], v[1], v[2]));
                }
            }
            if (!ok && shown++ < 6) std::printf("case %u: id %016lx type %u loop %u time %g random %g period %g: %08x %08x %08x engine %08x %08x %08x\n", c, id, type, loop, v[0], v[1], v[2], got[0], got[1], got[2], want[0], want[1], want[2]);
        } else {
            g_want.resize(rd32());
            rd(g_want.data(), g_want.size() * sizeof(Entry));
            rd(D, SIZE), rd(after.data(), SIZE);
            const uint32_t want = rd32();
            g_log.clear();
            std::vector<std::pair<uintptr_t, uint64_t>> saved;
            for (uintptr_t o = 0; o < SIZE; o += 8) {
                uint64_t v;
                std::memcpy(&v, D + o, 8);
                if (v < STUB || v >= STUB + 0x80) continue;
                saved.emplace_back(o, v);
                std::memcpy(D + o, &host[(v - STUB) >> 4], 8);
            }
            uint32_t got = 0;
            if (kind == 1) reinterpret_cast<ParticleAttributeBuffer*>(D)->UpdateAnimations(*reinterpret_cast<AttributeUpdateArgs*>(D + 0x2d00));
            else got = static_cast<uint32_t>(reinterpret_cast<const IntChannel*>(D + 0x210)->Evaluate(*reinterpret_cast<IntChannel::Args*>(D + 0x2d00)));
            for (auto [o, v] : saved) std::memcpy(D + o, &v, 8);
            const bool log = g_log.size() == g_want.size() && (g_log.empty() || !std::memcmp(g_log.data(), g_want.data(), g_log.size() * sizeof(Entry)));
            ok = log && got == want && !std::memcmp(D, after.data(), SIZE);
            if (!ok && shown++ < 6) std::printf("case %u: kind %u differs (%s; %zu calls, engine %zu; %08x engine %08x)\n", c, kind, log ? "memory or result" : "log", g_log.size(), g_want.size(), got, want);
        }
        bad += !ok;
    }
    std::printf("kinds: %u (%zu curve functions) %u %u\n", cases[0], ids.size(), cases[1], cases[2]);
    libs_compare::summary(n, bad, 0);
    return bad != 0;
}
