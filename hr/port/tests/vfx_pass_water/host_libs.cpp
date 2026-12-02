// The libs/ variant of host.cpp: runs gsys's water-pass effect draws (libs/src/gsys/gsys_VfxWaterPass.cpp:
// DrawVfxViewKindMethod, DrawVfxWaterPass, DrawVfxMethods14And15 / 11And12, SetVfxColorWritesEnabled) on the cases
// emu.py wrote and compares the call log and the data region after the call with the engine's. The callees are the
// same logging stubs emu.py puts at the engine's functions: System::HasGroupEmitters, VfxManager::DrawMethodDispatch
// (its camera block: +0xac masked as in host.cpp; the eye +0x70..+0x7b with libs_compare's tolerance, the rest
// bitwise), VfxManager::DrawSceneMethod, SetVfxColorWriteMask, GetVfxCoreNumber and the drawer's pre-draw function
// (the drawer's +0x150 points at a host function for the run, restored before the memory compare).
// Not modelled: emu.py's stubs swap the view's camera record pointer (view +0x18) mid-pass to make every engine
// re-read visible. libs reads the record where it uses it; the engine keeps the camera object pointer (R + 0x60) of
// the first read. A differing case in which a stub swapped the record is counted apart ("camera swapped"); the game
// does not change the record during the pass.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_pass_water [seed]
#include <sys/mman.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "gsys/gsys_VfxDraw.h"
#include "port/tests/libs_compare.h"

using namespace gsys;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x100000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);
enum : uint32_t { kTls = 0x500, kCore = 0x501, kHas = 0x600, kDispatch = 0x601, kScene = 0x602, kMask = 0x603,
                  kPre = 0x604 };

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
template <class T> T* P(uint64_t a) { return reinterpret_cast<T*>(a); }
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }

struct Log {
    std::vector<uint8_t> bytes;
    void put32(uint32_t v) { bytes.insert(bytes.end(), (uint8_t*)&v, (uint8_t*)&v + 4); }
    void put64(uint64_t v) { bytes.insert(bytes.end(), (uint8_t*)&v, (uint8_t*)&v + 8); }
    void entry(uint32_t id, std::initializer_list<uint64_t> vals, const void* blk = nullptr, uint32_t n = 0) {
        put32(id);
        put32((uint32_t)vals.size());
        for (uint64_t v : vals) put64(v);
        put32(n);
        if (n) bytes.insert(bytes.end(), (const uint8_t*)blk, (const uint8_t*)blk + n);
    }
};

struct State {
    Log log;
    std::vector<uint64_t> rets;
    size_t next = 0;
    bool short_script = false, swapped = false;
    VfxDrawView* view = nullptr;
    const VfxCameraRecord* cams[2] = {};
    uint64_t ret() {
        if (next >= rets.size()) {
            short_script = true;
            return 0;
        }
        return rets[next++];
    }
    void swap(uint64_t v) {
        if (!(v & 1) || !view) return;
        view->pCameras = view->pCameras == cams[0] ? cams[1] : cams[0];
        swapped = true;
    }
};
State* g_state;

void pre_draw(VfxGfxContext* gfx, const VfxViewSet* views, VfxDrawView* view, u32 index, VfxPassContext* ctx) {
    g_state->log.entry(kPre, {A(gfx), A(views), A(view), index, A(ctx)});
    g_state->swap(g_state->ret());
}

}  // namespace

// ---- the callees: logging stubs like emu.py's ----

s32 gsys::GetVfxCoreNumber() {
    g_state->log.entry(kTls, {});
    const uint64_t t = g_state->ret();
    if (t != 0) return (int32_t)((uint32_t)t - 1);
    g_state->log.entry(kCore, {});
    return (int32_t)g_state->ret();
}

bool nn::vfx::System::HasGroupEmitters(s32 group, u64 mask) const {
    g_state->log.entry(kHas, {A(this), (uint32_t)group, mask});
    return g_state->ret() & 1;
}

void gsys::VfxManager::DrawMethodDispatch(VfxGfxContext* pGfx, const s32* pGroups, s32 groupCount, u32 methodMask,
                                          nn::vfx::CameraBlock& cb, bool includeLastGroup) {
    uint8_t b[0xf8];
    std::memcpy(b, &cb, 0xf8);
    std::memset(b + 0xac, 0, 4);
    g_state->log.entry(kDispatch, {A(this), A(pGfx), A(pGroups), (uint32_t)groupCount, methodMask,
                                   (uint32_t)includeLastGroup}, b, 0xf8);
    g_state->swap(g_state->ret());
}

void gsys::VfxManager::DrawSceneMethod(const VfxDrawView& view, VfxGfxContext* pGfx, const VfxViewSet& views,
                                       u32 method, u32 variation, VfxPassContext* pPassCtx, VfxViewKind kind,
                                       const VfxManager*, VfxManager*) {
    g_state->log.entry(kScene, {A(&view), A(pGfx), A(&views), method, variation, A(pPassCtx), static_cast<uint32_t>(kind)});
    g_state->swap(g_state->ret());
}

void gsys::SetVfxColorWriteMask(nn::gfx::CommandBuffer* pCmd, u32 mask) {
    g_state->log.entry(kMask, {A(pCmd), mask});
    g_state->swap(g_state->ret());
}

/// The log compare: entry by entry, bitwise but the dispatch's camera block eye (CB+0x70..+0x7b: tolerance). 3: an eye
/// word is infinite on one side and NaN on the other (a knife edge: overflowing products, which the engine's fused
/// multiply-adds keep infinite and libs' plain sum meets as inf - inf), counted apart
static int logs_compare(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    if (a.size() != b.size()) return 2;
    int r = 0;
    size_t o = 0;
    while (o < a.size()) {
        uint32_t id, nv, nb;
        std::memcpy(&id, a.data() + o, 4);
        std::memcpy(&nv, a.data() + o + 4, 4);
        const size_t head = 8 + 8 * (size_t)nv;
        if (o + head + 4 > a.size()) return 2;
        std::memcpy(&nb, a.data() + o + head, 4);
        const size_t len = head + 4 + nb;
        if (o + len > a.size()) return 2;
        for (size_t k = 0; k < len; ++k) {
            const size_t blk = k - (head + 4);
            if (id == kDispatch && k >= head + 4 && blk >= 0x70 && blk < 0x7c) {
                uint32_t x, y;
                std::memcpy(&x, a.data() + o + k, 4);
                std::memcpy(&y, b.data() + o + k, 4);
                if (x != y) {
                    float fx, fy;
                    std::memcpy(&fx, &x, 4), std::memcpy(&fy, &y, 4);
                    if ((std::isnan(fx) && std::isinf(fy)) || (std::isinf(fx) && std::isnan(fy))) {
                        r = 3;
                    } else {
                        if (!libs_compare::near(x, y)) return 2;
                        if (r == 0) r = 1;
                    }
                }
                k += 3;
                continue;
            }
            if (a[o + k] != b[o + k]) return 2;
        }
        o += len;
    }
    return r;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
        g_data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t nk, n;
    if (!f || !rd(f, nk) || !rd(f, n) || nk > 5) return 2;
    const char* names[5] = {"view_kind", "pass_water", "methods_14_15", "methods_11_12", "colour_writes"};
    int bad[5] = {}, swapped[5] = {}, inexact[5] = {}, overflow[5] = {};
    for (uint32_t kind = 0; kind < nk; kind++) {
        for (uint32_t i = 0; i < n; i++) {
            uint32_t k, nchunks;
            if (!rd(f, k) || !rd(f, nchunks) || k != kind) return 3;
            std::memset(g_data, 0, kDataSize);
            for (uint32_t c = 0; c < nchunks; c++) {
                uint64_t a;
                uint32_t len;
                if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 3;
                if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 3;
            }
            uint64_t p[12];
            uint32_t nret, loglen, memlen;
            if (std::fread(p, 8, 12, f) != 12 || !rd(f, nret)) return 3;
            State st;
            g_state = &st;
            st.rets.resize(nret);
            if (nret && std::fread(st.rets.data(), 8, nret, f) != nret) return 3;
            if (!rd(f, loglen)) return 3;
            std::vector<uint8_t> want_log(loglen);
            if (loglen && std::fread(want_log.data(), 1, loglen, f) != loglen) return 3;
            if (!rd(f, memlen)) return 3;
            std::vector<uint8_t> want_mem(memlen);
            if (memlen && std::fread(want_mem.data(), 1, memlen, f) != memlen) return 3;

            auto set_view = [&](uint64_t v) {
                st.view = P<VfxDrawView>(v);
                st.cams[0] = st.view->pCameras;
                // the second record: emu.py allocates the two right after each other (0x260 bytes each)
                st.cams[1] = reinterpret_cast<const VfxCameraRecord*>(reinterpret_cast<const uint8_t*>(st.cams[0]) + 0x260);
            };
            switch (kind) {
            case 0:
                set_view(p[0]);
                DrawVfxViewKindMethod(*P<VfxDrawView>(p[0]), P<VfxGfxContext>(p[1]), (uint32_t)p[2],
                                      static_cast<VfxViewKind>((int32_t)p[3]), P<const f32[4]>(p[4]),
                                      P<const f32[4]>(p[5]), P<const VfxCullCamera>(p[6]), (int32_t)p[7],
                                      P<VfxManager>(p[8]), *P<VfxPrimitiveTextures>(p[9]));
                break;
            case 1: {
                set_view(p[3]);
                auto* drawer = P<VfxWaterDrawer>(p[0]);
                const VfxWaterPreDrawFunction saved = drawer->pPreDraw;
                if (saved) drawer->pPreDraw = pre_draw;
                DrawVfxWaterPass(*drawer, P<VfxGfxContext>(p[1]), *P<VfxViewSet>(p[2]), *P<VfxDrawView>(p[3]),
                                 (uint32_t)p[4], P<VfxPassContext>(p[5]), P<VfxManager>(p[6]),
                                 *P<VfxPrimitiveTextures>(p[7]));
                drawer->pPreDraw = saved;
                break;
            }
            case 2:
            case 3:
                set_view(p[2]);
                (kind == 2 ? DrawVfxMethods14And15 : DrawVfxMethods11And12)(
                    *P<VfxViewSetHolder>(p[0]), P<VfxGfxContext>(p[1]), *P<VfxDrawView>(p[2]), p[3] & 1,
                    P<VfxManager>(p[4]), *P<VfxPrimitiveTextures>(p[5]));
                break;
            case 4:
                SetVfxColorWritesEnabled(p[0] & 1, P<VfxGfxContext>(p[1]));
                break;
            }

            const int lc = logs_compare(st.log.bytes, want_log);
            bool ok = !st.short_script && st.next == st.rets.size() && lc != 2;
            const bool mem_ok = memlen <= kDataSize && std::memcmp(want_mem.data(), g_data, memlen) == 0;
            ok = ok && mem_ok;
            if (!ok && st.swapped) {
                swapped[kind]++;
                continue;
            }
            if (ok && lc == 1) inexact[kind]++;
            if (ok && lc == 3) overflow[kind]++;
            if (!ok && bad[kind] < 4) {
                size_t d = 0;
                while (d < want_log.size() && d < st.log.bytes.size() && want_log[d] == st.log.bytes[d]) ++d;
                std::printf("%s %u: log %zu / %u bytes, first difference at %zu, returns %zu / %u%s\n", names[kind],
                            i, st.log.bytes.size(), loglen, d, st.next, nret, mem_ok ? "" : ", memory differs");
            }
            bad[kind] += !ok;
        }
    }
    int total = 0;
    for (uint32_t kind = 0; kind < nk; kind++) {
        std::printf("%-14s %u cases, %d differ (camera swapped mid-pass, not compared: %d; within tolerance: %d; eye overflow inf / NaN: %d)\n",
                    names[kind], n - swapped[kind], bad[kind], swapped[kind], inexact[kind], overflow[kind]);
        total += bad[kind];
    }
    return total ? 1 : 0;
}
