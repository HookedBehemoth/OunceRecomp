// agl::ResAnimCurve::EvalInt (libs/src/agl/agl_AnimCurve.cpp, agl_AnimCurveCached.cpp) against the engine's f_80382f90 (emu.py): the value and the
// cache's key after every frame (of a value-cached curve also the value). Exact, but for a value-cached curve's half and byte
// keys: the engine fuses key * scale + offset (one rounding), libs rounds the product, then the sum. Both values must lie
// within their own roundings of the exact value, both integers within the range those roundings allow.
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
double half_ulp(double x) { return std::ldexp(1.0, std::ilogb(std::fmax(std::fabs(x), 1.2e-38)) - 24); }
// (key * scale is exact in a double; the slack covers the double's own sum)
constexpr double kSlack = 1.0 + 1e-6;
bool near(double exact, double value, double bound) { return std::fabs(value - exact) <= bound * kSlack; }
// the integers of the value the cache holds plus what the wrap adds
bool same_fused(const agl::ResAnimCurve& curve, int32_t key, float frame, float engine, float libs, int32_t want, int32_t have) {
    const double word = curve.GetKeyType() == agl::ResAnimCurve::KeyType_Half ? static_cast<const uint16_t*>(curve.pKeys)[key] : static_cast<const uint8_t*>(curve.pKeys)[key];
    const double product = word * curve.valueScale, exact = product + curve.valueOffset;
    const double error = half_ulp(product) + std::fmax(half_ulp(libs), half_ulp(engine));
    if (!near(exact, engine, half_ulp(engine)) || !near(exact, libs, error)) return false;
    float moved = 0;
    curve.WrapFrameCached(frame, moved);
    const double sum = exact + moved, range = (error + half_ulp(std::fabs(sum) + error)) * kSlack;
    const int32_t lo = static_cast<int32_t>(sum - range), hi = static_cast<int32_t>(sum + range);
    return lo <= want && want <= hi && lo <= have && have <= hi;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, differInt = 0;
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
            const bool cached = curve.IsValueCached(), fused = cached && curve.GetCurveType() == agl::ResAnimCurve::CurveType_StepInt && curve.GetKeyType() != agl::ResAnimCurve::KeyType_Word;
            bool same = !std::memcmp(w, &cache, 12) && (!cached || valid == cache.valid);
            if (same && fused) same = same_fused(curve, cache.key, frame, value, cache.value, want, have), differInt += same && want != have;
            else same = same && want == have && (!cached || !std::memcmp(&value, &cache.value, 4));
            if (ok && !same) {
                int32_t key;
                std::memcpy(&key, w + 8, 4);
                std::printf("case %u frame %g flags %x: %d libs %d, key %d libs %d\n", c, frame, curve.flags, want, have, key, cache.key), ok = false;
            }
        }
        bad += !ok;
    }
    std::printf("%u integers one apart at a boundary\n%u cases, %u differ\n", differInt, n, bad);
    return bad != 0;
}
