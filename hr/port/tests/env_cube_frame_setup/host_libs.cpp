// The libs/ variant of host.cpp: compares agl::env::CubeManager::SetupFrame (libs/src/agl/agl_CubeMap.cpp, with
// sead's projection, frustum and camera) with env_cube_frame_setup 0x8035d6a0 from emu.py's libs form: every declared
// engine call in order with its arguments (the frustum's and the projections' bytes with their vtable words zeroed, the
// projection matrix's words) and a crc32 of the whole data region afterwards. The case's bytes are mapped at the
// engine's addresses and used in place. env_cube_frustum_projection / _world are sead::Frustum's SetProjection /
// UpdateWorld (libs/src/sead/sead_Frustum.cpp), the engine's built with fused multiply-adds: their planes' cross
// products of far-apart corners cancel, so the planes and the positions (the inverse view's translation, the world
// box) are compared within the bounds compare_frustum gives (counted apart). Degenerate: a unit's near not above 1e-20
// or near / far not finite. The memory is compared with its NaN words canonical (see below).
// Build and run: LIBS=1 hr/port/tests/run.sh env_cube_frame_setup [seed]
#include <sys/mman.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "agl/agl_CubeMap.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr uintptr_t kData = 0x10000000, kSize = 0x40000, M = 0x10000000;
constexpr uint64_t kAlignmentDefault = 0x8002a580, kUnk470Source = 0x83f0e464;

FILE* fin;
void rd(void* p, size_t n) {
    if (n == 0) return;
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }

uint32_t crc32(const uint8_t* p, size_t n) {
    static uint32_t t[256];
    if (!t[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++) c = t[(c ^ p[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

std::vector<std::vector<uint32_t>> g_ev;
uint32_t rel(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p) - kData); }
void words(std::vector<uint32_t>& e, const void* p, size_t n) {
    for (size_t i = 0; i < n; i++) { uint32_t w; std::memcpy(&w, static_cast<const uint8_t*>(p) + 4 * i, 4); e.push_back(w); }
}
// The frustum's bytes (0x268 and its two flag bytes), the projection's (0xbc), their vtable words zeroed
void fbytes(std::vector<uint32_t>& e, const sead::Frustum& f) {
    e.push_back(0), e.push_back(0);
    words(e, reinterpret_cast<const uint8_t*>(&f) + 8, 0x260 / 4);
    const auto* b = reinterpret_cast<const uint8_t*>(&f);
    e.push_back(b[0x268]), e.push_back(b[0x269]);
}
void pbytes(std::vector<uint32_t>& e, const sead::Projection& p) {
    e.push_back(0), e.push_back(0);
    words(e, reinterpret_cast<const uint8_t*>(&p) + 8, 0xb4 / 4);
}

// The frustum's words of an event (from word 'at': its 0x268 bytes as words, then the two flag bytes). Its side and
// world planes come from cross products of corners near and far apart, which cancel: the engine's fused multiply-adds
// round them differently by up to ~2^-24 * far / near (relative to the corners' size for the planes' d). Those words
// are compared within that bound (counted apart); every other word as libs_compare does.
uint32_t g_planeOnly = 0;
int compare_frustum(const std::vector<uint32_t>& got, const std::vector<uint32_t>& want, size_t at, bool& planeBound) {
    auto f = [&](size_t off) { return std::bit_cast<float>(want[at + off / 4]); };
    const float nearZ = f(0x1c8), farZ = f(0x1cc);
    float extent = std::fabs(farZ);
    for (size_t off = 0x250; off < 0x268; off += 4) extent = std::fmax(extent, std::fabs(f(off)));
    for (size_t off : {size_t(0xe4), size_t(0xf4), size_t(0x104)}) extent = std::fmax(extent, std::fabs(f(off)));
    const float ratio = std::fabs(farZ / nearZ);
    const float bound = std::isfinite(ratio) ? std::fmax(1e-4f, 64.0f * 5.96e-8f * ratio) : 0.0f;
    int r = 0;
    for (size_t off = 0; off < 0x268; off += 4) {
        const size_t i = at + off / 4;
        if (got[i] == want[i]) continue;
        if (libs_compare::near(got[i], want[i])) { r = r > 1 ? r : 1; continue; }
        const bool plane = (off >= 0x8 && off < 0x48) || (off >= 0x1f0 && off < 0x250);
        const bool isD = off < 0x48 ? (off - 0x8) % 16 == 12 : (off - 0x1f0) % 16 == 12;
        const float scale = isD ? std::fmax(1.0f, extent) : 1.0f;
        const float a = std::bit_cast<float>(got[i]), b = std::bit_cast<float>(want[i]);
        // positions (the inverse view's translation, the world box) carry the corners' and eye's size: within 1e-4 of it
        const bool position = off == 0xe4 || off == 0xf4 || off == 0x104 || (off >= 0x250 && off < 0x268);
        if ((plane && bound > 0.0f && std::fabs(a - b) <= bound * scale) ||
            (position && std::isfinite(extent) && std::fabs(a - b) <= 1e-4f * extent)) {
            planeBound = true;
            r = r > 1 ? r : 1;
            continue;
        }
        return 2;
    }
    for (size_t i = at + 0x268 / 4; i < at + 0x268 / 4 + 2; i++)
        if (got[i] != want[i]) return 2;
    return r;
}
// One event: the frustum's words by compare_frustum, the rest by libs_compare
int compare_event(const std::vector<uint32_t>& got, const std::vector<uint32_t>& want, bool& planeBound) {
    if (got.size() != want.size() || got.empty() || got[0] != want[0]) return 2;
    size_t at = 0, n = 0;
    if (got[0] == 7) at = 2, n = 0x268 / 4 + 2;
    else if (got[0] == 11) at = 20, n = 0x268 / 4 + 2;
    if (n == 0) return libs_compare::compare(got, want, [&](size_t w) { return got[0] == 8 && w >= 5 && w < 17; });   // (the view)
    std::vector<uint32_t> a(got), b(want);
    const int rf = compare_frustum(got, want, at, planeBound);
    a.erase(a.begin() + long(at), a.begin() + long(at + n)), b.erase(b.begin() + long(at), b.begin() + long(at + n));
    const int rr = libs_compare::compare(a, b, [&](size_t w) { return got[0] == 11 && w >= 4 && w < 20; })   /* (the projection) */;
    return rf > rr ? rf : rr;
}

}  // namespace

using namespace agl::env;

void CubeUnitPoolMutex::Lock() { g_ev.push_back({1, rel(this)}); }
void CubeUnitPoolMutex::Unlock() { g_ev.push_back({12, rel(this)}); }
void CubeEntry::UpdateSh() { g_ev.push_back({2, rel(this)}); }
void CubeViewArray::WriteSceneView() { g_ev.push_back({3, rel(this)}); }
void CubeViewArray::WriteSystemTextureTable(u32 arg1) { g_ev.push_back({4, rel(this), arg1}); }
void agl::BeginViewFrustumClusterFrame(ViewFrustumCluster& cluster, const sead::Frustum& frustum) {
    std::vector<uint32_t> e{7, rel(&cluster)};
    fbytes(e, frustum);
    g_ev.push_back(e);
}
void CubeViewArray::SetViewCamera(u32 index, const nn::util::MatrixRowMajor4x3f& view, sead::Projection& projection,
                                  const nn::util::MatrixRowMajor4x3f& frustumCamera, const u64* pUnk470Source) {
    std::vector<uint32_t> e{8, rel(this), index, &view == &frustumCamera ? 1u : 0u,
                            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pUnk470Source))};
    words(e, &view, 12);
    pbytes(e, projection);
    g_ev.push_back(e);
}
void CubeViewArray::WriteViewPool(u32 index, agl::ViewCamera* pView, const nn::util::MatrixRowMajor4x4f& projection,
                                  const sead::Frustum& frustum, u32 arg5, u32 arg6) {
    std::vector<uint32_t> e{11, rel(this), index, rel(pView)};
    words(e, &projection, 16);
    fbytes(e, frustum);
    e.push_back(arg5), e.push_back(arg6);
    g_ev.push_back(e);
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(reinterpret_cast<void*>(kData), kSize, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kData)) {
        std::puts("mmap failed");
        return 2;
    }
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0, faces = 0, inexact = 0, degenerate = 0;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(reinterpret_cast<void*>(kData), 0, kSize);
        const uint32_t nb = rd32();
        for (uint32_t b = 0; b < nb; b++) {
            const uint32_t addr = rd32(), len = rd32();
            rd(reinterpret_cast<void*>(static_cast<uintptr_t>(addr)), len);
        }
        uint32_t g[4];
        rd(g, 16);
        static f32 face[6][9];
        rd(face, sizeof face);
        std::vector<std::vector<uint32_t>> want(rd32());
        for (auto& e : want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        const uint32_t want_crc = rd32();
        // (the engine's inlined member access asks the block's alignment and does not use it: libs does not)
        std::erase_if(want, [](const auto& e) { return e[0] == 9; });

        CubeFrameConstants k;
        k.rotation = g[0];
        std::memcpy(&k.zScale, &g[1], 4), std::memcpy(&k.zOffset, &g[2], 4);
        k.depthMode = g[3];
        k.pUnk470Source = reinterpret_cast<const u64*>(kUnk470Source);
        k.pFaceTable = face;

        g_ev.clear();
        reinterpret_cast<CubeManager*>(M)->SetupFrame(k);
        for (auto& e : g_ev) faces += e[0] == 8;
        // the region with every NaN word read as 0x7fc00000 (as emu.py's libs form: a NaN's payload depends on the
        // operand order, which differs between the engine's and the host's float units)
        static uint32_t canon[kSize / 4];
        std::memcpy(canon, reinterpret_cast<const void*>(kData), kSize);
        for (uint32_t& w : canon)
            if ((w & 0x7f800000u) == 0x7f800000u && (w & 0x7fffffu) != 0) w = 0x7fc00000u;
        const uint32_t crc = crc32(reinterpret_cast<const uint8_t*>(canon), kSize);
        int r = g_ev.size() == want.size() ? 0 : 2;
        size_t firstBad = 0;
        bool planeBound = false;
        for (size_t i = 0; i < g_ev.size() && i < want.size() && r < 2; i++) {
            const int x = compare_event(g_ev[i], want[i], planeBound);
            if (x == 2) firstBad = i;
            r = x > r ? x : r;
        }
        if (r < 2 && planeBound) g_planeOnly++;
        bool singular = false;
        for (const auto& ev : want)
            if (ev[0] == 7) {
                const float nz = std::bit_cast<float>(ev[2 + 0x1c8 / 4]), fz = std::bit_cast<float>(ev[2 + 0x1cc / 4]);
                if (!(nz > 1e-20f) || !std::isfinite(nz) || !std::isfinite(fz)) singular = true;
            }
        if ((r == 2 || crc != want_crc) && singular) {
            degenerate++;
            continue;
        }
        inexact += r == 1;
        const bool ev_bad = r == 2;
        if (ev_bad || crc != want_crc) {
            bad++;
            if (shown++ < 8) {
                std::printf("case %u:%s%s (events libs %zu engine %zu)\n", c, ev_bad ? " events" : "",
                            crc != want_crc ? " memory" : "", g_ev.size(), want.size());
                for (size_t i = firstBad; i < g_ev.size() || i < want.size(); i++) {
                    if (i < g_ev.size() && i < want.size()) { bool pb = false; if (compare_event(g_ev[i], want[i], pb) < 2) continue; }
                    if (i >= g_ev.size() || i >= want.size()) {
                        std::printf("  #%zu: %s ends (kind %u)\n", i, i >= g_ev.size() ? "libs" : "engine",
                                    i >= g_ev.size() ? want[i][0] : g_ev[i][0]);
                        break;
                    }
                    std::printf("  #%zu kind %u/%u:", i, g_ev[i][0], want[i][0]);
                    if (want[i][0] == 7) std::printf(" (near %g far %g)", std::bit_cast<float>(want[i][2 + 0x1c8 / 4]), std::bit_cast<float>(want[i][2 + 0x1cc / 4]));
                    for (size_t j = 0, s = 0; j < g_ev[i].size() && j < want[i].size() && s < 8; j++)
                        if (!libs_compare::near(g_ev[i][j], want[i][j])) std::printf(" [%zu] %x/%x", j, g_ev[i][j], want[i][j]), s++;
                    std::printf("\n");
                    break;
                }
            }
        }
    }
    std::printf("faces: %u; %u cases with planes within the cancellation bound\n", faces, g_planeOnly);
    std::printf("degenerate: %u (a unit's near not above 1e-20, or near / far not finite: a singular projection, or near corners whose cross products underflow)\n", degenerate);
    libs_compare::summary(n - degenerate, bad, inexact);
    return bad != 0;
}
