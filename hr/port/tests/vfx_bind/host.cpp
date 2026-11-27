// Runs hr/port/vfx's bind helpers (gfx_bind.cpp, gsys_blend.cpp, agl_bind.cpp, vertex_bind.cpp, with
// emitter_buffers.cpp's vfx_emitter_ubo_write under the ring buffer binds) and hr/port/draw/nvn_types.h's stage
// converters on the cases emu.py wrote and compares them with the engine: the result and the NVN call log bitwise
// (every hook writes the entry the engine's proc stub wrote: the NVN command buffer [cmd+0xd0] / the device
// [[cmd+8]], then the arguments in the NVN order, 32-bit ones as words, floats as their bits). The data region is
// mapped at emu.py's address, so the guest objects in it are the port's structs as they are.
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/vfx_bind/host.cpp
//        hr/port/vfx/{gfx_bind,gsys_blend,agl_bind,vertex_bind,emitter_buffers}.cpp -o <scratch>/vb_host
// Run: <scratch>/vb_host <cases.bin>
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/draw/nvn_types.h"
#include "port/render/cull_cpu_shapes.h"
#include "port/vfx/agl_bind.h"
#include "port/vfx/bind_hooks.h"
#include "port/vfx/emitter_buffers.h"
#include "port/vfx/gfx_bind.h"
#include "port/vfx/gsys_blend.h"
#include "port/vfx/vertex_bind.h"

using namespace hr::port::vfx;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x40000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
template <class T> T* P(uint64_t a) { return reinterpret_cast<T*>(a); }
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint32_t F(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

// emu.py's NVN table order (log id 0x700 + index)
enum Nvn : uint32_t {
    kBindProgram = 0x700, kBindUniformBuffer, kBindStorageBuffer, kBindBlendState, kBindChannelMaskState,
    kBindColorState, kSetBlendColor, kBindDepthStencilState, kSetStencilValueMask, kSetStencilMask, kSetStencilRef,
    kSetDepthBounds, kBindPolygonState, kSetPolygonOffsetClamp, kBindMultisampleState, kSetSampleMask,
    kSetDepthClamp, kSetRasterizerDiscard, kSetConservativeRasterEnable, kGetTextureHandle, kBindTexture,
    kBindVertexAttribState, kBindVertexStreamState, kBindVertexBuffer, kBufferMap, kBufferFlushMappedRange,
};

struct Log {
    std::vector<uint8_t> bytes;
    void put32(uint32_t v) { bytes.insert(bytes.end(), (uint8_t*)&v, (uint8_t*)&v + 4); }
    void put64(uint64_t v) { bytes.insert(bytes.end(), (uint8_t*)&v, (uint8_t*)&v + 8); }
    void entry(uint32_t id, std::initializer_list<uint64_t> vals) {
        put32(id);
        put32((uint32_t)vals.size());
        for (uint64_t v : vals) put64(v);
    }
};

[[noreturn]] void unexpected(const char* what) {
    std::fprintf(stderr, "unexpected hook %s\n", what);
    std::abort();
}

struct Hooks;
Hooks* g_hooks;

struct Hooks final : VfxBindHooks {
    Log log;
    std::vector<uint64_t> rets;
    size_t next = 0;
    bool short_script = false;
    uint64_t gsys = 0;
    uint64_t ret() {
        if (next >= rets.size()) {
            short_script = true;
            return 0;
        }
        return rets[next++];
    }
    static uint64_t nvn(VfxCmd8 cmd) { return *P<uint64_t>(cmd + 0xd0); }

    void nvn_bind_program(VfxCmd8 cmd, const void* program, uint32_t bits) override {
        log.entry(kBindProgram, {nvn(cmd), A(program), bits});
        ret();
    }
    void nvn_bind_uniform_buffer(VfxCmd8 cmd, uint32_t stage, int32_t slot, uint64_t address, uint64_t size) override {
        log.entry(kBindUniformBuffer, {nvn(cmd), stage, (uint32_t)slot, address, size});
        ret();
    }
    void nvn_bind_storage_buffer(VfxCmd8 cmd, uint32_t stage, int32_t slot, uint64_t address, uint64_t size) override {
        log.entry(kBindStorageBuffer, {nvn(cmd), stage, (uint32_t)slot, address, size});
        ret();
    }
    void nvn_bind_blend_state(VfxCmd8 cmd, const void* s) override {
        log.entry(kBindBlendState, {nvn(cmd), A(s)});
        ret();
    }
    void nvn_bind_channel_mask_state(VfxCmd8 cmd, const void* s) override {
        log.entry(kBindChannelMaskState, {nvn(cmd), A(s)});
        ret();
    }
    void nvn_bind_color_state(VfxCmd8 cmd, const void* s) override {
        log.entry(kBindColorState, {nvn(cmd), A(s)});
        ret();
    }
    void nvn_set_blend_color(VfxCmd8 cmd, const float* rgba) override {
        log.entry(kSetBlendColor, {nvn(cmd), A(rgba)});
        ret();
    }
    void nvn_bind_depth_stencil_state(VfxCmd8 cmd, const void* s) override {
        log.entry(kBindDepthStencilState, {nvn(cmd), A(s)});
        ret();
    }
    void nvn_set_stencil_value_mask(VfxCmd8 cmd, int32_t face, uint32_t mask) override {
        log.entry(kSetStencilValueMask, {nvn(cmd), (uint32_t)face, mask});
        ret();
    }
    void nvn_set_stencil_mask(VfxCmd8 cmd, int32_t face, uint32_t mask) override {
        log.entry(kSetStencilMask, {nvn(cmd), (uint32_t)face, mask});
        ret();
    }
    void nvn_set_stencil_ref(VfxCmd8 cmd, int32_t face, uint32_t ref) override {
        log.entry(kSetStencilRef, {nvn(cmd), (uint32_t)face, ref});
        ret();
    }
    void nvn_set_depth_bounds(VfxCmd8 cmd, bool enable, float n, float f) override {
        log.entry(kSetDepthBounds, {nvn(cmd), (uint32_t)enable, F(n), F(f)});
        ret();
    }
    void nvn_bind_polygon_state(VfxCmd8 cmd, const void* s) override {
        log.entry(kBindPolygonState, {nvn(cmd), A(s)});
        ret();
    }
    void nvn_set_polygon_offset_clamp(VfxCmd8 cmd, float factor, float units, float clamp) override {
        log.entry(kSetPolygonOffsetClamp, {nvn(cmd), F(factor), F(units), F(clamp)});
        ret();
    }
    void nvn_bind_multisample_state(VfxCmd8 cmd, const void* s) override {
        log.entry(kBindMultisampleState, {nvn(cmd), A(s)});
        ret();
    }
    void nvn_set_sample_mask(VfxCmd8 cmd, uint32_t mask) override {
        log.entry(kSetSampleMask, {nvn(cmd), mask});
        ret();
    }
    void nvn_set_depth_clamp(VfxCmd8 cmd, bool on) override {
        log.entry(kSetDepthClamp, {nvn(cmd), (uint32_t)on});
        ret();
    }
    void nvn_set_rasterizer_discard(VfxCmd8 cmd, bool on) override {
        log.entry(kSetRasterizerDiscard, {nvn(cmd), (uint32_t)on});
        ret();
    }
    void nvn_set_conservative_raster_enable(VfxCmd8 cmd, bool on) override {
        log.entry(kSetConservativeRasterEnable, {nvn(cmd), (uint32_t)on});
        ret();
    }
    uint64_t nvn_get_texture_handle(VfxCmd8 cmd, uint32_t texture, uint32_t sampler) override {
        log.entry(kGetTextureHandle, {**P<uint64_t*>(cmd + 8), texture, sampler});
        return ret();
    }
    void nvn_bind_texture(VfxCmd8 cmd, uint32_t stage, int32_t slot, uint64_t handle) override {
        log.entry(kBindTexture, {nvn(cmd), stage, (uint32_t)slot, handle});
        ret();
    }
    void nvn_bind_vertex_attrib_state(VfxCmd8 cmd, int32_t count, const void* attribs) override {
        log.entry(kBindVertexAttribState, {nvn(cmd), (uint32_t)count, A(attribs)});
        ret();
    }
    void nvn_bind_vertex_stream_state(VfxCmd8 cmd, int32_t count, const void* streams) override {
        log.entry(kBindVertexStreamState, {nvn(cmd), (uint32_t)count, A(streams)});
        ret();
    }
    void nvn_bind_vertex_buffer(VfxCmd8 cmd, int32_t index, uint64_t address, uint64_t size) override {
        log.entry(kBindVertexBuffer, {nvn(cmd), (uint32_t)index, address, size});
        ret();
    }
    void module_358(VfxModule*, VfxCmd8, VfxRenderer*, const VfxGfxShader*, VfxRenderInfo&) override {
        unexpected("module_358");
    }
    void callback_program_bind(VfxCallbackObject*, VfxCmd8, VfxRenderer*, const VfxGfxShader*,
                               VfxRenderInfo&) override {
        unexpected("callback_program_bind");
    }
    void callback_program_bind_args(VfxCallbackObject*, VfxCmd8, VfxRenderer*, const VfxGfxShader*,
                                    VfxCallbackDrawArgs&) override {
        unexpected("callback_program_bind_args");
    }
    void texture_bind_callback(uint64_t, VfxCmd8, GfxStage, int32_t, uint64_t, uint64_t,
                               VfxTextureBindArgs&) override {
        unexpected("texture_bind_callback");
    }
    void primitive_bind_vertex_buffer(VfxPrimitive*, VfxCmd8, uint32_t, VfxMeshInfo&) override {
        unexpected("primitive_bind_vertex_buffer");
    }
    void resource_bind(VfxRendererResource*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) override {
        unexpected("resource_bind");
    }
    const VfxBlendStateObject* gsys_blend_state(uint64_t offset) override {
        if (!gsys) unexpected("gsys_blend_state");
        return P<VfxBlendStateObject>(gsys + offset);
    }
};

}  // namespace

namespace hr::port::render {
uint8_t* nvn_buffer_map(uint64_t nvn_buffer) {
    g_hooks->log.entry(kBufferMap, {nvn_buffer});
    return P<uint8_t>(g_hooks->ret());
}
void nvn_buffer_flush_mapped_range(uint64_t nvn_buffer, uint64_t offset, uint64_t size) {
    g_hooks->log.entry(kBufferFlushMappedRange, {nvn_buffer, offset, size});
    g_hooks->ret();
}
}  // namespace hr::port::render

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
        g_data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t nk, n;
    if (!f || !rd(f, nk) || !rd(f, n) || nk > 16) return 2;
    const char* names[16] = {"flush", "ring_uniform", "ring_storage", "emitter_uniform", "polygon", "program",
                             "storage", "blend", "gsys_override", "texture", "map", "depth", "vertex_buffer",
                             "vertex_state", "stage", "stage_bits"};
    int bad[16] = {}, logged[16] = {};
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
            uint64_t p[8];
            uint32_t nret, loglen;
            uint64_t want_res;
            if (std::fread(p, 8, 8, f) != 8 || !rd(f, nret)) return 3;
            Hooks h;
            g_hooks = &h;
            h.rets.resize(nret);
            if (nret && std::fread(h.rets.data(), 8, nret, f) != nret) return 3;
            if (!rd(f, want_res) || !rd(f, loglen)) return 3;
            std::vector<uint8_t> want_log(loglen);
            if (loglen && std::fread(want_log.data(), 1, loglen, f) != loglen) return 3;

            uint64_t res = 0;
            const VfxCmd8 cmd = p[1];
            switch (kind) {
            case 0: vfx_ring_buffer_flush(P<VfxRingBuffer>(p[0])); break;
            case 1:
                vfx_ring_buffer_bind_uniform(P<VfxRingBuffer>(p[0]), cmd, (int32_t)p[2], (GfxStage)p[3],
                                             (int32_t)p[4], h);
                break;
            case 2:
                vfx_ring_buffer_bind_storage(P<VfxRingBuffer>(p[0]), cmd, (int32_t)p[2], (GfxStage)p[3],
                                             (int32_t)p[4], h);
                break;
            case 3:
                vfx_emitter_buffer_bind_uniform(P<VfxEmitterBuffer>(p[0]), cmd, (int32_t)p[2], (GfxStage)p[3],
                                                (int32_t)p[4], h);
                break;
            case 4: gfx_bind_polygon_state(p[0], P<VfxRasterStateObject>(p[1]), h); break;
            case 5: gfx_bind_program(p[0], P<VfxGfxShader>(p[1]), (uint32_t)p[2], h); break;
            case 6:
                gfx_bind_storage(p[0], (int32_t)p[1], (GfxStage)p[2], *P<VfxBufferRange>(p[3]), p[4], h);
                break;
            case 7: gfx_bind_blend_state(p[0], P<VfxBlendStateObject>(p[1]), h); break;
            case 8:
                h.gsys = p[3];
                vfx_gsys_blend_override(P<VfxRenderer>(p[0]), p[1], *P<VfxCallbackDrawArgs>(p[2]), h);
                break;
            case 9:
                draw_texture_handle(p[0], (int32_t)p[1], (GfxStage)p[2], P<uint64_t>(p[3]), P<uint64_t>(p[4]), h);
                break;
            case 10: res = A(vbuf_dynamic_map(P<VfxRingBuffer>(p[0]), (int32_t)p[1])); break;
            case 11: gfx_bind_depth_state(p[0], P<VfxDepthStateObject>(p[1]), h); break;
            case 12: gfx_bind_vertex_buffer(p[0], (int32_t)p[1], *P<VfxBufferRange>(p[2]), p[3], h); break;
            case 13: gfx_bind_vertex_state(p[0], *P<VfxVertexState>(p[1]), h); break;
            case 14: res = hr::port::draw::nvn_shader_stage_from_g3d((uint32_t)p[0]); break;
            case 15: res = hr::port::draw::nvn_stage_bits_from_g3d((uint32_t)p[0]); break;
            }

            const bool ok = res == want_res && !h.short_script && h.next == h.rets.size() && h.log.bytes == want_log;
            if (!ok && bad[kind] < 4) {
                std::printf("%s %u: result engine %llx port %llx, log %zu / %u bytes%s, returns %zu / %u\n",
                            names[kind], i, (unsigned long long)want_res, (unsigned long long)res, h.log.bytes.size(),
                            loglen, h.log.bytes == want_log ? " (same)" : " (differs)", h.next, nret);
                size_t d = 0;
                while (d < want_log.size() && d < h.log.bytes.size() && want_log[d] == h.log.bytes[d]) ++d;
                if (h.log.bytes != want_log) {
                    std::printf("  first log difference at byte %zu:", d);
                    for (size_t e = d & ~(size_t)3; e < d + 16 && e < want_log.size() && e < h.log.bytes.size(); ++e)
                        std::printf(" %02x/%02x", want_log[e], h.log.bytes[e]);
                    std::printf("\n");
                }
            }
            bad[kind] += !ok;
            logged[kind] += loglen != 0;
        }
    }
    int total = 0;
    for (uint32_t kind = 0; kind < nk; kind++) {
        std::printf("%-16s %u cases, %d differ (cases with NVN calls %d)\n", names[kind], n, bad[kind], logged[kind]);
        total += bad[kind];
    }
    return total ? 1 : 0;
}
