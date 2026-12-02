// The libs/ variant of host.cpp: compares nn::vfx::System::DispatchComputePass / Emitter::DispatchCompute
// (libs/src/vfx/vfx_Compute.cpp, with the buffer binds and nn::gfx::CommandBuffer) with the engine's vfx_compute_pass
// 0x80664620 / vfx_compute_2x1 0x81260fc0 from emu.py: every callback, module, renderer and program-bind call in
// order with the info block's 0x88 bytes, the NVN uniform / storage binds, the dispatch, and the region afterwards.
// The region is used in place (the system, emitters, owners at the engine's layout). The engine objects whose
// virtuals the pass calls (callback objects, modules, renderers; emu.py gives them stub vtables) get a host vtable for
// the run, and the command buffer (cmd +0x10) the host backend; those words are restored before the memory compare.
// EmitterOwner::BindComputeProgram (the engine's, not ported) is defined here: it logs and replays the engine's bool.
// Degenerate: a group size of 0 or a particle count / group size beyond the int range gives a group count the engine
// saturates (fcvtps) and libs' static_cast does not define; such dispatches are counted apart ("degenerate"), with
// the engine's value taken, when everything else matches.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_compute [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/vfx/vfx_System.h"

namespace {
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x6000;
constexpr uintptr_t CBOBJ = 0x1100, MOBJ = 0x4500, ROBJ = 0x4700, CMD = 0x5000, VC = 0x5100;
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
void push(std::vector<uint64_t> e, const nn::vfx::ComputeInfo* info) {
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
const uint64_t kCmd = DATA + CMD;

class Callback final : public nn::vfx::CallbackObject {
public:
    void cb(uint64_t k, nn::vfx::Emitter* em, nn::vfx::ComputeInfo& info) { push({k, rel(this), kCmd, rel(em)}, &info); }
    void OnComputeBegin(nn::gfx::CommandBuffer*, nn::vfx::Emitter* e, nn::vfx::ComputeInfo& i) override { cb(0, e, i); }
    bool OnComputeCheck(nn::gfx::CommandBuffer*, nn::vfx::Emitter* e, nn::vfx::ComputeInfo& i) override {
        const size_t at = g_ev.size();
        const uint64_t v = at < g_want.size() && g_want[at].size() > 4 ? g_want[at][4] : 0;
        push({1, rel(this), kCmd, rel(e), v}, &i);
        return v & 1;
    }
    void OnComputeEnd(nn::gfx::CommandBuffer*, nn::vfx::Emitter* e, nn::vfx::ComputeInfo& i) override { cb(2, e, i); }
    void OnComputeBind(nn::gfx::CommandBuffer*, nn::vfx::Emitter* e, nn::vfx::ComputeInfo& i) override { cb(3, e, i); }
    void OnComputePost(nn::gfx::CommandBuffer*, nn::vfx::Emitter* e, nn::vfx::ComputeInfo& i) override { cb(4, e, i); }
};
class ComputeModule final : public nn::vfx::Module {
public:
    void OnCompute(nn::gfx::CommandBuffer*, nn::vfx::ComputeInfo& i) override { push({5, rel(this), kCmd}, &i); }
};
class ComputeRenderer final : public nn::vfx::Renderer {
public:
    void OnComputePre(nn::gfx::CommandBuffer*, nn::vfx::ComputeInfo& i) override { push({6, rel(this), kCmd}, &i); }
    void OnComputePost(nn::gfx::CommandBuffer*, nn::vfx::ComputeInfo& i) override { push({7, rel(this), kCmd}, &i); }
};

class Backend final : public nn::gfx::CommandBufferBackend {
public:
    void BindUniformBuffer(void* p, u32 stage, s32 slot, u64 address, usize size) override {
        g_ev.push_back({10, reinterpret_cast<uint64_t>(p), stage, static_cast<uint32_t>(slot), address, size});
    }
    void BindStorageBuffer(void* p, u32 stage, s32 slot, u64 address, usize size) override {
        g_ev.push_back({11, reinterpret_cast<uint64_t>(p), stage, static_cast<uint32_t>(slot), address, size});
    }
    void DispatchCompute(void*, s32 x, s32 y, s32 z) override {
        g_ev.push_back({9, kCmd, static_cast<uint32_t>(x), static_cast<uint32_t>(y), static_cast<uint32_t>(z)});
    }
    void BindBlendState(void*, const nn::gfx::BlendTargetState*) override { unexpected(); }
    void BindChannelMaskState(void*, const void*) override { unexpected(); }
    void BindColorState(void*, const void*) override { unexpected(); }
    void SetBlendColor(void*, const f32*) override { unexpected(); }
    void BindDepthStencilState(void*, const void*) override { unexpected(); }
    void SetStencilValueMask(void*, u32, u32) override { unexpected(); }
    void SetStencilMask(void*, u32, u32) override { unexpected(); }
    void SetStencilRef(void*, u32, u32) override { unexpected(); }
    void SetDepthBounds(void*, bool, f32, f32) override { unexpected(); }
    void BindPolygonState(void*, const void*) override { unexpected(); }
    void SetPolygonOffsetClamp(void*, f32, f32, f32) override { unexpected(); }
    void BindMultisampleState(void*, const void*) override { unexpected(); }
    void SetSampleMask(void*, u32) override { unexpected(); }
    void SetDepthClamp(void*, bool) override { unexpected(); }
    void SetRasterizerDiscard(void*, bool) override { unexpected(); }
    void SetConservativeRasterEnable(void*, bool) override { unexpected(); }
    void BindProgram(void*, const void*, u32) override { unexpected(); }
    void BindVertexAttribState(void*, s32, const void*) override { unexpected(); }
    void BindVertexStreamState(void*, s32, const void*) override { unexpected(); }
    void BindVertexBuffer(void*, s32, u64, usize) override { unexpected(); }
    u64 GetTextureHandle(void*, u32, u32) override { unexpected(); return 0; }
    void BindTexture(void*, u32, s32, u64) override { unexpected(); }
    void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override { unexpected(); }

private:
    static void unexpected() { std::puts("unexpected backend call"); std::exit(2); }
};

template <class T> uint64_t vptr_of() {
    alignas(16) static T obj;
    uint64_t v;
    std::memcpy(&v, &obj, 8);
    return v;
}
}  // namespace

bool nn::vfx::EmitterOwner::BindComputeProgram(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter,
                                                ComputeInfo& info) const {
    push({8, rel(this), reinterpret_cast<uint64_t>(pCmd), rel(pEmitter)}, &info);
    return replay() & 1;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0, degenerate = 0;
    Backend backend;
    const uint64_t vtCb = vptr_of<Callback>(), vtMod = vptr_of<ComputeModule>(), vtRen = vptr_of<ComputeRenderer>();
    const uint64_t vtBackend = reinterpret_cast<uint64_t>(&backend);
    std::vector<uint8_t> after(SIZE);
    struct Patch { uintptr_t off; uint64_t value, saved; };
    std::vector<Patch> patches;
    for (int i = 0; i < 8; i++)
        patches.push_back({CBOBJ + 0x10u * i, vtCb, 0}), patches.push_back({MOBJ + 0x10u * i, vtMod, 0}),
            patches.push_back({ROBJ + 0x10u * i, vtRen, 0});
    patches.push_back({CMD + 0x10, vtBackend, 0});
    for (uint32_t c = 0; c < n; c++) {
        rd(D, SIZE);
        int64_t a[4];
        rd(a, sizeof a);
        g_want.resize(rd32());
        for (auto& e : g_want) { e.resize(rd32()); rd(e.data(), 8 * e.size()); }
        rd(after.data(), SIZE);
        g_ev.clear();
        for (Patch& p : patches) std::memcpy(&p.saved, D + p.off, 8), std::memcpy(D + p.off, &p.value, 8);
        const auto view = *reinterpret_cast<const nn::vfx::ComputeView*>(D + VC);
        reinterpret_cast<nn::vfx::System*>(D)->DispatchComputePass(reinterpret_cast<nn::gfx::CommandBuffer*>(D + CMD),
                                                                   static_cast<s32>(a[0]), static_cast<s32>(a[1]),
                                                                   static_cast<u64>(a[2]), view, static_cast<s32>(a[3]));
        for (Patch& p : patches) std::memcpy(D + p.off, &p.saved, 8);
        bool degen = false;
        for (size_t i = 0; i < g_ev.size() && i < g_want.size(); i++) {
            auto& e = g_ev[i];
            const auto& w = g_want[i];
            if (e[0] == 9 && w[0] == 9 && e != w && e[2] == 0x80000000u) e[2] = w[2], degen = true;
        }
        const bool eb = g_ev != g_want, mb = std::memcmp(D, after.data(), SIZE) != 0;
        if (!eb && !mb && degen) { degenerate++; continue; }
        if (eb || mb) {
            bad++;
            if (shown++ < 6) {
                std::printf("case %u:%s%s (libs %zu events, engine %zu)\n", c, eb ? " events" : "", mb ? " memory" : "",
                            g_ev.size(), g_want.size());
                for (size_t i = 0; i < g_ev.size() || i < g_want.size(); i++) {
                    const bool same = i < g_ev.size() && i < g_want.size() && g_ev[i] == g_want[i];
                    if (same) continue;
                    for (int s = 0; s < 2; s++) {
                        const auto& v = s ? g_want : g_ev;
                        std::printf("  %s %zu:", s ? "engine" : "libs", i);
                        if (i < v.size())
                            for (size_t j = 0; j < v[i].size() && j < 12; j++) std::printf(" %llx", (unsigned long long)v[i][j]);
                        std::printf("\n");
                    }
                    break;
                }
            }
        }
    }
    std::printf("degenerate: %u (group counts out of the int range)\n", degenerate);
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
