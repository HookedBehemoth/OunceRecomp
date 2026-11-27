// Runs hr/port/vfx's draw-list build / sort / gate ports (draw_method.cpp, gsys_callback.cpp, system_callbacks.cpp) on
// the cases emu.py wrote and compares them with the engine: the result, the hook log (every hook writes the entry the
// engine's stub at the same call wrote: the same values and the same stack blocks) and the data region after the call.
// The data region is mapped at emu.py's address, so the guest objects in it are the port's structs as they are. Every
// byte compares bitwise, the list keys (kind 1) too: NaN sign and payload included.
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/vfx_draw_list/host.cpp
//        hr/port/vfx/draw_method.cpp hr/port/vfx/gsys_callback.cpp hr/port/vfx/system_callbacks.cpp
//        hr/port/vfx/eset_draw.cpp hr/port/vfx/emitter_draw.cpp hr/port/vfx/renderer_module.cpp
//        hr/port/vfx/particle_renderer.cpp hr/port/vfx/mesh.cpp hr/port/vfx/renderer_setup.cpp
//        hr/port/vfx/{agl_bind,emitter_buffers,gfx_bind,gsys_blend,renderer_bind,renderer_state,vertex_bind,
//        view_block_upload}.cpp (phase 2; the bind hooks abort: vfx_bind_stubs.h) -o <scratch>/vdl_host
// Run: <scratch>/vdl_host <cases.bin>
#include <sys/mman.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../vfx_bind_stubs.h"
#include "port/vfx/draw_method.h"
#include "port/vfx/gsys_callback.h"
#include "port/vfx/system_callbacks.h"

using namespace hr::port::vfx;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x200000, kStubs = 0x30000000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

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

std::vector<uint8_t> cb_block(const VfxCameraBlock& cb) {
    std::vector<uint8_t> b(0xf8);
    std::memcpy(b.data(), &cb, 0xf8);
    // CB+0xac is never stored by the engine (by_method 0x8027bfe0 sp+0xbc, scene_method 0x8027c330 sp+0xcc): masked
    std::memset(b.data() + 0xac, 0, 4);
    return b;
}

[[noreturn]] void unexpected(const char* what) {
    std::fprintf(stderr, "unexpected hook %s\n", what);
    std::abort();
}

struct Hooks final : VfxBindHooksUnexpected {
    Log log;
    std::vector<uint64_t> rets;
    size_t next = 0;
    bool short_script = false;
    uint64_t ret() {
        if (next >= rets.size()) {
            short_script = true;
            return 0;
        }
        return rets[next++];
    }
    static uint32_t slot_id(uint32_t slot) { return slot / 8; }

    int32_t core_number() override {
        log.entry(0x500, {});
        const uint64_t t = ret();
        if (t != 0) return (int32_t)((uint32_t)t - 1);
        log.entry(0x501, {});
        return (int32_t)ret();
    }
    uint64_t system_tick() override {
        log.entry(0x502, {});
        return ret();
    }
    void sysbind_system(VfxCameraBlock& cb) override {
        auto b = cb_block(cb);
        log.entry(0x503, {}, b.data(), 0xf8);
        ret();
    }
    void system_bind_other(uint64_t function, VfxSystem* sys, VfxCameraBlock& cb) override {
        auto b = cb_block(cb);
        log.entry((uint32_t)((function - kStubs) / 16), {A(sys)}, b.data(), 0xf8);
        ret();
    }
    void set_geometry_processing_mode_off(void* cmd) override {
        log.entry(0x505, {A(cmd), 0});
        ret();
    }
    void view_param_build(VfxViewParam& block, int32_t width, int32_t height, const float view_columns[4][4],
                          const float projection_columns[4][4], float near_84, float far_88) override {
        std::vector<uint8_t> b(0x80 + 8 + 0x208);
        std::memcpy(b.data(), view_columns, 0x40);
        std::memcpy(b.data() + 0x40, projection_columns, 0x40);
        std::memcpy(b.data() + 0x80, &near_84, 4);
        std::memcpy(b.data() + 0x84, &far_88, 4);
        std::memcpy(b.data() + 0x88, &block, 0x208);
        log.entry(0x506, {(uint32_t)width, (uint32_t)height}, b.data(), (uint32_t)b.size());
        ret();
    }
    void view_param_finish(VfxViewParam& block, float s0, float s1) override {
        uint32_t a, c;
        std::memcpy(&a, &s0, 4);
        std::memcpy(&c, &s1, 4);
        log.entry(0x507, {a, c}, &block, 0x208);
        ret();
    }
    void draw_list_emplace(VfxDrawEntryVector& v) override {
        if (v.end >= v.capacity) unexpected("emplace growth");
        *v.end = VfxDrawEntry{};
        ++v.end;
    }
    float draw_list_key(uint64_t function, VfxEmitterSet* eset, const VfxDrawKeyArgs& args) override {
        log.entry((uint32_t)((function - kStubs) / 16), {A(eset)}, &args, 24);
        const uint32_t bits = (uint32_t)ret();
        float f;
        std::memcpy(&f, &bits, 4);
        return f;
    }
    void draw_list_sort(VfxDrawEntry* begin, VfxDrawEntry* end, uint64_t depth) override {
        log.entry(0x300, {A(begin), A(end), depth, 1});
        ret();
    }
    bool callback_eset_check(VfxCallbackObject* o, VfxEmitterSet* e, VfxEsetInfo& ei) override {
        log.entry(slot_id(0xf8), {A(o), A(e), A(&ei)});
        return ret() & 1;
    }
    bool callback_emitter_check(VfxCallbackObject* o, VfxEmitter* em, VfxEmitterInfo& emi) override {
        log.entry(slot_id(0x100), {A(o), A(em), A(&emi)});
        return ret() & 1;
    }
    void callback_renderer_prepare(VfxCallbackObject* o, VfxRenderer* r, VfxRenderInfo& ri) override {
        log.entry(slot_id(0x108), {A(o), A(r), A(&ri)});
        ret();
    }
    bool callback_renderer_check(VfxCallbackObject* o, VfxRenderer* r, VfxRenderInfo& ri) override {
        log.entry(slot_id(0x110), {A(o), A(r), A(&ri)});
        return ret() & 1;
    }
    bool callback_renderer_check_cmd(VfxCallbackObject* o, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri) override {
        log.entry(slot_id(0x118), {A(o), cmd, A(r), A(&ri)});
        return ret() & 1;
    }
    void callback_renderer_bind(VfxCallbackObject* o, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri) override {
        log.entry(slot_id(0x130), {A(o), cmd, A(r), A(&ri)});
        ret();
    }
    void callback_renderer_bind_pass(VfxCallbackObject* o, VfxCmd8 cmd, VfxRenderer* r, int32_t pass, uint64_t mask,
                                     VfxCallbackDrawArgs& args) override {
        log.entry(slot_id(0x138), {A(o), cmd, A(r), (uint32_t)pass, mask}, &args, 0x8c);
        ret();
    }
    void callback_pass_bind(VfxCallbackObject* o, VfxCmd8 cmd, VfxRenderer* r, int32_t pass, uint64_t bit,
                            VfxCallbackDrawArgs& args) override {
        log.entry(slot_id(0x140), {A(o), cmd, A(r), (uint32_t)pass, bit}, &args, 0x8c);
        ret();
    }
    void callback_renderer_post(VfxCallbackObject* o, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri) override {
        log.entry(slot_id(0x148), {A(o), cmd, A(r), A(&ri)});
        ret();
    }
    void callback_notify(VfxCallbackObject* o, uint32_t slot, VfxCmd8 cmd, void* a, void* info) override {
        log.entry(slot_id(slot), {A(o), cmd, A(a), A(info)});
        ret();
    }
    bool gsys_eset_cull(VfxCallbackObject* o, VfxEmitterSet* e, VfxEsetInfo& ei) override {
        log.entry(0x101f, {A(o), A(e), A(&ei)});
        return ret() & 1;
    }
    void gsys_renderer_prepare(VfxCallbackObject* o, VfxRenderer* r, VfxRenderInfo& ri) override {
        log.entry(0x1021, {A(o), A(r), A(&ri)});
        ret();
    }
    void gsys_renderer_bind(VfxCallbackObject* o, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri) override {
        log.entry(0x1026, {A(o), cmd, A(r), A(&ri)});
        ret();
    }
    void pass_draw_callback(uint64_t function, VfxCmd8 cmd, VfxPassDrawArgs& args) override {
        log.entry((uint32_t)((function - kStubs) / 16), {cmd, A(&args)});
        ret();
    }
    bool resource_ready(VfxRendererResource*) override { unexpected("resource_ready"); }
    uint32_t resource_type(VfxRendererResource* res) override {
        log.entry(0x66, {A(res)});
        return (uint32_t)ret();
    }
    void resource_bind(VfxRendererResource*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) override { unexpected("bind"); }
    void module_340(VfxModule*, VfxRenderer*, VfxRenderInfo&) override { unexpected("module"); }
    bool module_348(VfxModule*, VfxRenderer*, VfxRenderInfo&) override { unexpected("module"); }
    bool module_350(VfxModule*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) override { unexpected("module"); }
    void module_360(VfxModule*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) override { unexpected("module"); }
    void module_368(VfxModule*, VfxCmd8, VfxRenderer*, VfxRenderInfo&) override { unexpected("module"); }
    VfxPrimitive* module_370(VfxModule*, VfxRenderInfo&) override { unexpected("module"); }
    int32_t module_378(VfxModule*, int32_t, VfxRenderInfo&) override { unexpected("module"); }
    void renderer_draw(VfxRenderer*, VfxCmd8, VfxRenderInfo&) override { unexpected("renderer_draw"); }
    void primitive_draw(VfxPrimitive*, VfxCmd8, int32_t, int32_t, VfxMeshInfo&) override { unexpected("prim"); }
    void particle_sort_runs(VfxRenderer*, VfxSortRuns&, int32_t*, VfxRenderInfo&) override { unexpected("sort"); }
    void draw_arrays_instanced(VfxCmd8, int32_t, int32_t, int32_t, int32_t, int32_t) override { unexpected("draw"); }
    void draw_elements_instanced(VfxCmd8, int32_t, int32_t, const void*, uint32_t, int32_t, int32_t,
                                 int32_t) override {
        unexpected("draw");
    }
    void water_pre_draw(uint64_t, VfxGfxContext*, const VfxViewSet*, VfxDrawView*, uint32_t, VfxPassContext*) override {
        unexpected("pass_water");
    }
    void colour_write_mask(VfxCmd8, uint32_t) override { unexpected("pass_water"); }
    // vfx_gsys_blend_override's NVN calls (emu.py's ids 0x710..0x713: the NVN cmd [cmd+0xd0], the pointer)
    uint64_t gsys = 0;
    static uint64_t nvn(VfxCmd8 cmd) { return *P<uint64_t>(cmd + 0xd0); }
    void nvn_bind_blend_state(VfxCmd8 cmd, const void* s) override {
        log.entry(0x710, {nvn(cmd), A(s)});
        ret();
    }
    void nvn_bind_channel_mask_state(VfxCmd8 cmd, const void* s) override {
        log.entry(0x711, {nvn(cmd), A(s)});
        ret();
    }
    void nvn_bind_color_state(VfxCmd8 cmd, const void* s) override {
        log.entry(0x712, {nvn(cmd), A(s)});
        ret();
    }
    void nvn_set_blend_color(VfxCmd8 cmd, const float* rgba) override {
        log.entry(0x713, {nvn(cmd), A(rgba)});
        ret();
    }
    const VfxBlendStateObject* gsys_blend_state(uint64_t offset) override {
        if (!gsys) unexpected("gsys_blend_state");
        return P<VfxBlendStateObject>(gsys + offset);
    }
};

// bitwise, NaN sign and payload included
bool float_equal(const uint8_t* a, const uint8_t* b) { return std::memcmp(a, b, 4) == 0; }

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
        g_data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t nk, n;
    if (!f || !rd(f, nk) || !rd(f, n)) return 2;
    const char* names[8] = {"has_emitters", "list_build", "list_sort", "gsys_check", "pass_draw", "walkers",
                            "by_method", "scene_method"};
    int bad[8] = {}, results[8] = {}, logged[8] = {};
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
            uint64_t p[10];
            uint32_t nret, loglen, memlen;
            uint64_t want_res;
            if (std::fread(p, 8, 10, f) != 10 || !rd(f, nret)) return 3;
            Hooks h;
            h.rets.resize(nret);
            if (nret && std::fread(h.rets.data(), 8, nret, f) != nret) return 3;
            if (!rd(f, want_res) || !rd(f, loglen)) return 3;
            std::vector<uint8_t> want_log(loglen);
            if (loglen && std::fread(want_log.data(), 1, loglen, f) != loglen) return 3;
            if (!rd(f, memlen)) return 3;
            std::vector<uint8_t> want_mem(memlen);
            if (memlen && std::fread(want_mem.data(), 1, memlen, f) != memlen) return 3;

            uint64_t res = 0;
            VfxSystem* sys = nullptr;
            switch (kind) {
            case 0:
                res = vfx_group_has_emitters(P<VfxSystem>(p[0]), (int32_t)p[1], p[2]);
                break;
            case 1:
                vfx_draw_list_build(P<VfxSystem>(p[0]), (int32_t)p[1], p[2], p[3], *P<VfxDrawContext>(p[4]),
                                    (int32_t)p[5], h);
                break;
            case 2:
                vfx_draw_list_sort(P<VfxSystem>(p[0]), (int32_t)p[1], h);
                break;
            case 3:
                res = gsys_renderer_draw_check(P<VfxRenderer>(p[1]), *P<VfxRenderInfo>(p[2]), h);
                break;
            case 4:
                vfx_pass_draw_callbacks(P<VfxSystem>(p[0]), p[1], *P<VfxPassDrawArgs>(p[2]), h);
                break;
            case 5: {
                sys = P<VfxSystem>(p[1]);
                VfxRenderer* r = P<VfxRenderer>(p[2]);
                VfxRenderInfo& ri = *P<VfxRenderInfo>(p[3]);
                const VfxCmd8 cmd = p[4];
                h.gsys = p[7];                                     // [g_84e41668]
                void* obj = P<void>(p[5]);
                void* info = P<void>(p[6]);
                switch (p[0]) {
                case 0: res = vfx_callback_eset_check(sys, (VfxEmitterSet*)obj, *(VfxEsetInfo*)info, h); break;
                case 1: res = vfx_callback_emitter_check(sys, (VfxEmitter*)obj, *(VfxEmitterInfo*)info, h); break;
                case 2: vfx_callback_renderer_prepare(sys, r, ri, h); break;
                case 3: res = vfx_callback_renderer_check(sys, r, ri, h); break;
                case 4: res = vfx_callback_renderer_check_cmd(sys, cmd, r, ri, h); break;
                case 5: vfx_callback_renderer_bind(sys, cmd, r, ri, h); break;
                case 6: vfx_callback_renderer_post(sys, cmd, r, ri, h); break;
                case 7: vfx_callback_eset_begin(sys, cmd, (VfxEmitterSet*)obj, *(VfxEsetInfo*)info, h); break;
                case 8: vfx_callback_eset_end(sys, cmd, (VfxEmitterSet*)obj, *(VfxEsetInfo*)info, h); break;
                case 9: vfx_callback_emitter_begin(sys, cmd, (VfxEmitter*)obj, *(VfxEmitterInfo*)info, h); break;
                case 10: vfx_callback_emitter_end(sys, cmd, (VfxEmitter*)obj, *(VfxEmitterInfo*)info, h); break;
                case 11: vfx_callback_pass_bind(sys, cmd, r, ri, h); break;
                }
                break;
            }
            case 6:
                vfx_draw_by_method(*P<VfxFogSet>(p[0]), P<VfxGfxContext>(p[1]), (uint32_t)p[2], (uint32_t)p[3],
                                   *P<VfxDrawView>(p[4]), *P<VfxViewSet>(p[5]), (uint32_t)p[6], (uint32_t)p[7],
                                   *P<VfxManager>(p[8]), h);
                break;
            case 7:
                vfx_draw_scene_method(*P<VfxDrawView>(p[0]), P<VfxGfxContext>(p[1]), *P<VfxViewSet>(p[2]),
                                      (uint32_t)p[3], (uint32_t)p[4], P<VfxPassContext>(p[5]), (uint32_t)p[6],
                                      P<VfxManager>(p[7]), P<VfxManager>(p[7]), h);
                break;
            }

            bool ok = res == want_res && !h.short_script && h.next == h.rets.size();
            if (h.log.bytes != want_log) ok = false;
            // the data region; kind 1's list entries' keys bitwise (kept apart for the report)
            std::vector<uint8_t> key_word(memlen, 0);
            if (kind == 1) {
                const VfxSystem* s = P<VfxSystem>(p[0]);
                const VfxDrawEntryVector* v = s->draw_lists[(int32_t)p[5]].entries;
                for (const VfxDrawEntry* e = v->begin; e < v->end; ++e) {
                    const uint64_t off = A(&e->key) - kData;
                    if (off + 4 <= memlen) key_word[off] = 1;
                }
            }
            for (uint32_t off = 0; off < memlen;) {
                if (key_word[off]) {
                    if (!float_equal(want_mem.data() + off, g_data + off)) {
                        ok = false;
                        if (bad[kind] < 4) std::printf("%s %u: key at +0x%x\n", names[kind], i, off);
                    }
                    off += 4;
                    continue;
                }
                if (want_mem[off] != g_data[off]) {
                    if (bad[kind] < 4) {
                        std::printf("%s %u: data +0x%x engine %02x port %02x\n", names[kind], i, off, want_mem[off],
                                    g_data[off]);
                        if (kind == 1) {
                            const VfxDrawEntryVector* v = P<VfxSystem>(p[0])->draw_lists[(int32_t)p[5]].entries;
                            std::printf("  vector %llx: begin %llx end %llx\n", (unsigned long long)A(v),
                                        (unsigned long long)A(v->begin), (unsigned long long)A(v->end));
                        }
                    }
                    ok = false;
                    break;
                }
                ++off;
            }
            if (!ok && bad[kind] < 4)
                std::printf("%s %u (p0 %llu): result engine %llu port %llu, log %zu / %u bytes%s, returns %zu / %u\n",
                            names[kind], i, (unsigned long long)p[0], (unsigned long long)want_res,
                            (unsigned long long)res, h.log.bytes.size(), loglen,
                            h.log.bytes == want_log ? " (same)" : " (differs)", h.next, nret);
            if (!ok && bad[kind] < 2 && h.log.bytes != want_log) {
                size_t d = 0;
                while (d < want_log.size() && d < h.log.bytes.size() && want_log[d] == h.log.bytes[d]) ++d;
                std::printf("  first log difference at byte %zu:", d);
                for (size_t e = d & ~(size_t)3; e < d + 16 && e < want_log.size(); ++e)
                    std::printf(" %02x/%02x", want_log[e], h.log.bytes[e]);
                std::printf("\n");
            }
            bad[kind] += !ok;
            results[kind] += res != 0;
            logged[kind] += loglen != 0;
        }
    }
    int total = 0;
    for (uint32_t kind = 0; kind < nk; kind++) {
        std::printf("%-13s %u cases, %d differ (results true %d, cases with hook calls %d)\n", names[kind], n,
                    bad[kind], results[kind], logged[kind]);
        total += bad[kind];
    }
    return total ? 1 : 0;
}
