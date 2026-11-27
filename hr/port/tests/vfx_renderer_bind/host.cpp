// Runs hr/port/vfx's vfx_particle_renderer_draw (particle_renderer.cpp) and everything below it (renderer_state.cpp,
// renderer_bind.cpp, view_block_upload.cpp, emitter_buffers.cpp, gfx_bind.cpp, agl_bind.cpp, gsys_blend.cpp,
// vertex_bind.cpp, mesh.cpp, renderer_module.cpp's +0x358 / +0x370 fan-outs, system_callbacks.cpp's program-bind
// walker) on the cases emu.py wrote, and compares the event log (every NVN call with its arguments, the vfuncs of the
// objects that are not ported, the data region's hash and the render info after the call) with the engine's, byte
// for byte. The data region is mapped at the address emu.py used, so the pointers in the case data are valid here;
// every stub takes its result and its mutation from the case's script in call order, like emu.py's stubs.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Ihr hr/port/tests/vfx_renderer_bind/host.cpp hr/port/vfx/*.cpp
//        -o <scratch>/rb_host
// Run: <scratch>/rb_host <cases.bin>
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>

#define VFX_BIND_STUBS_NO_BUFFER
#include "../vfx_bind_stubs.h"
#include "port/vfx/particle_renderer.h"

using namespace hr::port::vfx;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x100000;

enum Ev : uint32_t {
    E_PROGRAM = 1, E_UBO, E_SSBO, E_BLEND, E_CHANNEL, E_COLOR, E_BLEND_COLOR, E_DS, E_SVMASK, E_SMASK, E_SREF, E_DBOUNDS,
    E_POLY, E_OFFSET, E_MS, E_SAMPLE, E_DCLAMP, E_DISCARD, E_CONSERV, E_HANDLE, E_TEXTURE, E_ATTRIB, E_STREAM, E_VBUF,
    E_MAP, E_FLUSH, E_M358, E_CB120, E_CB128, E_TEXCB, E_PRIM78, E_M370, E_FINAL
};

std::vector<uint32_t> g_script;
size_t g_pos;
std::vector<uint8_t> g_log;
std::vector<uint64_t> g_muts;
uint64_t g_prims[3], g_sys[2], g_ri, g_map;

uint32_t nxt() { return g_script[g_pos++ % g_script.size()]; }
uint64_t A(const void* p) { return (uint64_t)(uintptr_t)p; }
uint64_t Q(uint64_t a) {
    uint64_t v;
    std::memcpy(&v, reinterpret_cast<const void*>(a), 8);
    return v;
}
void setq(uint64_t a, uint64_t v) { std::memcpy(reinterpret_cast<void*>(a), &v, 8); }
uint64_t fb(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
uint64_t w(int64_t v) { return (uint32_t)v; }

void put(const void* p, size_t n) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    g_log.insert(g_log.end(), b, b + n);
}
std::vector<uint8_t> blob(const void* p, size_t n, std::initializer_list<std::pair<size_t, size_t>> zero = {}) {
    std::vector<uint8_t> b(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n);
    for (auto [o, k] : zero) std::memset(b.data() + o, 0, k);
    return b;
}
// ri+0xc4 is never stored by the engine (vfx_emitter_draw 0x81261320 sp+0xc4: stack residue), so masked
std::vector<uint8_t> ri_blob(const void* ri) { return blob(ri, 0xd0, {{0xc4, 4}}); }
void ev(uint32_t id, std::initializer_list<uint64_t> args, const std::vector<uint8_t>& b = {}) {
    const uint32_t n = (uint32_t)args.size();
    put(&id, 4);
    put(&n, 4);
    for (uint64_t a : args) put(&a, 8);
    const uint32_t bl = (uint32_t)b.size();
    put(&bl, 4);
    if (bl) put(b.data(), bl);
}

/// emu.py's mutate(): 1 in 3 rewrites a mutable qword or swaps [ri+0x38] between the two systems
void mutate() {
    static const uint64_t kVals[8] = {~0ull, 0, 1, 2, 0xffffffffull, 0x1ffffffffull, 0xffffffff00000000ull,
                                      0x200000003ull};
    const uint32_t v = nxt();
    if (v % 3) return;
    const size_t k = (v >> 2) % (g_muts.size() + 1);
    if (k == g_muts.size()) {
        setq(g_ri + 0x38, Q(g_ri + 0x38) == g_sys[0] ? g_sys[1] : g_sys[0]);
        return;
    }
    const uint32_t u = nxt();
    uint64_t val;
    if (u & 0x100) {
        val = kVals[u % 8];
    } else {
        const uint64_t lo = nxt();
        val = lo | ((uint64_t)nxt() << 32);
    }
    setq(g_muts[k], val);
}

/// emu.py's dhash
uint64_t dhash(const uint8_t* p, size_t n) {
    uint64_t h = 0;
    for (size_t i = 0; i * 8 < n; ++i) {
        uint64_t x = 0;
        std::memcpy(&x, p + 8 * i, n - 8 * i < 8 ? n - 8 * i : 8);
        h += (x ^ (i * 0x9e3779b97f4a7c15ull)) * 0xff51afd7ed558ccdull;
    }
    return h;
}

uint64_t C(VfxCmd8 cmd) { return Q(cmd + 0xd0); }

struct Hooks final : VfxBindHooksUnexpected {
    [[noreturn]] static void no() { std::fprintf(stderr, "unexpected hook\n"); std::abort(); }
    int32_t core_number() override { no(); }
    uint64_t system_tick() override { no(); }
    void sysbind_system(VfxCameraBlock&) override { no(); }
    void system_bind_other(uint64_t, VfxSystem*, VfxCameraBlock&) override { no(); }
    void set_geometry_processing_mode_off(void*) override { no(); }
    void view_param_build(VfxViewParam&, int32_t, int32_t, const float[4][4], const float[4][4], float,
                          float) override { no(); }
    void view_param_finish(VfxViewParam&, float, float) override { no(); }
    void draw_list_emplace(VfxDrawEntryVector&) override { no(); }
    float draw_list_key(uint64_t, VfxEmitterSet*, const VfxDrawKeyArgs&) override { no(); }
    void draw_list_sort(VfxDrawEntry*, VfxDrawEntry*, uint64_t) override { no(); }
    bool callback_eset_check(VfxCallbackObject*, VfxEmitterSet*, VfxEsetInfo&) override { no(); }
    bool callback_emitter_check(VfxCallbackObject*, VfxEmitter*, VfxEmitterInfo&) override { no(); }
    void callback_renderer_prepare(VfxCallbackObject*, VfxRenderer*, VfxRenderInfo&) override { no(); }
    bool callback_renderer_check(VfxCallbackObject*, VfxRenderer*, VfxRenderInfo&) override { no(); }
    bool callback_renderer_check_cmd(VfxCallbackObject*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) override { no(); }
    void callback_renderer_bind(VfxCallbackObject*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) override { no(); }
    void callback_renderer_bind_pass(VfxCallbackObject*, VfxCmd8, VfxRenderer*, int32_t, uint64_t,
                                     VfxCallbackDrawArgs&) override { no(); }
    void callback_pass_bind(VfxCallbackObject*, VfxCmd8, VfxRenderer*, int32_t, uint64_t,
                            VfxCallbackDrawArgs&) override { no(); }
    void callback_renderer_post(VfxCallbackObject*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) override { no(); }
    void callback_notify(VfxCallbackObject*, uint32_t, VfxCmd8, void*, void*) override { no(); }
    bool gsys_eset_cull(VfxCallbackObject*, VfxEmitterSet*, VfxEsetInfo&) override { no(); }
    void gsys_renderer_prepare(VfxCallbackObject*, VfxRenderer*, VfxRenderInfo&) override { no(); }
    void gsys_renderer_bind(VfxCallbackObject*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) override { no(); }
    void pass_draw_callback(uint64_t, VfxCmd8, VfxPassDrawArgs&) override { no(); }
    bool resource_ready(VfxRendererResource*) override { no(); }
    uint32_t resource_type(VfxRendererResource*) override { no(); }
    void module_340(VfxModule*, VfxRenderer*, VfxRenderInfo&) override { no(); }
    bool module_348(VfxModule*, VfxRenderer*, VfxRenderInfo&) override { no(); }
    bool module_350(VfxModule*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) override { no(); }
    void module_360(VfxModule*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) override { no(); }
    void module_368(VfxModule*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) override { no(); }
    int32_t module_378(VfxModule*, int32_t, VfxRenderInfo&) override { no(); }
    void renderer_draw(VfxRenderer*, VfxCmd8, VfxRenderInfo&) override { no(); }
    void primitive_draw(VfxPrimitive*, VfxCmd8, int32_t, int32_t, VfxMeshInfo&) override { no(); }
    void particle_sort_runs(VfxRenderer*, VfxSortRuns&, int32_t*, VfxRenderInfo&) override { no(); }
    void draw_arrays_instanced(VfxCmd8, int32_t, int32_t, int32_t, int32_t, int32_t) override { no(); }
    void draw_elements_instanced(VfxCmd8, int32_t, int32_t, const void*, uint32_t, int32_t, int32_t,
                                 int32_t) override { no(); }
    void water_pre_draw(uint64_t, VfxGfxContext*, const VfxViewSet*, VfxDrawView*, uint32_t, VfxPassContext*) override {
        no();
    }
    void colour_write_mask(VfxCmd8, uint32_t) override { no(); }

    // ---- NVN ----
    void nvn_bind_program(VfxCmd8 cmd, const void* program, uint32_t bits) override {
        ev(E_PROGRAM, {C(cmd), A(program), bits});
    }
    void nvn_bind_uniform_buffer(VfxCmd8 cmd, uint32_t stage, int32_t slot, uint64_t address, uint64_t size) override {
        ev(E_UBO, {C(cmd), stage, w(slot), address, size});
    }
    void nvn_bind_storage_buffer(VfxCmd8 cmd, uint32_t stage, int32_t slot, uint64_t address, uint64_t size) override {
        ev(E_SSBO, {C(cmd), stage, w(slot), address, size});
    }
    void nvn_bind_blend_state(VfxCmd8 cmd, const void* p) override { ev(E_BLEND, {C(cmd), A(p)}); }
    void nvn_bind_channel_mask_state(VfxCmd8 cmd, const void* p) override { ev(E_CHANNEL, {C(cmd), A(p)}); }
    void nvn_bind_color_state(VfxCmd8 cmd, const void* p) override { ev(E_COLOR, {C(cmd), A(p)}); }
    void nvn_set_blend_color(VfxCmd8 cmd, const float* rgba) override {
        ev(E_BLEND_COLOR, {C(cmd), A(rgba)}, blob(rgba, 16));
    }
    void nvn_bind_depth_stencil_state(VfxCmd8 cmd, const void* p) override { ev(E_DS, {C(cmd), A(p)}); }
    void nvn_set_stencil_value_mask(VfxCmd8 cmd, int32_t face, uint32_t m) override {
        ev(E_SVMASK, {C(cmd), w(face), m});
    }
    void nvn_set_stencil_mask(VfxCmd8 cmd, int32_t face, uint32_t m) override { ev(E_SMASK, {C(cmd), w(face), m}); }
    void nvn_set_stencil_ref(VfxCmd8 cmd, int32_t face, uint32_t r) override { ev(E_SREF, {C(cmd), w(face), r}); }
    void nvn_set_depth_bounds(VfxCmd8 cmd, bool on, float n, float f) override {
        ev(E_DBOUNDS, {C(cmd), (uint64_t)on, fb(n), fb(f)});
    }
    void nvn_bind_polygon_state(VfxCmd8 cmd, const void* p) override { ev(E_POLY, {C(cmd), A(p)}); }
    void nvn_set_polygon_offset_clamp(VfxCmd8 cmd, float factor, float units, float clamp) override {
        ev(E_OFFSET, {C(cmd), fb(factor), fb(units), fb(clamp)});
    }
    void nvn_bind_multisample_state(VfxCmd8 cmd, const void* p) override { ev(E_MS, {C(cmd), A(p)}); }
    void nvn_set_sample_mask(VfxCmd8 cmd, uint32_t m) override { ev(E_SAMPLE, {C(cmd), m}); }
    void nvn_set_depth_clamp(VfxCmd8 cmd, bool on) override { ev(E_DCLAMP, {C(cmd), (uint64_t)on}); }
    void nvn_set_rasterizer_discard(VfxCmd8 cmd, bool on) override { ev(E_DISCARD, {C(cmd), (uint64_t)on}); }
    void nvn_set_conservative_raster_enable(VfxCmd8 cmd, bool on) override { ev(E_CONSERV, {C(cmd), (uint64_t)on}); }
    uint64_t nvn_get_texture_handle(VfxCmd8 cmd, uint32_t texture, uint32_t sampler) override {
        ev(E_HANDLE, {Q(Q(cmd + 8)), texture, sampler});
        const uint64_t lo = nxt();
        const uint64_t h = lo | ((uint64_t)nxt() << 32);
        mutate();
        return h;
    }
    void nvn_bind_texture(VfxCmd8 cmd, uint32_t stage, int32_t slot, uint64_t handle) override {
        ev(E_TEXTURE, {C(cmd), stage, w(slot), handle});
    }
    void nvn_bind_vertex_attrib_state(VfxCmd8 cmd, int32_t n, const void* p) override {
        ev(E_ATTRIB, {C(cmd), w(n), A(p)});
    }
    void nvn_bind_vertex_stream_state(VfxCmd8 cmd, int32_t n, const void* p) override {
        ev(E_STREAM, {C(cmd), w(n), A(p)});
    }
    void nvn_bind_vertex_buffer(VfxCmd8 cmd, int32_t index, uint64_t address, uint64_t size) override {
        ev(E_VBUF, {C(cmd), w(index), address, size});
    }

    // ---- objects that are not ported ----
    void module_358(VfxModule* m, VfxCmd8 cmd, VfxRenderer* r, const VfxGfxShader* shader,
                    VfxRenderInfo& ri) override {
        ev(E_M358, {A(m), cmd, A(r), A(shader)}, ri_blob(&ri));
        mutate();
    }
    VfxPrimitive* module_370(VfxModule* m, VfxRenderInfo& ri) override {
        ev(E_M370, {A(m)}, ri_blob(&ri));
        const uint32_t v = nxt() % 4;
        mutate();
        return (v == 1 || v == 2) ? reinterpret_cast<VfxPrimitive*>(g_prims[v]) : nullptr;
    }
    void callback_program_bind(VfxCallbackObject* obj, VfxCmd8 cmd, VfxRenderer* r, const VfxGfxShader* shader,
                               VfxRenderInfo& ri) override {
        ev(E_CB120, {A(obj), cmd, A(r), A(shader)}, ri_blob(&ri));
        mutate();
    }
    void callback_program_bind_args(VfxCallbackObject* obj, VfxCmd8 cmd, VfxRenderer* r, const VfxGfxShader* shader,
                                    VfxCallbackDrawArgs& args) override {
        // args+0x74 never stored (vfx_callback_program_bind 0x812ad9e0: sp+0x6c..0x73 then +0x78): masked
        ev(E_CB128, {A(obj), cmd, A(r), A(shader)}, blob(&args, 0x8c, {{0x74, 4}}));
        mutate();
    }
    void texture_bind_callback(uint64_t fn, VfxCmd8 cmd, GfxStage stage, int32_t slot, uint64_t texture,
                               uint64_t sampler, VfxTextureBindArgs& args) override {
        ev(E_TEXCB, {fn, cmd, (uint32_t)stage, w(slot), texture, sampler}, blob(&args, 0x14));
        mutate();
    }
    void primitive_bind_vertex_buffer(VfxPrimitive* p, VfxCmd8 cmd, uint32_t buffer, VfxMeshInfo& mi) override {
        // mi+0x14 never stored (0x812904a4 / 0x81291fd4: sp+0x8..0x13 then +0x18): masked
        ev(E_PRIM78, {A(p), cmd, buffer}, blob(&mi, 0x2c, {{0x14, 4}}));
        mutate();
    }
};

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }

}  // namespace

namespace hr::port::render {
uint8_t* nvn_buffer_map(uint64_t nvn_buffer) {
    ev(E_MAP, {nvn_buffer});
    return reinterpret_cast<uint8_t*>(g_map);
}
void nvn_buffer_flush_mapped_range(uint64_t nvn_buffer, uint64_t offset, uint64_t size) {
    ev(E_FLUSH, {nvn_buffer, offset, size});
}
}  // namespace hr::port::render

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    void* m = mmap(reinterpret_cast<void*>(kData), kDataSize, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (m != reinterpret_cast<void*>(kData)) { std::perror("mmap"); return 1; }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 1;
    uint32_t n;
    rd(f, n);
    Hooks hooks;
    uint64_t used = kDataSize;
    uint32_t bad = 0;
    std::vector<uint8_t> want;
    for (uint32_t c = 0; c < n; ++c) {
        std::memset(m, 0, used);
        used = 0;
        uint32_t chunks;
        rd(f, chunks);
        for (uint32_t i = 0; i < chunks; ++i) {
            uint64_t a;
            uint32_t len;
            rd(f, a);
            rd(f, len);
            if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 1;
            if (a + len - kData > used) used = a + len - kData;
        }
        uint64_t p[9];
        for (uint64_t& v : p) rd(f, v);
        uint32_t nm;
        rd(f, nm);
        g_muts.resize(nm);
        if (std::fread(g_muts.data(), 8, nm, f) != nm) return 1;
        uint32_t sl;
        rd(f, sl);
        g_script.resize(sl);
        if (std::fread(g_script.data(), 4, sl, f) != sl) return 1;
        uint32_t ll;
        rd(f, ll);
        want.resize(ll);
        if (std::fread(want.data(), 1, ll, f) != ll) return 1;
        g_pos = 0;
        g_log.clear();
        g_prims[0] = 0;
        g_prims[1] = p[4];
        g_prims[2] = p[5];
        g_sys[0] = p[6];
        g_sys[1] = p[7];
        g_ri = p[3];
        g_map = p[8];
        vfx_particle_renderer_draw(reinterpret_cast<VfxParticleResource*>(p[0]), (VfxCmd8)p[1],
                                   reinterpret_cast<VfxRenderer*>(p[2]), *reinterpret_cast<VfxRenderInfo*>(p[3]),
                                   hooks);
        ev(E_FINAL, {dhash(static_cast<const uint8_t*>(m), used)}, ri_blob(reinterpret_cast<void*>(p[3])));
        if (g_log != want) {
            size_t k = 0;
            while (k < g_log.size() && k < want.size() && g_log[k] == want[k]) ++k;
            if (bad < 10)
                std::printf("case %u: log differs at byte %zu (host %zu bytes, engine %zu bytes)\n", c, k,
                            g_log.size(), want.size());
            ++bad;
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
