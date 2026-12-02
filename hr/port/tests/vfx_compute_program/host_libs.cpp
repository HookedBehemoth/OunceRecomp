// libs' nn::vfx::EmitterOwner::BindComputeProgram (vfx_ComputeProgram.cpp) against the engine's
// vfx_compute_program_bind 0x81269c40 from emu.py. Compared exactly: the result, every bind and callback in order, and
// the whole region afterwards (the view block's copy, the ring buffer's cursor, the info's bind cache).
// Not compared: the buffer's map and flush calls (the vfx_bind test has them).
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_compute_program [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/vfx/vfx_System.h"

namespace {
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x4000, INFO = 0x200, CMD = 0x1a00, OBJ = 0x1b00, MEM = 0x2000;
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
std::vector<std::vector<uint64_t>> g_ev, g_want;
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }

class Callback final : public nn::vfx::CallbackObject {
public:
    void OnComputeProgram(nn::gfx::CommandBuffer* c, nn::vfx::Emitter* e, const nn::gfx::Shader* s,
                          nn::vfx::ComputeInfo& i) override {
        g_ev.push_back({4, A(this), A(c), A(e), A(s), A(&i)});
    }
};
class Backend final : public nn::gfx::CommandBufferBackend {
public:
    void BindProgram(void* c, const void* p, u32 stages) override { g_ev.push_back({0, A(c), A(p), stages}); }
    void BindUniformBuffer(void* c, u32 stage, s32 slot, u64 address, usize size) override {
        g_ev.push_back({1, A(c), stage, static_cast<uint32_t>(slot), address, size});
    }
    u64 GetTextureHandle(void* device, u32 texture, u32 sampler) override {
        uint64_t first;
        std::memcpy(&first, device, 8);   // the engine passes the device object's first pointer
        g_ev.push_back({2, first, texture, sampler});
        return 0x123456789a0ull + g_ev.size();
    }
    void BindTexture(void* c, u32 stage, s32 slot, u64 handle) override {
        g_ev.push_back({3, A(c), stage, static_cast<uint32_t>(slot), handle});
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
    void BindVertexAttribState(void*, s32, const void*) override { unexpected(); }
    void BindVertexStreamState(void*, s32, const void*) override { unexpected(); }
    void BindVertexBuffer(void*, s32, u64, usize) override { unexpected(); }
    void BindStorageBuffer(void*, u32, s32, u64, usize) override { unexpected(); }
    void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override { unexpected(); }

private:
    static void unexpected() { std::puts("unexpected backend call"); std::exit(2); }
};
}  // namespace

void* nn::gfx::detail::MapBufferHandle(void*) { return D + MEM; }
void nn::gfx::detail::FlushBufferHandle(void*, isize, usize) {}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0;
    Backend backend;
    Callback callback;
    uint64_t vt;
    std::memcpy(&vt, &callback, 8);
    const uint64_t pBackend = A(&backend);
    std::vector<uint8_t> after(SIZE);
    for (uint32_t c = 0; c < n; c++) {
        rd(D, SIZE);
        const uint32_t want = rd32();
        g_want.resize(rd32());
        for (auto& e : g_want) { e.resize(rd32()); rd(e.data(), 8 * e.size()); }
        rd(after.data(), SIZE);
        g_ev.clear();
        const uintptr_t off[3] = {OBJ, OBJ + 0x10, CMD + 0x10};
        const uint64_t value[3] = {vt, vt, pBackend};
        uint64_t saved[3];
        for (int i = 0; i < 3; i++) std::memcpy(&saved[i], D + off[i], 8), std::memcpy(D + off[i], &value[i], 8);
        const bool got = reinterpret_cast<const nn::vfx::EmitterOwner*>(D)->BindComputeProgram(
            reinterpret_cast<nn::gfx::CommandBuffer*>(D + CMD), reinterpret_cast<nn::vfx::Emitter*>(D + 0x3f00),
            *reinterpret_cast<nn::vfx::ComputeInfo*>(D + INFO));
        for (int i = 0; i < 3; i++) std::memcpy(D + off[i], &saved[i], 8);
        const bool eb = g_ev != g_want, mb = std::memcmp(D, after.data(), SIZE) != 0, rb = got != (want != 0);
        if (eb || mb || rb) {
            bad++;
            if (shown++ < 5) {
                std::printf("case %u:%s%s%s\n", c, eb ? " events" : "", mb ? " memory" : "", rb ? " result" : "");
                for (size_t i = 0; i < g_ev.size() || i < g_want.size(); i++)
                    for (int s = 0; s < 2; s++) {
                        const auto& v = s ? g_want : g_ev;
                        std::printf("  %s:", s ? "engine" : "libs");
                        if (i < v.size()) for (uint64_t x : v[i]) std::printf(" %llx", (unsigned long long)x);
                        std::puts("");
                    }
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
