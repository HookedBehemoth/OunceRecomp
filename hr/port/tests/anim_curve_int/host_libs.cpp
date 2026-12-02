// agl::ResAnimCurve::EvalInt (libs/src/agl/agl_AnimCurve.cpp, agl_AnimCurveCached.cpp) against the engine's f_80382f90 (emu.py): the value and the
// cache's key after every frame (of a value-cached curve also the value). Exact, but for the cached value (a relative 1e-5, and
// for scaled keys a last place of the key: the engine fuses the product), whose whole part may then differ by one.
// Build and run: LIBS=1 hr/port/tests/run.sh anim_curve_int [seed]
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "agl/agl_DrawContext.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0;
    for (uint32_t c = 0; c < n; c++) {
        agl::ResAnimCurve curve;
        alignas(8) uint8_t frames[0x80], keys[0x400];
        rd(&curve, 0x30), rd(frames, sizeof frames), rd(keys, sizeof keys);
        curve.pFrames = frames, curve.pKeys = keys;
        agl::CurveCache cache{};
        cache.start = agl::CurveCache::NoFrame;
        bool ok = true;
        const int m = get<uint8_t>();
        for (int i = 0; i < m; i++) {
            const float frame = get<float>();
            const int32_t want = get<int32_t>(), have = curve.EvalInt(cache, frame);
            uint8_t w[12];
            rd(w, 12);
            float value; uint8_t valid;
            rd(&value, 4), rd(&valid, 1);
            const bool sameValue = !(curve.flags & 0x4000) || (valid == cache.valid && (std::fabs(value - cache.value) <= 1e-5f * std::fabs(value) + (curve.GetKeyType() ? 0.016f : 0.0f) || !std::memcmp(&value, &cache.value, 4)));
            if (ok && ((want != have && !(curve.IsValueCached() && value != cache.value && std::abs(want - have) == 1)) || std::memcmp(w, &cache, 12) || !sameValue)) {
                int32_t key;
                std::memcpy(&key, w + 8, 4);
                std::printf("case %u frame %g flags %x: %d libs %d, key %d libs %d\n", c, frame, curve.flags, want, have, key, cache.key), ok = false;
            }
        }
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
