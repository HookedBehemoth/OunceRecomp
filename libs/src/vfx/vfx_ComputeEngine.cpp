// The compute dispatch of a GPU emitter the engine made (vfx_compute_2x1). The game's modules, renderers and callbacks have
// nothing to add to it.
#include <cmath>

#include "../gfx/gfx_NvnBackend.h"
#include "nn/vfx/vfx_System.h"
#include "nvn/nvn_Procs.h"

namespace nn::vfx {
namespace {

void BindComputeBuffer(void* pCmd, const BufferSlots& slots, const nn::gfx::GpuAddress& address, u64 size) {
    if (slots.vertexSlot < 0) return;
    const nvn::Procs& procs = nvn::GetProcs();
    const u32 stage = nn::gfx::ToNvnShaderStage(nn::gfx::ShaderStage_Compute);
    if (slots.kind == BufferKind_Storage) {
        procs.CommandBufferBindStorageBuffer(pCmd, stage, slots.vertexSlot, address.GetValue(), size);
    } else if (slots.kind == BufferKind_Uniform) {
        procs.CommandBufferBindUniformBuffer(pCmd, stage, slots.vertexSlot, address.GetValue(), size);
    }
}

}  // namespace

void Emitter::DispatchEngineCompute(nn::gfx::CommandBuffer& command, ComputeInfo& info) {
    if (m_ComputeEmitCount <= 0.0f) return;
    if ((m_ComputeMask & info.methodMask) == 0) return;

    const EmitterOwner& owner = *m_pOwner;
    nn::gfx::NvnCommandBuffer nvnCommand(command);
    if (owner.BindComputeState(&nvnCommand, info) != nullptr) {
        void* pCmd = command.GetNativeCommandBuffer();
        BindComputeBuffer(pCmd, owner.computeRingSlots, owner.buffer.GetBaseAddress(), owner.buffer.GetSize());
        BindComputeBuffer(pCmd, owner.computeEmitterSlots, m_EmitterBuffer.GetCopyAddress(info.copy), m_EmitterBuffer.GetSize());
        BindComputeBuffer(pCmd, owner.computeBlockSlots, m_EmitterBlock4f0.GetCopyAddress(info.copy), EmitterBlock::BlockSize);
        BindComputeBuffer(pCmd, owner.computeBuffer288Slots, m_Buffer288.GetCopyAddress(0), m_Buffer288.GetSize());
        const f32 groups = static_cast<f32>(m_ComputeParticleCount) / static_cast<f32>(owner.computeGroupSize);
        nvn::GetProcs().CommandBufferDispatchCompute(pCmd, static_cast<s32>(std::ceil(groups)), 1, 1);
    }
    m_ComputeEmitCount = 0.0f;
    m_ComputeCounterE0 = m_Time;
}

}  // namespace nn::vfx
