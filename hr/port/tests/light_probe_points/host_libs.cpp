// gsys::LightProbePoints::Dispatch (gsys_LightProbePoints.cpp) on the cases of emu.py, in place: the calls in order and
// every word, exact. (A case of kind 1 has thousands of points: its mutex calls are not logged.)
// 400 cases, seeds 1..3: 0 differ; 641 of 649 instructions (the rest: the frame counter's retry). 19 planted bugs, all
// caught. The engine's function is cull_gpu_dispatch 0x80364080.
// Build and run: LIBS=1 hr/port/tests/run.sh light_probe_points [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_LightProbePoints.h"
#include "gsys/gsys_EnvUniformBlock.h"
#include "nn/os/os_Tick.h"

using namespace arena;

namespace {
const Case* g_case;
uint64_t g_program;
int g_binds, g_sleeps;
[[noreturn]] void unexpected() { std::puts("unexpected call"); std::exit(2); }
uint32_t w(s32 v) { return static_cast<uint32_t>(v); }
void next_word() { at<uint32_t>(g_program + 0x14) = at<uint32_t>(g_case->a[5] + 4 * (g_binds++ % 16)); }

class Backend final : public nn::gfx::CommandBufferBackend {
public:
    void DispatchCompute(void* c, s32 x, s32 y, s32 z) override { next(9, {u(c), w(x), w(y), w(z)}); }
    void Barrier(void* c, u32 bits) override { next(10, {u(c), bits}); }
    u64 GetTextureHandle(void*, u32, u32) override { unexpected(); }
    void BindTexture(void*, u32, s32, u64) override { unexpected(); }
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
struct Storage final : agl::ShaderStorageBlock {
    u32 GetAlignment() const override { return g_align; }
};
}  // namespace

nn::gfx::ShaderStage agl::ToGfxShaderStage(nvn::ShaderStage) { unexpected(); }
bool agl::UniformBlock::Bind(nn::gfx::CommandBuffer* c, u32 location, s32 element) const {
    next(5, {u(this), u(c) - NN_OFFSETOF(JobHolder, commandBuffer), location, w(element)});
    next_word();
    return true;
}
const agl::UniformBlock* agl::AllocFrameUniformBlock(const void* p, u64 n) {
    uint64_t words;
    std::memcpy(&words, p, 8);
    return reinterpret_cast<const UniformBlock*>(next(4, {words, n})[2]);
}
void agl::ShaderProgram::Activate(JobHolder& h) const { g_program = u(this), next(3, {u(this), u(&h)}); }
void agl::ShaderProgram::ResolveLocations() const { next(7, {u(this)}); }
void agl::ShaderProgram::BindTextureSampler(JobHolder& h, s32 slot, const TextureSampler& s) const { next(8, {u(this), u(&h), w(slot), u(&s)}); }
void agl::detail::InvalidateMappedRange(MemoryPool* p, s64 o, s64 n) { next(11, {u(p), static_cast<uint64_t>(o), static_cast<uint64_t>(n)}); }
namespace gsys {
const LightProbeSettings* GetLightProbeSettings() { return reinterpret_cast<const LightProbeSettings*>(g_case->a[3]); }
const agl::ShaderStorageBlock& GetLightProbeBlock() { return at<agl::ShaderStorageBlock>(g_case->a[4]); }
void RmViewRecord::WriteEnvBlock(s32 i) { next(6, {u(this), w(i)}), next_word(); }
}  // namespace gsys
namespace nn::os {
void LockMutex(MutexType* m) { if (!g_case->kind) next(1, {u(m)}); }
void UnlockMutex(MutexType* m) { if (!g_case->kind) next(2, {u(m)}); }
s64 GetSystemTickFrequency() { return 19200000; }
s64 ConvertToTimeSpan(Tick t) { return t; }
void SleepThread(s64) {
    next(12, {});
    if (++g_sleeps % 2 == 0) at<uint32_t>(g_program + 0x14) &= 0x7fffffff;
}
}  // namespace nn::os

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        static const Storage storage;
        g_case = &k, g_binds = g_sleeps = 0;
        auto& points = at<gsys::LightProbePoints>(k.a[0]);
        auto& holder = at<agl::JobHolder>(k.a[1]);
        uint8_t before[0x170];
        std::memcpy(before, &holder, sizeof before);
        holder.commandBuffer.SetBackend(&g_backend);
        // (the alignment: a block with the storage block's getter has the case's)
        put_vtable(u(&points.resultBlock), &storage), put_vtable(u(&points.pointBlock), &storage);
        points.Dispatch(holder, at<gsys::LightProbeDispatchArg>(k.a[2]));
        std::memcpy(static_cast<void*>(&holder), before, sizeof before);
    });
}
