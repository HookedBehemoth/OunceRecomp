// The effects' compute pass: the GPU emitters' compute programs. The game's modules, renderers and callbacks add nothing to a
// dispatch.
#include <cmath>

#include "engine/engine_Virtual.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {
namespace {

void BindComputeBuffer(nn::gfx::CommandBuffer& cmd, const BufferSlots& slots, const nn::gfx::GpuAddress& address,
                       u64 size) {
    if (slots.vertexSlot < 0) return;
    if (slots.kind == BufferKind_Storage) {
        cmd.SetUnorderedAccessBuffer(slots.vertexSlot, nn::gfx::ShaderStage_Compute, address, size);
    } else if (slots.kind == BufferKind_Uniform) {
        cmd.SetConstantBuffer(slots.vertexSlot, nn::gfx::ShaderStage_Compute, address, size);
    }
}

}  // namespace

void Emitter::DispatchCompute(nn::gfx::CommandBuffer& command, ComputeInfo& info) {
    if (m_ComputeEmitCount <= 0.0f) return;
    if ((m_ComputeMask & info.methodMask) == 0) return;

    const EmitterOwner& owner = *m_pOwner;
    nn::gfx::CommandBuffer nvnCommand = nn::gfx::CommandBuffer::Wrap(command);
    if (owner.BindComputeState(&nvnCommand, info) != nullptr) {
        BindComputeBuffer(nvnCommand, owner.computeRingSlots, owner.buffer.GetBaseAddress(), owner.buffer.GetSize());
        BindComputeBuffer(nvnCommand, owner.computeEmitterSlots, m_EmitterBuffer.GetCopyAddress(info.copy),
                          m_EmitterBuffer.GetSize());
        BindComputeBuffer(nvnCommand, owner.computeBlockSlots, m_EmitterBlock4f0.GetCopyAddress(info.copy),
                          EmitterBlock::BlockSize);
        BindComputeBuffer(nvnCommand, owner.computeBuffer288Slots, m_Buffer288.GetCopyAddress(0),
                          m_Buffer288.GetSize());
        const f32 groups = static_cast<f32>(m_ComputeParticleCount) / static_cast<f32>(owner.computeGroupSize);
        nvnCommand.Dispatch(static_cast<s32>(std::ceil(groups)), 1, 1);
    }
    m_ComputeEmitCount = 0.0f;
    m_ComputeCounterE0 = m_Time;
}

void System::DispatchCompute(nn::gfx::CommandBuffer* pCmd, s32 program, s32 copy, u64 methodMask,
                             const ComputeView& view, s32 core) {
    if (!pCmd || m_ComputeGroupCount <= 0 || !m_pComputeCounts || !m_pComputeGroups) return;

    ComputeInfo info{};
    info.textures.textureA = m_pCoreTexturesA[core];
    info.textures.textureB = m_pCoreTexturesB[core];
    info.textures.textureC = m_TextureC;
    info.textures.samplerAB = m_SamplerAB;
    info.textures.samplerC = m_SamplerC;
    info.methodMask = methodMask;
    info.pView = view.pView;
    info.pSystem = this;
    info.pCamera = view.pCamera;
    info.core = core;
    info.program = program;
    info.copy = copy;
    info.cacheViewSlot0 = -1;
    info.pCoreRingBuffer = &m_pCoreRingBuffers[core].buffer;
    info.pCoreCursor = m_pCoreCursors[core].pCursors + m_BufferSlot;
    info.bufferSlot = static_cast<u32>(m_BufferSlot);

    for (s32 group = 0; group < m_ComputeGroupCount; ++group) {
        const s32 count = m_pComputeCounts[group];
        if (count < 1) continue;
        Emitter* const* ppEmitters = m_pComputeGroups[group].ppEmitters;
        for (s32 i = 0; i < count; ++i) {
            Emitter* pEmitter = ppEmitters[i];
            if (!pEmitter->IsComputeActive()) continue;
            for (CallbackObject* pCb : m_ComputeBegin) pCb->OnComputeBegin(pCmd, pEmitter, info);
            bool skip = false;
            if (!m_ComputeCheck.empty()) {
                bool allAllow = true;
                for (CallbackObject* pCb : m_ComputeCheck) allAllow = allAllow && pCb->CheckCompute(pCmd, pEmitter, info);
                skip = allAllow;
            }
            if (!skip && pEmitter->IsComputeEmitter()) {
                pEmitter->DispatchCompute(*pCmd, info);
            }
            for (CallbackObject* pCb : m_ComputeEnd) pCb->OnComputeEnd(pCmd, pEmitter, info);
        }
    }
}

}  // namespace nn::vfx
