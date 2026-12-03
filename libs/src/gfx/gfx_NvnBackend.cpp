#include "nn/gfx/gfx_NvnBackend.h"

#include "nn/gfx/gfx_Buffer.h"
#include "nvn/nvn_Procs.h"

namespace nn::gfx {
namespace {

const nvn::Procs& Nvn() { return nvn::GetProcs(); }

class NvnBackend final : public CommandBufferBackend {
public:
    void BindBlendState(void* pCmd, const BlendTargetState* pState) override { Nvn().CommandBufferBindBlendState(pCmd, pState); }
    void BindChannelMaskState(void* pCmd, const void* pState) override { Nvn().CommandBufferBindChannelMaskState(pCmd, pState); }
    void BindColorState(void* pCmd, const void* pState) override { Nvn().CommandBufferBindColorState(pCmd, pState); }
    void SetBlendColor(void* pCmd, const f32 rgba[4]) override { Nvn().CommandBufferSetBlendColor(pCmd, rgba); }
    void BindDepthStencilState(void* pCmd, const void* pState) override { Nvn().CommandBufferBindDepthStencilState(pCmd, pState); }
    void SetStencilValueMask(void* pCmd, u32 faces, u32 mask) override { Nvn().CommandBufferSetStencilValueMask(pCmd, faces, mask); }
    void SetStencilMask(void* pCmd, u32 faces, u32 mask) override { Nvn().CommandBufferSetStencilMask(pCmd, faces, mask); }
    void SetStencilRef(void* pCmd, u32 faces, u32 ref) override { Nvn().CommandBufferSetStencilRef(pCmd, faces, static_cast<s32>(ref)); }
    void SetDepthBounds(void* pCmd, bool enable, f32 nearValue, f32 farValue) override {
        Nvn().CommandBufferSetDepthBounds(pCmd, enable, nearValue, farValue);
    }
    void BindPolygonState(void* pCmd, const void* pState) override { Nvn().CommandBufferBindPolygonState(pCmd, pState); }
    void SetPolygonOffsetClamp(void* pCmd, f32 factor, f32 units, f32 clamp) override {
        Nvn().CommandBufferSetPolygonOffsetClamp(pCmd, factor, units, clamp);
    }
    void BindMultisampleState(void* pCmd, const void* pState) override { Nvn().CommandBufferBindMultisampleState(pCmd, pState); }
    void SetSampleMask(void* pCmd, u32 mask) override { Nvn().CommandBufferSetSampleMask(pCmd, mask); }
    void SetDepthClamp(void* pCmd, bool enable) override { Nvn().CommandBufferSetDepthClamp(pCmd, enable); }
    void SetRasterizerDiscard(void* pCmd, bool enable) override { Nvn().CommandBufferSetRasterizerDiscard(pCmd, enable); }
    void SetConservativeRasterEnable(void* pCmd, bool enable) override { Nvn().CommandBufferSetConservativeRasterEnable(pCmd, enable); }

    void BindProgram(void* pCmd, const void* pProgram, u32 stages) override { Nvn().CommandBufferBindProgram(pCmd, pProgram, stages); }
    void BindVertexAttribState(void* pCmd, s32 count, const void* pAttribs) override {
        Nvn().CommandBufferBindVertexAttribState(pCmd, count, pAttribs);
    }
    void BindVertexStreamState(void* pCmd, s32 count, const void* pStreams) override {
        Nvn().CommandBufferBindVertexStreamState(pCmd, count, pStreams);
    }
    void BindVertexBuffer(void* pCmd, s32 index, u64 address, usize size) override {
        Nvn().CommandBufferBindVertexBuffer(pCmd, index, address, size);
    }
    void BindUniformBuffer(void* pCmd, u32 stage, s32 slot, u64 address, usize size) override {
        Nvn().CommandBufferBindUniformBuffer(pCmd, stage, slot, address, size);
    }
    void BindStorageBuffer(void* pCmd, u32 stage, s32 slot, u64 address, usize size) override {
        Nvn().CommandBufferBindStorageBuffer(pCmd, stage, slot, address, size);
    }

    /// The engine's device object begins with NVN's
    u64 GetTextureHandle(void* pDevice, u32 texture, u32 sampler) override {
        return Nvn().DeviceGetTextureHandle(*static_cast<void* const*>(pDevice), static_cast<s32>(texture), static_cast<s32>(sampler));
    }
    void BindTexture(void* pCmd, u32 stage, s32 slot, u64 handle) override { Nvn().CommandBufferBindTexture(pCmd, stage, slot, handle); }

    void DrawArraysInstanced(void* pCmd, u32 primitive, s32 first, s32 count, s32 instances, s32 baseInstance) override {
        Nvn().CommandBufferDrawArraysInstanced(pCmd, primitive, first, count, baseInstance, instances);
    }
    void DrawElementsInstanced(void* pCmd, u32 primitive, u32 indexType, u64 address, s32 count, s32 baseVertex, s32 instances,
                               s32 baseInstance) override {
        Nvn().CommandBufferDrawElementsInstanced(pCmd, primitive, indexType, count, address, baseVertex, baseInstance, instances);
    }
    void Barrier(void* pCmd, u32 bits) override { Nvn().CommandBufferBarrier(pCmd, bits); }
    void DispatchCompute(void* pCmd, s32 x, s32 y, s32 z) override { Nvn().CommandBufferDispatchCompute(pCmd, x, y, z); }
};

NvnBackend g_NvnBackend;

}  // namespace

CommandBufferBackend& GetNvnBackend() { return g_NvnBackend; }

NvnCommandBuffer::NvnCommandBuffer(const CommandBuffer& engine) {
    SetDevice(engine.GetDevice());
    SetNativeCommandBuffer(engine.GetNativeCommandBuffer());
    SetBackend(&g_NvnBackend);
}

}  // namespace nn::gfx
