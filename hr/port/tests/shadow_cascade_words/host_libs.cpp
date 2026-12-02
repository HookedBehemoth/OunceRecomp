// The libs/ variant: gsys::CalcShadowCascadeWords (libs/src/gsys/gsys_Shadow.cpp) on the inputs the engine's
// ubo_shadow_cascade_write cascade part reads (the case's bytes mapped at the engine's addresses: the config, the
// module, the sun shadow, its records, view 0's inverse view, the defaults), compared with the engine's m7, m8, m9 and
// m25 words within libs_compare's tolerance (a matrix entry relative to the largest term of its product).
// Set apart (not counted): cases whose comparison fails with a special float (an infinity, NaN, a denormal or a value
// past 1e18) among the floats used (the used records' texture matrices, the inverse view, the splits, the split
// offset, the bias) or an infinity or NaN in the engine's results (a map size of 0: 1 / 0; not FLT_MAX, the unused
// splits). emu.py draws specials in a tenth of the cases only, so that most cases are counted.
// Build and run: LIBS=1 hr/port/tests/run.sh shadow_cascade_words [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <cmath>

#include "gsys/gsys_Shadow.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr uintptr_t kData = 0x10000000, kDataSize = 0x10000;
constexpr uintptr_t A = 0x10000000, CFG = 0x10001000, F = 0x10003000, RECS = 0x10006000, A1 = 0x10008100,
                    V0 = 0x10009000, IDB = 0x1000c000, TEXB = 0x1000c100;

FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
template <class T> T at(uintptr_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }

/// libs_compare's comparison, the matrices' entries (words 0..63 and 70..133) within the tolerance relative to
/// `termScale`, the largest term of the product they come from (an entry that cancels to about 0 is rounded in the
/// terms' order, not the result's)
bool is_matrix_word(size_t i) { return i < 64 || (i >= 70 && i < 134); }
int compare_terms(const std::vector<uint32_t>& got, const std::vector<uint32_t>& want, float termScale) {
    if (got.size() != want.size()) return 2;
    int r = 0;
    for (size_t i = 0; i < got.size(); i++) {
        if (got[i] == want[i]) continue;
        r = 1;
        if (libs_compare::near(got[i], want[i])) continue;
        if (!is_matrix_word(i)) return 2;
        const float a = std::bit_cast<float>(got[i]), b = std::bit_cast<float>(want[i]);
        if (!(std::fabs(a - b) <= libs_compare::tolerance * termScale)) return 2;
    }
    return r;
}

bool special(float x) { return !std::isfinite(x) || std::fabs(x) > 1e18f || (x != 0.0f && !std::isnormal(x)); }

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(reinterpret_cast<void*>(kData), kDataSize, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kData)) {
        std::puts("mmap failed");
        return 2;
    }
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0, apart = 0, inexact = 0;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(reinterpret_cast<void*>(kData), 0, kDataSize);
        const uint32_t nb = rd32();
        for (uint32_t b = 0; b < nb; b++) {
            const uint32_t addr = rd32(), len = rd32();
            rd(reinterpret_cast<void*>(static_cast<uintptr_t>(addr)), len);
        }
        std::vector<uint32_t> want(rd32());
        rd(want.data(), 4 * want.size());

        // (the module A, its view's sun shadow F and records R, as the engine reads them)
        const uint8_t view = at<uint8_t>(A1 + 8);
        const uint32_t shadow_count = at<uint32_t>(A + 0x278);
        const uintptr_t Fb = F + 0x15d0 * (view < shadow_count ? view : 0);
        gsys::ShadowCascadeWordsInput in;
        in.enabled = at<uint8_t>(CFG + 0xa40) == 1 && at<uint8_t>(CFG + 0x4e0) == 1 && !(at<uint8_t>(CFG + 0x19f8) & 1) &&
                     ((at<uint32_t>(A + 0x360) >> (view & 31)) & 1);
        in.multiplyInverseView = at<uint8_t>(CFG + 0x1bd8) == 1;
        in.cascadeCount = at<int32_t>(Fb + 0x250);
        in.recordCount = at<uint32_t>(Fb + 0x388);
        std::vector<nn::util::MatrixRowMajor4x4f> tex(in.recordCount ? in.recordCount : 1);
        const uintptr_t recs = at<uint64_t>(Fb + 0x390);
        for (uint32_t k = 0; k < tex.size() && k < 4; k++) std::memcpy(&tex[k], reinterpret_cast<void*>(recs + 0x628 * k + 0x2a8), 64);
        in.pTexMatrices = tex.data();
        in.pCascadeNear = reinterpret_cast<const float*>(at<uint64_t>(Fb + 0x330));
        in.splitOffset = (at<uint8_t>(A + 0x370) & 1) ? at<float>(A + 0x374) : 0.0f;
        in.mapWidth = at<int32_t>(Fb + 0x408), in.mapHeight = at<int32_t>(Fb + 0x428);
        in.shadowBias = at<float>(CFG + 0x1b38);
        std::memcpy(&in.view0Inverse, reinterpret_cast<void*>(V0 + 0x30), 48);
        std::memcpy(&in.defaultIdentity, reinterpret_cast<void*>(IDB), 64);
        std::memcpy(&in.defaultTexel, reinterpret_cast<void*>(TEXB), 16);
        gsys::ShadowCascadeWords w;
        gsys::CalcShadowCascadeWords(in, w);
        // (the floats used)
        bool apart_case = false;
        if (in.enabled) {
            for (int k = 0; k < in.cascadeCount && k < 4; k++) {
                const float* t = &tex[(uint32_t)k < in.recordCount ? k : 0].m[0][0];
                for (int i = 0; i < 16; i++) apart_case |= special(t[i]);
                apart_case |= special(in.pCascadeNear[k + 1]);
            }
            for (int i = 0; i < 12; i++) apart_case |= special((&in.view0Inverse.m[0][0])[i]);
            apart_case |= special(in.splitOffset) || special(in.shadowBias);
        }
        std::vector<uint32_t> out;
        auto put = [&](const float* p, int k) {
            for (int i = 0; i < k; i++) { uint32_t u; std::memcpy(&u, p + i, 4); out.push_back(u); }
        };
        put(&w.matrices[0].m[0][0], 64), put(&w.splits.x, 4), put(&w.bias.x, 2);
        put(&w.matrices[0].m[0][0], 64), put(&w.texel.x, 4), put(&w.splits.x, 4), put(&w.bias.x, 2);
        for (uint32_t u : want) { float x; std::memcpy(&x, &u, 4); apart_case |= !std::isfinite(x); }   // (FLT_MAX: an unused split)
        // (the products' largest term: the texture matrices' largest entry times the inverse view's, at least 1)
        float texMax = 0.0f, viewMax = 1.0f;
        for (const auto& t : tex) for (const auto& row : t.m) for (float v : row) if (std::isfinite(v)) texMax = std::fmax(texMax, std::fabs(v));
        for (const auto& row : in.view0Inverse.m) for (float v : row) if (std::isfinite(v)) viewMax = std::fmax(viewMax, std::fabs(v));
        const int cmp = compare_terms(out, want, texMax * viewMax);
        if (cmp == 2 && apart_case) { apart++; continue; }
        if (cmp == 1) inexact++;
        if (cmp == 2) {
            bad++;
            if (shown++ < 8) {
                std::printf("case %u:\n", c);
                for (size_t i = 0, k = 0; i < out.size() && i < want.size() && k < 8; i++)
                    if (out[i] != want[i]) std::printf("  out[%zu] libs %08x engine %08x\n", i, out[i], want[i]), k++;
            }
        }
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("set apart: %u (special input or result)\n", apart);
    return bad != 0;
}
