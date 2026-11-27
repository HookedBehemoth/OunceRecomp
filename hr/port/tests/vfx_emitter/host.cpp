// Runs hr/port/vfx's vfx_draw (eset_draw.cpp, emitter_draw.cpp, renderer_module.cpp, particle_renderer.cpp,
// renderer_setup.cpp, mesh.cpp) on the cases emu.py wrote and compares the event log with the engine's, byte for byte.
// The system callback walkers (system_callbacks.cpp's scope) are replaced by the same logging stubs emu.py puts at
// the engine's walkers, so the test covers exactly the ports above. The data region is mapped at the address emu.py
// used, so the pointers in the case data are valid here; every stub with a result takes it from the case's script in
// call order, like emu.py's stubs.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Ihr hr/port/tests/vfx_emitter/host.cpp hr/port/vfx/eset_draw.cpp
//        hr/port/vfx/emitter_draw.cpp hr/port/vfx/renderer_module.cpp hr/port/vfx/particle_renderer.cpp
//        hr/port/vfx/renderer_setup.cpp
//        hr/port/vfx/{agl_bind,emitter_buffers,gfx_bind,gsys_blend,renderer_bind,renderer_state,vertex_bind,
//        view_block_upload}.cpp (phase 2; the bind hooks abort: vfx_bind_stubs.h) hr/port/vfx/mesh.cpp -o <scratch>/vfx_host
// Run: <scratch>/vfx_host <cases.bin>
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "../vfx_bind_stubs.h"
#include "port/vfx/eset_draw.h"
#include "port/vfx/system_callbacks.h"

using namespace hr::port::vfx;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x100000;

enum Ev : uint32_t {
    E_ESET_CHECK = 1, E_ESET_BEGIN, E_ESET_END, E_EM_CHECK, E_EM_BEGIN, E_EM_END, E_R_PREPARE, E_R_CHECK, E_R_CHECK_CMD,
    E_R_BIND, E_R_POST, E_PASS_BIND, E_PASS_DRAW, E_SORT, E_ARRAYS, E_ELEMENTS, E_R_DRAW, E_M340, E_M348, E_M350, E_M360,
    E_M368, E_M370, E_M378, E_RES_READY, E_RES_BIND, E_PRIM_DRAW, E_FINAL
};

std::vector<uint32_t> g_script;
size_t g_pos;
std::vector<uint8_t> g_log;
uint64_t g_prims[3];

uint32_t nxt() { return g_script[g_pos++ % g_script.size()]; }
bool rbool(uint32_t v) { return v % 5 != 0; }
uint64_t A(const void* p) { return (uint64_t)(uintptr_t)p; }

void put(const void* p, size_t n) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    g_log.insert(g_log.end(), b, b + n);
}
std::vector<uint8_t> blob(const void* p, size_t n, std::initializer_list<std::pair<size_t, size_t>> zero = {}) {
    std::vector<uint8_t> b(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n);
    for (auto [o, k] : zero) std::memset(b.data() + o, 0, k);
    return b;
}
// The masked words are never stored by the engine (stack residue): ri+0xc4 (vfx_emitter_draw 0x81261320, sp+0xc4),
// ei+0x64 / +0x7c (vfx_draw 0x81270d40, x29-0x1c / x29-0x4), emi+0x8c / +0xa4 (0x81270d40, sp+0x8c / sp+0xa4).
std::vector<uint8_t> ri_blob(const VfxRenderInfo& ri) { return blob(&ri, 0xd0, {{0xc4, 4}}); }
std::vector<uint8_t> ei_blob(const VfxEsetInfo& ei) { return blob(&ei, 0x80, {{0x64, 4}, {0x7c, 4}}); }
std::vector<uint8_t> emi_blob(const VfxEmitterInfo& e) { return blob(&e, 0xb0, {{0x8c, 4}, {0xa4, 4}}); }

void ev(uint32_t id, std::initializer_list<uint64_t> args, const std::vector<uint8_t>& b = {}) {
    const uint32_t n = (uint32_t)args.size();
    put(&id, 4);
    put(&n, 4);
    for (uint64_t a : args) put(&a, 8);
    const uint32_t bl = (uint32_t)b.size();
    put(&bl, 4);
    if (bl) put(b.data(), bl);
}
uint64_t w(int64_t v) { return (uint32_t)v; }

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
    uint32_t resource_type(VfxRendererResource*) override { no(); }
    void water_pre_draw(uint64_t, VfxGfxContext*, const VfxViewSet*, VfxDrawView*, uint32_t, VfxPassContext*) override {
        no();
    }
    void colour_write_mask(VfxCmd8, uint32_t) override { no(); }

    bool resource_ready(VfxRendererResource* res) override {
        ev(E_RES_READY, {A(res)});
        return rbool(nxt());
    }
    void resource_bind(VfxRendererResource* res, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri) override {
        ev(E_RES_BIND, {A(res), cmd, A(r)}, ri_blob(ri));
        const uint64_t a = nxt(), b = nxt();
        ri.cache.q0 = a | (b << 32);
        ri.cache.w8 = nxt();
    }
    void module_340(VfxModule* m, VfxRenderer* r, VfxRenderInfo& ri) override { ev(E_M340, {A(m), A(r)}, ri_blob(ri)); }
    bool module_348(VfxModule* m, VfxRenderer* r, VfxRenderInfo& ri) override {
        ev(E_M348, {A(m), A(r)}, ri_blob(ri));
        return rbool(nxt());
    }
    bool module_350(VfxModule* m, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri) override {
        ev(E_M350, {A(m), cmd, A(r)}, ri_blob(ri));
        return rbool(nxt());
    }
    void module_360(VfxModule* m, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri) override {
        ev(E_M360, {A(m), cmd, A(r)}, ri_blob(ri));
    }
    void module_368(VfxModule* m, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri) override {
        ev(E_M368, {A(m), cmd, A(r)}, ri_blob(ri));
    }
    VfxPrimitive* module_370(VfxModule* m, VfxRenderInfo& ri) override {
        ev(E_M370, {A(m)}, ri_blob(ri));
        const uint32_t v = nxt() % 4;
        return (v == 1 || v == 2) ? reinterpret_cast<VfxPrimitive*>(g_prims[v]) : nullptr;
    }
    int32_t module_378(VfxModule* m, int32_t n, VfxRenderInfo& ri) override {
        ev(E_M378, {A(m), w(n)}, ri_blob(ri));
        return (int32_t)(nxt() % 9) - 1;
    }
    void renderer_draw(VfxRenderer* r, VfxCmd8 cmd, VfxRenderInfo& ri) override {
        ev(E_R_DRAW, {A(r), cmd}, ri_blob(ri));
    }
    void primitive_draw(VfxPrimitive* p, VfxCmd8 cmd, int32_t inst, int32_t base, VfxMeshInfo& mi) override {
        // mi+0x14 never stored (0x812904a4 / 0x81291fd4: sp+0x8..0x13 then +0x18): masked
        ev(E_PRIM_DRAW, {A(p), cmd, w(inst), w(base)}, blob(&mi, 0x2c, {{0x14, 4}}));
    }
    void particle_sort_runs(VfxRenderer* r, VfxSortRuns& runs, int32_t* count, VfxRenderInfo& ri) override {
        std::vector<uint8_t> b = blob(&runs, 0x12), c = ri_blob(ri);
        b.insert(b.end(), c.begin(), c.end());
        ev(E_SORT, {A(r)}, b);
        const int32_t n = (int32_t)(nxt() % 6);
        for (int32_t i = 0; i < n; ++i) {
            const uint32_t e[2] = {0x11111111u, nxt() % 50};
            std::memcpy(runs.buffer + 8 * i, e, 8);
        }
        *count = n;
    }
    void draw_arrays_instanced(VfxCmd8 cmd, int32_t prim, int32_t count, int32_t first, int32_t inst,
                               int32_t base) override {
        ev(E_ARRAYS, {cmd, w(prim), w(count), w(first), w(inst), w(base)});
    }
    void draw_elements_instanced(VfxCmd8 cmd, int32_t prim, int32_t type, const void* buf, uint32_t count,
                                 int32_t first, int32_t inst, int32_t base) override {
        ev(E_ELEMENTS, {cmd, w(prim), w(type), A(buf), count, w(first), w(inst), w(base)});
    }
};

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }

}  // namespace

// ---- the system callback walkers, as emu.py's stubs at the engine's ----
namespace hr::port::vfx {

bool vfx_callback_eset_check(VfxSystem* sys, VfxEmitterSet* eset, VfxEsetInfo& ei, VfxHooks&) {
    ev(E_ESET_CHECK, {A(sys), A(eset)}, ei_blob(ei));
    return rbool(nxt());
}
bool vfx_callback_emitter_check(VfxSystem* sys, VfxEmitter* em, VfxEmitterInfo& emi, VfxHooks&) {
    ev(E_EM_CHECK, {A(sys), A(em)}, emi_blob(emi));
    return rbool(nxt());
}
void vfx_callback_renderer_prepare(VfxSystem* sys, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks&) {
    const uint32_t v = nxt();
    ev(E_R_PREPARE, {A(sys), A(r)}, ri_blob(ri));
    if (v % 4 == 0) ri.renderer_pass = (int32_t)((v >> 8) % 70) - 3;
}
bool vfx_callback_renderer_check(VfxSystem* sys, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks&) {
    ev(E_R_CHECK, {A(sys), A(r)}, ri_blob(ri));
    return rbool(nxt());
}
bool vfx_callback_renderer_check_cmd(VfxSystem* sys, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks&) {
    ev(E_R_CHECK_CMD, {A(sys), cmd, A(r)}, ri_blob(ri));
    return rbool(nxt());
}
void vfx_callback_renderer_bind(VfxSystem* sys, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks&) {
    ev(E_R_BIND, {A(sys), cmd, A(r)}, ri_blob(ri));
}
void vfx_callback_renderer_post(VfxSystem* sys, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks&) {
    ev(E_R_POST, {A(sys), cmd, A(r)}, ri_blob(ri));
}
void vfx_callback_eset_begin(VfxSystem* sys, VfxCmd8 cmd, VfxEmitterSet* eset, VfxEsetInfo& ei, VfxHooks&) {
    ev(E_ESET_BEGIN, {A(sys), cmd, A(eset)}, ei_blob(ei));
}
void vfx_callback_eset_end(VfxSystem* sys, VfxCmd8 cmd, VfxEmitterSet* eset, VfxEsetInfo& ei, VfxHooks&) {
    ev(E_ESET_END, {A(sys), cmd, A(eset)}, ei_blob(ei));
}
void vfx_callback_emitter_begin(VfxSystem* sys, VfxCmd8 cmd, VfxEmitter* em, VfxEmitterInfo& emi, VfxHooks&) {
    ev(E_EM_BEGIN, {A(sys), cmd, A(em)}, emi_blob(emi));
}
void vfx_callback_emitter_end(VfxSystem* sys, VfxCmd8 cmd, VfxEmitter* em, VfxEmitterInfo& emi, VfxHooks&) {
    ev(E_EM_END, {A(sys), cmd, A(em)}, emi_blob(emi));
}
void vfx_callback_pass_bind(VfxSystem* sys, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks&) {
    ev(E_PASS_BIND, {A(sys), cmd, A(r)}, ri_blob(ri));
}
void vfx_callback_program_bind(VfxSystem*, VfxCmd8, VfxRenderer*, const VfxGfxShader*, VfxRenderInfo&, VfxHooks&) {
    vfx_bind_unexpected("vfx_callback_program_bind");   // phase 2: the particle resource's bind is not reached
}
void vfx_pass_draw_callbacks(VfxSystem* sys, VfxCmd8 cmd, VfxPassDrawArgs& args, VfxHooks&) {
    ev(E_PASS_DRAW, {A(sys), cmd}, blob(&args, 0x30));
}

}  // namespace hr::port::vfx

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
        uint64_t p[8];
        for (uint64_t& v : p) rd(f, v);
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
        g_prims[1] = p[6];
        g_prims[2] = p[7];
        VfxMethodInfo* mi = reinterpret_cast<VfxMethodInfo*>(p[4]);
        vfx_draw(reinterpret_cast<VfxEmitterSet*>(p[0]), (VfxCmd8)p[1], (int32_t)p[2], p[3], *mi, (int32_t)p[5],
                 hooks);
        ev(E_FINAL, {}, blob(mi, 0x98));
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
