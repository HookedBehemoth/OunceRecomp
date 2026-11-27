// Runs hr/port/vfx's water-pass effect entries (pass_water.cpp: pass_water, vfx_draw_methods_14_15 / _11_12,
// vfx_colour_writes_set; view_kind_method.cpp: vfx_draw_view_kind_method) on the cases emu.py wrote and compares the
// hook log (values and the camera block, +0xac masked; the eye CB+0x70..+0x7b NaN-class equal) and the data region
// after the call with the engine's. vfx_group_has_emitters, draw_method_dispatch and vfx_draw_scene_method
// (draw_method.cpp, verified on their own) are the same logging stubs emu.py puts at the engine's functions, so the
// test covers exactly the two files. The data region is mapped at emu.py's address, so the case pointers are valid.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/vfx_pass_water/host.cpp
//        hr/port/vfx/pass_water.cpp hr/port/vfx/view_kind_method.cpp -o <scratch>/vpw_host
// Run: <scratch>/vpw_host <cases.bin>
#include <sys/mman.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "port/vfx/draw_method.h"
#include "port/vfx/pass_water.h"
#include "port/vfx/view_kind_method.h"

using namespace hr::port::vfx;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x100000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);
enum : uint32_t { kTls = 0x500, kCore = 0x501, kHas = 0x600, kDispatch = 0x601, kScene = 0x602, kMask = 0x603,
                  kPre = 0x604 };

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
template <class T> T* P(uint64_t a) { return reinterpret_cast<T*>(a); }
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }

[[noreturn]] void unexpected(const char* what) {
    std::fprintf(stderr, "unexpected hook %s\n", what);
    std::abort();
}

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

/// The case's state the stubs share: the log, the return script, the view whose camera record they swap
struct State {
    Log log;
    std::vector<uint64_t> rets;
    size_t next = 0;
    bool short_script = false;
    VfxDrawView* view = nullptr;
    const uint8_t* cams[2] = {};
    uint64_t ret() {
        if (next >= rets.size()) {
            short_script = true;
            return 0;
        }
        return rets[next++];
    }
    /// The dispatch / scene_method / colour-mask / pre-draw stubs: bit 0 of the value swaps [view+0x18]
    void swap(uint64_t v) {
        if (!(v & 1) || !view) return;
        view->camera = view->camera == cams[0] ? cams[1] : cams[0];
    }
};
State* g_state;

#define UNEXPECTED override { unexpected(__func__); }

struct Hooks final : VfxHooks {
    int32_t core_number() override {
        g_state->log.entry(kTls, {});
        const uint64_t t = g_state->ret();
        if (t != 0) return (int32_t)((uint32_t)t - 1);
        g_state->log.entry(kCore, {});
        return (int32_t)g_state->ret();
    }
    void water_pre_draw(uint64_t, VfxGfxContext* gfx, const VfxViewSet* views, VfxDrawView* view, uint32_t index,
                        VfxPassContext* ctx) override {
        g_state->log.entry(kPre, {A(gfx), A(views), A(view), index, A(ctx)});
        g_state->swap(g_state->ret());
    }
    void colour_write_mask(VfxCmd8 cmd, uint32_t mask) override {
        g_state->log.entry(kMask, {cmd, mask});
        g_state->swap(g_state->ret());
    }

    // ---- not reached from the water-pass entries ----
    void nvn_bind_program(VfxCmd8, const void*, uint32_t) UNEXPECTED
    void nvn_bind_uniform_buffer(VfxCmd8, uint32_t, int32_t, uint64_t, uint64_t) UNEXPECTED
    void nvn_bind_storage_buffer(VfxCmd8, uint32_t, int32_t, uint64_t, uint64_t) UNEXPECTED
    void nvn_bind_blend_state(VfxCmd8, const void*) UNEXPECTED
    void nvn_bind_channel_mask_state(VfxCmd8, const void*) UNEXPECTED
    void nvn_bind_color_state(VfxCmd8, const void*) UNEXPECTED
    void nvn_set_blend_color(VfxCmd8, const float*) UNEXPECTED
    void nvn_bind_depth_stencil_state(VfxCmd8, const void*) UNEXPECTED
    void nvn_set_stencil_value_mask(VfxCmd8, int32_t, uint32_t) UNEXPECTED
    void nvn_set_stencil_mask(VfxCmd8, int32_t, uint32_t) UNEXPECTED
    void nvn_set_stencil_ref(VfxCmd8, int32_t, uint32_t) UNEXPECTED
    void nvn_set_depth_bounds(VfxCmd8, bool, float, float) UNEXPECTED
    void nvn_bind_polygon_state(VfxCmd8, const void*) UNEXPECTED
    void nvn_set_polygon_offset_clamp(VfxCmd8, float, float, float) UNEXPECTED
    void nvn_bind_multisample_state(VfxCmd8, const void*) UNEXPECTED
    void nvn_set_sample_mask(VfxCmd8, uint32_t) UNEXPECTED
    void nvn_set_depth_clamp(VfxCmd8, bool) UNEXPECTED
    void nvn_set_rasterizer_discard(VfxCmd8, bool) UNEXPECTED
    void nvn_set_conservative_raster_enable(VfxCmd8, bool) UNEXPECTED
    uint64_t nvn_get_texture_handle(VfxCmd8, uint32_t, uint32_t) UNEXPECTED
    void nvn_bind_texture(VfxCmd8, uint32_t, int32_t, uint64_t) UNEXPECTED
    void nvn_bind_vertex_attrib_state(VfxCmd8, int32_t, const void*) UNEXPECTED
    void nvn_bind_vertex_stream_state(VfxCmd8, int32_t, const void*) UNEXPECTED
    void nvn_bind_vertex_buffer(VfxCmd8, int32_t, uint64_t, uint64_t) UNEXPECTED
    void module_358(VfxModule*, VfxCmd8, VfxRenderer*, const VfxGfxShader*, VfxRenderInfo&) UNEXPECTED
    void callback_program_bind(VfxCallbackObject*, VfxCmd8, VfxRenderer*, const VfxGfxShader*, VfxRenderInfo&)
        UNEXPECTED
    void callback_program_bind_args(VfxCallbackObject*, VfxCmd8, VfxRenderer*, const VfxGfxShader*,
                                    VfxCallbackDrawArgs&)
        UNEXPECTED
    void texture_bind_callback(uint64_t, VfxCmd8, GfxStage, int32_t, uint64_t, uint64_t, VfxTextureBindArgs&)
        UNEXPECTED
    void primitive_bind_vertex_buffer(VfxPrimitive*, VfxCmd8, uint32_t, VfxMeshInfo&) UNEXPECTED
    void resource_bind(VfxRendererResource*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) UNEXPECTED
    const VfxBlendStateObject* gsys_blend_state(uint64_t) UNEXPECTED
    uint64_t system_tick() UNEXPECTED
    void sysbind_system(VfxCameraBlock&) UNEXPECTED
    void system_bind_other(uint64_t, VfxSystem*, VfxCameraBlock&) UNEXPECTED
    void set_geometry_processing_mode_off(void*) UNEXPECTED
    void view_param_build(VfxViewParam&, int32_t, int32_t, const float[4][4], const float[4][4], float, float)
        UNEXPECTED
    void view_param_finish(VfxViewParam&, float, float) UNEXPECTED
    void draw_list_emplace(VfxDrawEntryVector&) UNEXPECTED
    float draw_list_key(uint64_t, VfxEmitterSet*, const VfxDrawKeyArgs&) UNEXPECTED
    void draw_list_sort(VfxDrawEntry*, VfxDrawEntry*, uint64_t) UNEXPECTED
    bool callback_eset_check(VfxCallbackObject*, VfxEmitterSet*, VfxEsetInfo&) UNEXPECTED
    bool callback_emitter_check(VfxCallbackObject*, VfxEmitter*, VfxEmitterInfo&) UNEXPECTED
    void callback_renderer_prepare(VfxCallbackObject*, VfxRenderer*, VfxRenderInfo&) UNEXPECTED
    bool callback_renderer_check(VfxCallbackObject*, VfxRenderer*, VfxRenderInfo&) UNEXPECTED
    bool callback_renderer_check_cmd(VfxCallbackObject*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) UNEXPECTED
    void callback_renderer_bind(VfxCallbackObject*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) UNEXPECTED
    void callback_renderer_bind_pass(VfxCallbackObject*, VfxCmd8, VfxRenderer*, int32_t, uint64_t, VfxCallbackDrawArgs&)
        UNEXPECTED
    void callback_pass_bind(VfxCallbackObject*, VfxCmd8, VfxRenderer*, int32_t, uint64_t, VfxCallbackDrawArgs&)
        UNEXPECTED
    void callback_renderer_post(VfxCallbackObject*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) UNEXPECTED
    void callback_notify(VfxCallbackObject*, uint32_t, VfxCmd8, void*, void*) UNEXPECTED
    bool gsys_eset_cull(VfxCallbackObject*, VfxEmitterSet*, VfxEsetInfo&) UNEXPECTED
    void gsys_renderer_prepare(VfxCallbackObject*, VfxRenderer*, VfxRenderInfo&) UNEXPECTED
    void gsys_renderer_bind(VfxCallbackObject*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) UNEXPECTED
    void pass_draw_callback(uint64_t, VfxCmd8, VfxPassDrawArgs&) UNEXPECTED
    bool resource_ready(VfxRendererResource*) UNEXPECTED
    uint32_t resource_type(VfxRendererResource*) UNEXPECTED
    void module_340(VfxModule*, VfxRenderer*, VfxRenderInfo&) UNEXPECTED
    bool module_348(VfxModule*, VfxRenderer*, VfxRenderInfo&) UNEXPECTED
    bool module_350(VfxModule*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) UNEXPECTED
    void module_360(VfxModule*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) UNEXPECTED
    void module_368(VfxModule*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) UNEXPECTED
    VfxPrimitive* module_370(VfxModule*, VfxRenderInfo&) UNEXPECTED
    int32_t module_378(VfxModule*, int32_t, VfxRenderInfo&) UNEXPECTED
    void renderer_draw(VfxRenderer*, VfxCmd8, VfxRenderInfo&) UNEXPECTED
    void primitive_draw(VfxPrimitive*, VfxCmd8, int32_t, int32_t, VfxMeshInfo&) UNEXPECTED
    void particle_sort_runs(VfxRenderer*, VfxSortRuns&, int32_t*, VfxRenderInfo&) UNEXPECTED
    void draw_arrays_instanced(VfxCmd8, int32_t, int32_t, int32_t, int32_t, int32_t) UNEXPECTED
    void draw_elements_instanced(VfxCmd8, int32_t, int32_t, const void*, uint32_t, int32_t, int32_t, int32_t)
        UNEXPECTED
};

bool float_equal(const uint8_t* a, const uint8_t* b) {
    if (std::memcmp(a, b, 4) == 0) return true;
    float x, y;
    std::memcpy(&x, a, 4);
    std::memcpy(&y, b, 4);
    return std::isnan(x) && std::isnan(y);
}

}  // namespace

// ---- the draw_method.cpp entries the ported code calls: logging stubs like emu.py's ----

namespace hr::port::vfx {

bool vfx_group_has_emitters(const VfxSystem* sys, int32_t group, uint64_t mask) {
    g_state->log.entry(kHas, {A(sys), (uint32_t)group, mask});
    return g_state->ret() & 1;
}

void draw_method_dispatch(VfxManager& mgr, VfxGfxContext* gfx, const int32_t* groups, int32_t count, uint32_t mask,
                          VfxCameraBlock& cb, bool last_group, VfxHooks&) {
    uint8_t b[0xf8];
    std::memcpy(b, &cb, 0xf8);
    std::memset(b + 0xac, 0, 4);
    g_state->log.entry(kDispatch, {A(&mgr), A(gfx), A(groups), (uint32_t)count, mask, (uint32_t)last_group}, b, 0xf8);
    g_state->swap(g_state->ret());
}

void vfx_draw_scene_method(VfxDrawView& view, VfxGfxContext* gfx, const VfxViewSet& views, uint32_t method,
                           uint32_t variation, VfxPassContext* ctx, uint32_t kind, const VfxManager*, VfxManager*,
                           VfxHooks&) {
    g_state->log.entry(kScene, {A(&view), A(gfx), A(&views), method, variation, A(ctx), kind});
    g_state->swap(g_state->ret());
}

}  // namespace hr::port::vfx

/// The log compare: entry by entry, the dispatch's camera block eye (CB+0x70..+0x7b) NaN-class equal
static bool logs_equal(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    if (a.size() != b.size()) return false;
    size_t o = 0;
    while (o < a.size()) {
        uint32_t id, nv, nb;
        std::memcpy(&id, a.data() + o, 4);
        std::memcpy(&nv, a.data() + o + 4, 4);
        const size_t head = 8 + 8 * (size_t)nv;
        if (o + head + 4 > a.size()) return false;
        std::memcpy(&nb, a.data() + o + head, 4);
        const size_t len = head + 4 + nb;
        if (o + len > a.size()) return false;
        for (size_t k = 0; k < len; ++k) {
            const size_t blk = k - (head + 4);
            if (id == kDispatch && k >= head + 4 && blk >= 0x70 && blk < 0x7c) {
                if (!float_equal(a.data() + o + k, b.data() + o + k)) return false;
                k += 3;
                continue;
            }
            if (a[o + k] != b[o + k]) return false;
        }
        o += len;
    }
    return true;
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
    int bad[5] = {}, logged[5] = {};
    Hooks hooks;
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
                st.cams[0] = st.view->camera;
                // the second record: emu.py allocates the two right after each other (0x260 bytes each)
                st.cams[1] = st.view->camera + 0x260;
            };
            switch (kind) {
            case 0:
                set_view(p[0]);
                vfx_draw_view_kind_method(*P<VfxDrawView>(p[0]), P<VfxGfxContext>(p[1]), (uint32_t)p[2],
                                          (int32_t)p[3], P<uint8_t>(p[4]), P<uint8_t>(p[5]), P<uint8_t>(p[6]),
                                          (int32_t)p[7], P<VfxManager>(p[8]), *P<VfxPrimitiveTextures>(p[9]), hooks);
                break;
            case 1:
                set_view(p[3]);
                pass_water(*P<VfxWaterDrawer>(p[0]), P<VfxGfxContext>(p[1]), *P<VfxViewSet>(p[2]),
                           *P<VfxDrawView>(p[3]), (uint32_t)p[4], P<VfxPassContext>(p[5]), P<VfxManager>(p[6]),
                           *P<VfxPrimitiveTextures>(p[7]), hooks);
                break;
            case 2:
            case 3:
                set_view(p[2]);
                (kind == 2 ? vfx_draw_methods_14_15 : vfx_draw_methods_11_12)(
                    *P<VfxViewSetHolder>(p[0]), P<VfxGfxContext>(p[1]), *P<VfxDrawView>(p[2]), p[3] & 1,
                    P<VfxManager>(p[4]), *P<VfxPrimitiveTextures>(p[5]), hooks);
                break;
            case 4:
                vfx_colour_writes_set(p[0] & 1, P<VfxGfxContext>(p[1]), hooks);
                break;
            }

            bool ok = !st.short_script && st.next == st.rets.size() && logs_equal(st.log.bytes, want_log);
            for (uint32_t off = 0; off < memlen; ++off)
                if (want_mem[off] != g_data[off]) {
                    if (bad[kind] < 4)
                        std::printf("%s %u: data +0x%x engine %02x port %02x\n", names[kind], i, off, want_mem[off],
                                    g_data[off]);
                    ok = false;
                    break;
                }
            if (!ok && bad[kind] < 4) {
                std::printf("%s %u: log %zu / %u bytes%s, returns %zu / %u\n", names[kind], i, st.log.bytes.size(),
                            loglen, logs_equal(st.log.bytes, want_log) ? " (same)" : " (differs)", st.next, nret);
                size_t d = 0;
                while (d < want_log.size() && d < st.log.bytes.size() && want_log[d] == st.log.bytes[d]) ++d;
                std::printf("  first log byte difference at %zu:", d);
                for (size_t e = d & ~(size_t)3; e < d + 16 && e < want_log.size() && e < st.log.bytes.size(); ++e)
                    std::printf(" %02x/%02x", want_log[e], st.log.bytes[e]);
                std::printf("\n");
            }
            bad[kind] += !ok;
            logged[kind] += loglen != 0;
        }
    }
    int total = 0;
    for (uint32_t kind = 0; kind < nk; kind++) {
        std::printf("%-14s %u cases, %d differ (cases with hook calls %d)\n", names[kind], n, bad[kind], logged[kind]);
        total += bad[kind];
    }
    return total ? 1 : 0;
}
