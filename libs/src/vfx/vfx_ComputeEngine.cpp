// The compute dispatch of a GPU emitter the engine made (vfx_compute_2x1): Emitter::DispatchCompute, with the engine's
// program bind, callbacks, modules and renderers called through the engine's functions.
#include <cmath>

#include "engine/engine_Calls.h"
#include "nn/vfx/vfx_System.h"
#include "nvn/nvn_Procs.h"

namespace nn::vfx {
namespace {

// The places of the functions in the engine's tables
constexpr usize kModuleOnCompute = 112;
constexpr usize kRendererOnComputePre = 116;
constexpr usize kRendererOnComputePost = 159;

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

    const engine::Calls& calls = engine::GetCalls();
    const EmitterOwner& owner = *m_pOwner;
    System& system = *info.pSystem;
    if ((calls.vfx_compute_program_bind(&owner, &command, this, &info) & 1) != 0) {
        void* pCmd = command.GetNativeCommandBuffer();
        BindComputeBuffer(pCmd, owner.computeRingSlots, owner.buffer.GetBaseAddress(), owner.buffer.GetSize());
        BindComputeBuffer(pCmd, owner.computeEmitterSlots, m_EmitterBuffer.GetCopyAddress(info.copy), m_EmitterBuffer.GetSize());
        BindComputeBuffer(pCmd, owner.computeBlockSlots, m_EmitterBlock4f0.GetCopyAddress(info.copy), EmitterBlock::BlockSize);
        BindComputeBuffer(pCmd, owner.computeBuffer288Slots, m_Buffer288.GetCopyAddress(0), m_Buffer288.GetSize());
        if (system.HasComputeBindCallbacks()) calls.vfx_callbacks_compute_bind(&system, &command, this, &info);

        const auto call = [&](void* pObject, usize function) {
            calls.vfx_object_compute(engine::GetVirtual(pObject, function), pObject, &command, &info);
        };
        for (s64 i = 0; i < static_cast<s64>(m_ComputeModules.count); ++i) {
            call(m_ppModules[m_ComputeModules.pIndices[i]], kModuleOnCompute);
        }
        for (s64 i = 0; i < static_cast<s64>(m_ComputeRenderers.count); ++i) {
            Renderer* pRenderer = m_ppRenderers[m_ComputeRenderers.pIndices[i]];
            call(pRenderer, kRendererOnComputePre);
            call(pRenderer, kRendererOnComputePost);
        }
        if (system.HasComputeProgramCallbacks()) calls.vfx_callbacks_compute_bind(&system, &command, this, &info);

        const f32 groups = static_cast<f32>(m_ComputeParticleCount) / static_cast<f32>(owner.computeGroupSize);
        nvn::GetProcs().CommandBufferDispatchCompute(pCmd, static_cast<s32>(std::ceil(groups)), 1, 1);
    }
    if (system.HasComputePostCallbacks()) calls.vfx_callbacks_compute_post(&system, &command, this, &info);
    m_ComputeEmitCount = 0.0f;
    m_ComputeCounterE0 = m_Time;
}

}  // namespace nn::vfx
