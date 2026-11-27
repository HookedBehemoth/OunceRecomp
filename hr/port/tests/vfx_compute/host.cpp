// Compares hr/port/vfx/compute.cpp (with the bind ports) with the engine's vfx_compute_pass 0x80664620 /
// vfx_compute_2x1 0x81260fc0 from emu.py: every hook call in order with its arguments and the info block's 0x88 bytes,
// the NVN uniform / storage binds, the dispatch, and the region afterwards, bitwise. The bool results are replayed.
// Build and run: hr/port/tests/run.sh vfx_compute [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/vfx/compute.h"
#include "port/render/cull_cpu_shapes.h"

using namespace hr::port::vfx;

namespace {
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x6000;
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
std::vector<std::vector<uint64_t>> g_ev, g_want;
uint64_t rel(const void* p) {
    const uintptr_t v = reinterpret_cast<uintptr_t>(p);
    return v >= DATA && v < DATA + 0x10000 ? v - DATA : v;
}
void push(std::vector<uint64_t> e, const VfxComputeInfo* info) {
    if (info) {
        uint64_t w[17];
        std::memcpy(w, info, 0x88);
        e.insert(e.end(), w, w + 17);
    }
    g_ev.push_back(std::move(e));
}
uint64_t replay() {
    const size_t i = g_ev.size() - 1;
    const uint64_t v = i < g_want.size() && !g_want[i].empty() ? g_want[i].back() : 0;
    g_ev[i].push_back(v);
    return v;
}
uint64_t nvn(VfxCmd8 cmd) { uint64_t v; std::memcpy(&v, reinterpret_cast<const void*>(cmd + 0xd0), 8); return v; }

struct Bind : VfxBindHooks {
    void nvn_bind_program(VfxCmd8 cmd, const void* program, uint32_t stage_bits) override { std::fprintf(stderr, "unexpected nvn_bind_program\n"); std::abort(); }
    void nvn_bind_blend_state(VfxCmd8 cmd, const void* blend_state) override { std::fprintf(stderr, "unexpected nvn_bind_blend_state\n"); std::abort(); }
    void nvn_bind_channel_mask_state(VfxCmd8 cmd, const void* channel_mask_state) override { std::fprintf(stderr, "unexpected nvn_bind_channel_mask_state\n"); std::abort(); }
    void nvn_bind_color_state(VfxCmd8 cmd, const void* color_state) override { std::fprintf(stderr, "unexpected nvn_bind_color_state\n"); std::abort(); }
    void nvn_set_blend_color(VfxCmd8 cmd, const float* rgba) override { std::fprintf(stderr, "unexpected nvn_set_blend_color\n"); std::abort(); }
    void nvn_bind_depth_stencil_state(VfxCmd8 cmd, const void* depth_stencil_state) override { std::fprintf(stderr, "unexpected nvn_bind_depth_stencil_state\n"); std::abort(); }
    void nvn_set_stencil_value_mask(VfxCmd8 cmd, int32_t face, uint32_t mask) override { std::fprintf(stderr, "unexpected nvn_set_stencil_value_mask\n"); std::abort(); }
    void nvn_set_stencil_mask(VfxCmd8 cmd, int32_t face, uint32_t mask) override { std::fprintf(stderr, "unexpected nvn_set_stencil_mask\n"); std::abort(); }
    void nvn_set_stencil_ref(VfxCmd8 cmd, int32_t face, uint32_t ref) override { std::fprintf(stderr, "unexpected nvn_set_stencil_ref\n"); std::abort(); }
    void nvn_set_depth_bounds(VfxCmd8 cmd, bool enable, float near_bound, float far_bound) override { std::fprintf(stderr, "unexpected nvn_set_depth_bounds\n"); std::abort(); }
    void nvn_bind_polygon_state(VfxCmd8 cmd, const void* polygon_state) override { std::fprintf(stderr, "unexpected nvn_bind_polygon_state\n"); std::abort(); }
    void nvn_set_polygon_offset_clamp(VfxCmd8 cmd, float factor, float units, float clamp) override { std::fprintf(stderr, "unexpected nvn_set_polygon_offset_clamp\n"); std::abort(); }
    void nvn_bind_multisample_state(VfxCmd8 cmd, const void* multisample_state) override { std::fprintf(stderr, "unexpected nvn_bind_multisample_state\n"); std::abort(); }
    void nvn_set_sample_mask(VfxCmd8 cmd, uint32_t mask) override { std::fprintf(stderr, "unexpected nvn_set_sample_mask\n"); std::abort(); }
    void nvn_set_depth_clamp(VfxCmd8 cmd, bool on) override { std::fprintf(stderr, "unexpected nvn_set_depth_clamp\n"); std::abort(); }
    void nvn_set_rasterizer_discard(VfxCmd8 cmd, bool on) override { std::fprintf(stderr, "unexpected nvn_set_rasterizer_discard\n"); std::abort(); }
    void nvn_set_conservative_raster_enable(VfxCmd8 cmd, bool on) override { std::fprintf(stderr, "unexpected nvn_set_conservative_raster_enable\n"); std::abort(); }
    uint64_t nvn_get_texture_handle(VfxCmd8 cmd, uint32_t texture_id, uint32_t sampler_id) override { std::fprintf(stderr, "unexpected nvn_get_texture_handle\n"); std::abort(); }
    void nvn_bind_texture(VfxCmd8 cmd, uint32_t stage, int32_t slot, uint64_t handle) override { std::fprintf(stderr, "unexpected nvn_bind_texture\n"); std::abort(); }
    void nvn_bind_vertex_attrib_state(VfxCmd8 cmd, int32_t count, const void* attribs) override { std::fprintf(stderr, "unexpected nvn_bind_vertex_attrib_state\n"); std::abort(); }
    void nvn_bind_vertex_stream_state(VfxCmd8 cmd, int32_t count, const void* streams) override { std::fprintf(stderr, "unexpected nvn_bind_vertex_stream_state\n"); std::abort(); }
    void nvn_bind_vertex_buffer(VfxCmd8 cmd, int32_t index, uint64_t address, uint64_t size) override { std::fprintf(stderr, "unexpected nvn_bind_vertex_buffer\n"); std::abort(); }
    void module_358(VfxModule* m, VfxCmd8 cmd, VfxRenderer* r, const VfxGfxShader* shader, VfxRenderInfo& ri) override { std::fprintf(stderr, "unexpected module_358\n"); std::abort(); }
    void callback_program_bind(VfxCallbackObject* obj, VfxCmd8 cmd, VfxRenderer* r, const VfxGfxShader* shader, VfxRenderInfo& ri) override { std::fprintf(stderr, "unexpected callback_program_bind\n"); std::abort(); }
    void callback_program_bind_args(VfxCallbackObject* obj, VfxCmd8 cmd, VfxRenderer* r, const VfxGfxShader* shader, VfxCallbackDrawArgs& args) override { std::fprintf(stderr, "unexpected callback_program_bind_args\n"); std::abort(); }
    void texture_bind_callback(uint64_t function, VfxCmd8 cmd, GfxStage stage, int32_t slot, uint64_t texture, uint64_t sampler, VfxTextureBindArgs& args) override { std::fprintf(stderr, "unexpected texture_bind_callback\n"); std::abort(); }
    void primitive_bind_vertex_buffer(VfxPrimitive* prim, VfxCmd8 cmd, uint32_t buffer, VfxMeshInfo& mi) override { std::fprintf(stderr, "unexpected primitive_bind_vertex_buffer\n"); std::abort(); }
    void resource_bind(VfxRendererResource* res, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri) override { std::fprintf(stderr, "unexpected resource_bind\n"); std::abort(); }
    const VfxBlendStateObject* gsys_blend_state(uint64_t offset) override { std::fprintf(stderr, "unexpected gsys_blend_state\n"); std::abort(); }
    void nvn_bind_uniform_buffer(VfxCmd8 cmd, uint32_t stage, int32_t slot, uint64_t address, uint64_t size) override {
        g_ev.push_back({10, nvn(cmd), stage, (uint32_t)slot, address, size});
    }
    void nvn_bind_storage_buffer(VfxCmd8 cmd, uint32_t stage, int32_t slot, uint64_t address, uint64_t size) override {
        g_ev.push_back({11, nvn(cmd), stage, (uint32_t)slot, address, size});
    }
};

struct Hooks : VfxComputeHooks {
    bool compute_program_bind(const void* owner, VfxCmd8 cmd, VfxEmitter* em, VfxComputeInfo& info) override {
        push({8, rel(owner), cmd, rel(em)}, &info);
        return replay() & 1;
    }
    void cb(uint64_t k, VfxCallbackObject* o, VfxCmd8 cmd, VfxEmitter* em, VfxComputeInfo& info) {
        push({k, rel(o), cmd, rel(em)}, &info);
    }
    void callback_compute_begin(VfxCallbackObject* o, VfxCmd8 c, VfxEmitter* e, VfxComputeInfo& i) override { cb(0, o, c, e, i); }
    bool callback_compute_check(VfxCallbackObject* o, VfxCmd8 c, VfxEmitter* e, VfxComputeInfo& i) override {
        // the engine's event has the result before the block
        const size_t at = g_ev.size();
        const uint64_t v = at < g_want.size() && g_want[at].size() > 4 ? g_want[at][4] : 0;
        std::vector<uint64_t> ev{1, rel(o), c, rel(e), v};
        push(ev, &i);
        return v & 1;
    }
    void callback_compute_end(VfxCallbackObject* o, VfxCmd8 c, VfxEmitter* e, VfxComputeInfo& i) override { cb(2, o, c, e, i); }
    void callback_compute_bind(VfxCallbackObject* o, VfxCmd8 c, VfxEmitter* e, VfxComputeInfo& i) override { cb(3, o, c, e, i); }
    void callback_compute_post(VfxCallbackObject* o, VfxCmd8 c, VfxEmitter* e, VfxComputeInfo& i) override { cb(4, o, c, e, i); }
    void emitter_module_380(const void* m, VfxCmd8 c, VfxComputeInfo& i) override { push({5, rel(m), c}, &i); }
    void renderer_compute_3a0(VfxRenderer* r, VfxCmd8 c, VfxComputeInfo& i) override { push({6, rel(r), c}, &i); }
    void renderer_compute_4f8(VfxRenderer* r, VfxCmd8 c, VfxComputeInfo& i) override { push({7, rel(r), c}, &i); }
    void nvn_dispatch_compute(VfxCmd8 cmd, int32_t x, int32_t y, int32_t z) override {
        g_ev.push_back({9, cmd, (uint32_t)x, (uint32_t)y, (uint32_t)z});
    }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0;
    Hooks hooks;
    Bind bind;
    std::vector<uint8_t> after(SIZE);
    for (uint32_t c = 0; c < n; c++) {
        rd(D, SIZE);
        int64_t a[4];
        rd(a, sizeof a);
        g_want.resize(rd32());
        for (auto& e : g_want) { e.resize(rd32()); rd(e.data(), 8 * e.size()); }
        rd(after.data(), SIZE);
        g_ev.clear();
        const VfxComputeView vc = *reinterpret_cast<const VfxComputeView*>(D + 0x5100);
        vfx_compute_pass(reinterpret_cast<VfxSystem*>(D), DATA + 0x5000, (int32_t)a[0], (int32_t)a[1], (uint64_t)a[2], vc,
                         (int32_t)a[3], hooks, bind);
        const bool eb = g_ev != g_want, mb = std::memcmp(D, after.data(), SIZE) != 0;
        if (eb || mb) {
            bad++;
            if (shown++ < 6) {
                std::printf("case %u:%s%s (port %zu events, engine %zu)\n", c, eb ? " events" : "", mb ? " memory" : "",
                            g_ev.size(), g_want.size());
                for (size_t i = 0; i < g_ev.size() || i < g_want.size(); i++) {
                    const bool same = i < g_ev.size() && i < g_want.size() && g_ev[i] == g_want[i];
                    if (same) continue;
                    for (int s = 0; s < 2; s++) {
                        const auto& v = s ? g_want : g_ev;
                        std::printf("  %s %zu:", s ? "engine" : "port", i);
                        if (i < v.size())
                            for (size_t j = 0; j < v[i].size() && j < 8; j++) std::printf(" %llx", (unsigned long long)v[i][j]);
                        std::printf("\n");
                    }
                    break;
                }
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
