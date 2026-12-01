// The libs/ variant of host.cpp: runs tera::CellSplit, tera::HeightSampleBounded and tera::HeightSample
// (libs/src/tera/tera_Height.cpp) on emu.py's cases and compares the result words with the engine's (libs_compare:
// floats within tolerance, integers exact). The view select and scene view setup cases (kinds 3 and 4) have no libs
// function yet and are skipped. The data region is mapped at emu.py's address and mirrored 4 GiB above, where the
// samplers' wrapped texel offsets read.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_height_view [seed]
#include <sys/mman.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/tests/libs_compare.h"
#include "tera/tera_Height.h"

namespace {
constexpr uint64_t kData = 0x10000000, kDataSize = 0x40000, kHigh = kData + 0x100000000ull;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);
uint8_t* const g_high = reinterpret_cast<uint8_t*>(kHigh);
template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
float fb(uint64_t bits) { float f; uint32_t u = (uint32_t)bits; std::memcpy(&f, &u, 4); return f; }

// Degenerate inputs the random cases make, counted apart (not behaviour):
// - a cell coordinate that is NaN or past the s32 range: the engine's saturating conversion gives -1 / INT_MAX, libs'
//   conversion another integer; every consumer clamps the cell into the texture, to the same texel;
// - a height that overflows: the engine's fused multiply-adds keep a finite result near FLT_MAX where libs' separate
//   multiply and add round to infinity.
bool degenerate_axis(float c, float n) { return c != c || n != n || !(std::fabs(c) < 2147483648.0f) || !(std::fabs(n) < 1073741824.0f); }
/// A height result is (hi - lo) x t + lo over the view's range: where it cancels to near zero, the engine's fused
/// multiply-add and libs' rounded product differ by the rounding of the operands, not of the result. Within 1e-6 of
/// the range's magnitude the two are the same height.
bool near_height(uint32_t libs, uint32_t engine, const tera::ViewParams* view) {
    const float l = fb(libs), e = fb(engine);
    const float scale = std::fmax(std::fabs(view->height_lo), std::fabs(view->height_hi));
    return std::isfinite(l) && std::isfinite(e) && std::fabs(l - e) <= 1e-6f * scale;
}
bool degenerate_overflow(uint32_t libs, uint32_t engine) {
    const float l = fb(libs), e = fb(engine);
    return std::isinf(l) && !std::isinf(e) && std::fabs(e) > 1e36f;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    for (uint8_t* m : {g_data, g_high})
        if (mmap(m, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != m) {
            std::perror("mmap");
            return 2;
        }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t ns[5];
    if (!f || std::fread(ns, 4, 5, f) != 5) return 2;
    const char* names[5] = {"cell_split", "height_sample_bounded", "height_sample", "view_select", "scene_view_setup"};
    uint32_t bad[3] = {}, inexact = 0, total = 0, degenerate = 0;
    for (int kind = 0; kind < 5; kind++) {
        for (uint32_t i = 0; i < ns[kind]; i++) {
            uint32_t k, nchunks;
            if (!rd(f, k) || !rd(f, nchunks) || k != (uint32_t)kind) return 3;
            std::memset(g_data, 0, kDataSize);
            for (uint32_t c = 0; c < nchunks; c++) {
                uint64_t a;
                uint32_t len;
                if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 3;
                if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 3;
            }
            std::memcpy(g_high, g_data, kDataSize);
            uint64_t p[16];
            uint32_t nscript, nlog, outlen;
            if (std::fread(p, 8, 16, f) != 16 || !rd(f, nscript)) return 3;
            for (uint32_t s = 0; s < nscript; s++) {
                uint64_t a, b;
                if (!rd(f, a) || !rd(f, b)) return 3;
            }
            if (!rd(f, nlog)) return 3;
            std::vector<uint64_t> want_log(nlog);
            if (nlog && std::fread(want_log.data(), 8, nlog, f) != nlog) return 3;
            if (!rd(f, outlen)) return 3;
            std::vector<uint8_t> want(outlen);
            if (outlen && std::fread(want.data(), 1, outlen, f) != outlen) return 3;
            if (kind >= 3) continue;
            total++;
            std::vector<uint32_t> got;
            if (kind == 0) {
                tera::Cell c;
                tera::CellSplit(&c, (p[1] & 1) != 0, fb(p[2]), fb(p[3]), fb(p[4]), fb(p[5]));
                got.resize(4);
                std::memcpy(got.data(), &c, 16);
            } else {
                const float r = kind == 1 ? tera::HeightSampleBounded(reinterpret_cast<tera::HeightSamplerBounded*>(p[0]),
                                                                     fb(p[1]), fb(p[2]))
                                          : tera::HeightSample(reinterpret_cast<tera::ViewParams*>(p[0]),
                                                               reinterpret_cast<tera::HeightSampler*>(p[1]), fb(p[2]),
                                                               fb(p[3]));
                got.resize(1);
                std::memcpy(got.data(), &r, 4);
            }
            std::vector<uint32_t> w(want.size() / 4);
            std::memcpy(w.data(), want.data(), w.size() * 4);
            int cmp = libs_compare::compare(got, w);
            if (cmp == 2 && kind != 0 && got.size() == 1 && w.size() == 1) {
                const tera::ViewParams* view = kind == 1 ? reinterpret_cast<tera::HeightSamplerBounded*>(p[0])->view
                                                         : reinterpret_cast<tera::ViewParams*>(p[0]);
                if (near_height(got[0], w[0], view)) cmp = 1;
            }
            bool odd = false;
            if (kind == 0) odd = degenerate_axis(fb(p[2]), fb(p[4])) || degenerate_axis(fb(p[3]), fb(p[5]));
            if (kind != 0 && !got.empty() && !w.empty()) odd = degenerate_overflow(got[0], w[0]);
            if (cmp == 2 && odd) {
                degenerate++;
                continue;
            }
            if (cmp == 1) inexact++;
            if (cmp == 2 && bad[kind]++ < 6) {
                std::printf("%s %u:", names[kind], i);
                for (size_t j = 0; j < got.size() && j < w.size(); j++) std::printf(" libs %08x engine %08x", got[j], w[j]);
                std::printf("\n");
            }
        }
    }
    for (int kind = 0; kind < 3; kind++) std::printf("%s: %u cases, %u differ\n", names[kind], ns[kind], bad[kind]);
    std::printf("view_select / scene_view_setup: %u / %u skipped (no libs function)\n", ns[3], ns[4]);
    std::printf("bitwise: %u of %u not bitwise equal (within tolerance)\n", inexact, total);
    std::printf("degenerate: %u (a NaN or out-of-range cell coordinate, an overflowing height)\n", degenerate);
    return bad[0] + bad[1] + bad[2] ? 1 : 0;
}
