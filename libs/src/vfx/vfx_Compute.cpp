// The effects' compute pass: the GPU emitters' compute programs, with the modules', the renderers' and the callbacks'
// binds.
#include <cmath>
#include <limits>

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/vfx/vfx_Renderer.h"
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

// Rounded up to an integer, saturating (NaN: 0)
s32 CeilToInt(f32 value) {
    if (std::isnan(value)) return 0;
    const f32 rounded = std::ceil(value);
    if (rounded >= 2147483648.0f) return std::numeric_limits<s32>::max();
    if (rounded <= -2147483648.0f) return std::numeric_limits<s32>::min();
    return static_cast<s32>(rounded);
}

// vfx_callbacks_compute_bind
void InvokeComputeBind(System& system, nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, ComputeInfo& info) {
    for (CallbackObject* pObj : system.ComputeBindCallbacksRef()) pObj->OnComputeBind(pCmd, pEmitter, info);
}

}  // namespace

void Emitter::DispatchCompute(nn::gfx::CommandBuffer& command, ComputeInfo& info) {
    if (!(m_ComputeEmitCount > 0.0f)) return;
    if ((m_ComputeMask & info.methodMask) == 0) return;

    const EmitterOwner& owner = *m_pOwner;
    System& system = *info.pSystem;
    nn::gfx::CommandBuffer nvnCommand = nn::gfx::CommandBuffer::Wrap(command);
    if (owner.BindComputeState(&command, this, info) != nullptr) {
        BindComputeBuffer(nvnCommand, owner.computeRingSlots, owner.buffer.GetBaseAddress(), owner.buffer.GetSize());
        BindComputeBuffer(nvnCommand, owner.computeEmitterSlots, m_EmitterBuffer.GetCopyAddress(info.copy),
                          m_EmitterBuffer.GetSize());
        BindComputeBuffer(nvnCommand, owner.computeBlockSlots, m_EmitterBlock4f0.GetCopyAddress(info.copy),
                          EmitterBlock::BlockSize);
        BindComputeBuffer(nvnCommand, owner.computeBuffer288Slots, m_Buffer288.GetCopyAddress(0),
                          m_Buffer288.GetSize());
        InvokeComputeBind(system, &command, this, info);
        // The modules of event 14 (+0x668): a CPU emitter's particle post-calc, a GPU emitter's compute
        for (const u8 index : m_ParticlePostCalcModules) m_ppModules[index]->OnCompute(&command, info);
        for (const u8 index : m_ComputeRenderers) {
            m_ppRenderers[index]->OnCompute(&command, info);
            m_ppRenderers[index]->ComputeModules(&command, info);
        }
        // (The engine asks the program list's count, then runs the bind callbacks again)
        if (system.HasComputeProgramCallbacks()) InvokeComputeBind(system, &command, this, info);
        const f32 groups = static_cast<f32>(m_ComputeParticleCount) / static_cast<f32>(owner.computeGroupSize);
        nvnCommand.Dispatch(CeilToInt(groups), 1, 1);
    }
    // vfx_callbacks_compute_post
    for (CallbackObject* pObj : system.ComputePostCallbacksRef()) pObj->OnComputePost(&command, this, info);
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
        for (s32 i = 0; i < m_pComputeCounts[group]; ++i) {
            Emitter* pEmitter = m_pComputeGroups[group].ppEmitters[i];
            if (!pEmitter->IsComputeActive()) continue;
            for (CallbackObject* pCb : m_ComputeBegin) pCb->OnComputeBegin(pCmd, pEmitter, info);
            // Every check is asked; when all of them agree the emitter is skipped, its end callbacks too
            if (!m_ComputeCheck.empty()) {
                bool isSkipped = true;
                for (CallbackObject* pCb : m_ComputeCheck) isSkipped = pCb->CheckCompute(pCmd, pEmitter, info) && isSkipped;
                if (isSkipped) continue;
            }
            if (pEmitter->IsComputeEmitter()) pEmitter->DispatchCompute(*pCmd, info);
            for (CallbackObject* pCb : m_ComputeEnd) pCb->OnComputeEnd(pCmd, pEmitter, info);
        }
    }
}

}  // namespace nn::vfx
