// agl::ResAnimCurve::EvalInt (libs/src/agl/agl_AnimCurve.cpp) against the engine's f_80382f90 (emu.py): the value and the
// cache's key after every frame. Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh anim_curve_int [seed]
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
s32 agl::ResAnimCurve::EvalIntCached(CurveCache&, f32) const { std::abort(); }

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
            if (ok && (want != have || std::memcmp(w, &cache, 12))) {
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
