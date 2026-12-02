// agl::ShaderProgram::BindTextureSampler (kind 1) and agl::BindTexture (2) (agl_TextureBind.cpp),
// agl::ShaderProgramState::Update (3) and gsys::ShadowTextureSampler::Update (4) on the cases of emu.py, in place: the
// calls in order and every word, exact.
// 8000 cases, seeds 1..3: 0 differ; 644 of 644 instructions. The result of the two binds is not compared (no ported
// caller reads it). 13 planted bugs, all caught.
// Build and run: LIBS=1 hr/port/tests/run.sh texture_bind [seed]
#include "port/tests/arena.h"

#include "agl/agl_Draw.h"
#include "agl/agl_RenderTarget.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/os/os_Tick.h"

using namespace arena;

namespace {
const Case* g_case;
int g_sleeps;
[[noreturn]] void unexpected() { std::puts("unexpected call"); std::exit(2); }
uint32_t w(s32 v) { return static_cast<uint32_t>(v); }

class Backend final : public nn::gfx::CommandBufferBackend {
public:
    u64 GetTextureHandle(void*, u32 t, u32 s) override { return t | u64(s) << 32; }
    void BindTexture(void* c, u32 stage, s32 slot, u64 h) override { next(2, {u(c), stage, w(slot), h}); }
    void BindUniformBuffer(void*, u32, s32, u64, usize) override { unexpected(); }
    void BindStorageBuffer(void*, u32, s32, u64, usize) override { unexpected(); }
    void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override { unexpected(); }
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
};
Backend g_backend;
}  // namespace

void agl::ShaderProgram::ResolveLocations() const { next(3, {u(this)}); }
namespace gsys {
TextureViewManager& GetTextureViewManager() { return at<TextureViewManager>(g_case->a[4]); }
s32 RegisterSampler(TextureViewManager& m, const ShadowTextureSampler& s) {
    next(4, {u(&m), u(&s), static_cast<uint64_t>(static_cast<s64>(static_cast<s32>(g_case->a[5])))});
    return static_cast<s32>(g_case->a[5]);
}
void ReleaseSampler(s16& id) { next(5, {u(&id)}); }
void RegisterSamplerTexture(ShadowTextureSampler& s, const u8* swizzle) {
    uint32_t words = 0;
    if (swizzle) std::memcpy(&words, swizzle, 4);
    next(6, {u(&s), swizzle ? uint64_t(words) : 1ull << 63});
    s.viewId = static_cast<s32>(g_case->a[6]);
}
}  // namespace gsys
namespace nn::os {
s64 GetSystemTickFrequency() { return 19200000; }
s64 ConvertToTimeSpan(Tick t) { next(7, {static_cast<uint64_t>(t)}); return t; }
void SleepThread(s64) {
    next(8, {});
    if (++g_sleeps % 2) return;
    const auto& a = g_case->a;
    const uint64_t program = g_case->kind == 1 ? a[0] : g_case->kind == 3 ? a[1] : g_case->kind == 4 ? a[3] : 0;
    const uint64_t sampler = g_case->kind == 1 || g_case->kind == 3 ? a[3] : g_case->kind == 4 ? a[1] : 0;
    if (program) at<uint32_t>(program + 0x14) &= 0x7fffffff;
    if (sampler) at<uint32_t>(sampler + 0xec) &= 0x7fffffff;
}
}  // namespace nn::os

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        g_case = &k, g_sleeps = 0;
        const bool binds = k.kind <= 2;
        const uint64_t holder = k.kind == 1 ? k.a[1] : k.a[0];
        uint8_t before[0x170];
        if (binds) {
            std::memcpy(before, reinterpret_cast<void*>(holder), sizeof before);
            at<agl::JobHolder>(holder).commandBuffer.SetBackend(&g_backend);
        }
        if (k.kind == 1) {
            at<agl::ShaderProgram>(k.a[0]).BindTextureSampler(at<agl::JobHolder>(holder), static_cast<s32>(k.a[2]), at<agl::TextureSampler>(k.a[3]));
        } else if (k.kind == 2) {
            agl::BindTexture(at<agl::JobHolder>(holder), static_cast<s32>(k.a[1]), &at<s32>(k.a[2]), &at<s16>(k.a[3]));
        } else if (k.kind == 3) {
            at<agl::ShaderProgramState>(k.a[0]).Update(at<agl::ShaderProgram>(k.a[1]));
        } else if (at<gsys::ShadowTextureSampler>(k.a[1]).Update() != (k.result != 0)) {
            fail("result");
        }
        if (binds) std::memcpy(reinterpret_cast<void*>(holder), before, sizeof before);
    });
}
