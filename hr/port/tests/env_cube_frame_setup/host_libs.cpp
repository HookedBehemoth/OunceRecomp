// The libs/ variant of host.cpp: compares agl::env::CubeManager::SetupFrame (libs/src/agl/agl_CubeMap.cpp, with
// sead's projection, frustum and camera) with env_cube_frame_setup 0x8035d6a0 from emu.py's libs form: every declared
// engine call in order with its arguments (the frustum's and the projections' bytes with their vtable words zeroed, the
// projection matrix's words) and a crc32 of the whole data region afterwards. The case's bytes are mapped at the
// engine's addresses and used in place.
// Build and run: LIBS=1 hr/port/tests/run.sh env_cube_frame_setup [seed]
#include <sys/mman.h>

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
u32 CubeViewBlock::GetAlignment() const {
    uint64_t vt, fn;
    std::memcpy(&vt, this, 8);
    std::memcpy(&fn, reinterpret_cast<const void*>(vt + 0x28), 8);
    if (fn != kAlignmentDefault) g_ev.push_back({9, rel(this)});
    return 0x100;
}
void CubeViewArray::WriteViewPool(u32 index, CubeView* pView, const nn::util::MatrixRowMajor4x4f& projection,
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
    uint32_t bad = 0, shown = 0, faces = 0, inexact = 0, frustumOnly = 0;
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

        CubeFrameConstants k;
        k.rotation = g[0];
        std::memcpy(&k.zScale, &g[1], 4), std::memcpy(&k.zOffset, &g[2], 4);
        k.depthMode = g[3];
        k.pUnk470Source = reinterpret_cast<const u64*>(kUnk470Source);
        k.pFaceTable = face;

        g_ev.clear();
        reinterpret_cast<CubeManager*>(M)->SetupFrame(k);
        for (auto& e : g_ev) faces += e[0] == 8;
        const uint32_t crc = crc32(reinterpret_cast<const uint8_t*>(kData), kSize);
        int r = g_ev.size() == want.size() ? 0 : 2;
        size_t firstBad = 0;
        for (size_t i = 0; i < g_ev.size() && i < want.size() && r < 2; i++) {
            const int x = libs_compare::compare(g_ev[i], want[i]);
            if (x == 2) firstBad = i;
            r = x > r ? x : r;
        }
        if (r == 2 && g_ev.size() == want.size()) {
            bool onlyFrustum = true;
            for (size_t i = 0; i < g_ev.size(); i++)
                if (libs_compare::compare(g_ev[i], want[i]) == 2 && g_ev[i][0] != 7 && g_ev[i][0] != 11) onlyFrustum = false;
            frustumOnly += onlyFrustum && crc == want_crc;
            if (onlyFrustum && crc == want_crc) { bad++; continue; }
        }
        inexact += r == 1;
        const bool ev_bad = r == 2;
        if (ev_bad || crc != want_crc) {
            bad++;
            if (shown++ < 8) {
                std::printf("case %u:%s%s (events libs %zu engine %zu)\n", c, ev_bad ? " events" : "",
                            crc != want_crc ? " memory" : "", g_ev.size(), want.size());
                for (size_t i = firstBad; i < g_ev.size() || i < want.size(); i++) {
                    if (i < g_ev.size() && i < want.size() && libs_compare::compare(g_ev[i], want[i]) < 2) continue;
                    if (i >= g_ev.size() || i >= want.size()) {
                        std::printf("  #%zu: %s ends (kind %u)\n", i, i >= g_ev.size() ? "libs" : "engine",
                                    i >= g_ev.size() ? want[i][0] : g_ev[i][0]);
                        break;
                    }
                    std::printf("  #%zu kind %u/%u:", i, g_ev[i][0], want[i][0]);
                    for (size_t j = 0, s = 0; j < g_ev[i].size() && j < want[i].size() && s < 8; j++)
                        if (!libs_compare::near(g_ev[i][j], want[i][j])) std::printf(" [%zu] %x/%x", j, g_ev[i][j], want[i][j]), s++;
                    std::printf("\n");
                    break;
                }
            }
        }
    }
    std::printf("faces: %u; differing only in the frustum's words: %u\n", faces, frustumOnly);
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
