// The effects' compute pass: the GPU emitters' compute programs (System::DispatchComputePass, Emitter::DispatchCompute).
// EmitterOwner::BindComputeProgram is the engine's (not ported): declared in vfx_System.h, defined by the user.
#include <cmath>

#include "nn/util/util_Memory.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {
namespace {

void BindComputeRingBuffer(nn::gfx::CommandBuffer* pCmd, const TemporaryBuffer* pBuf, const BufferSlots& slots,
                           s32 copy) {
    if (slots.vertexSlot < 0) return;
    if (slots.kind == BufferKind_Storage) {
        pBuf->BindStorageBuffer(pCmd, slots.vertexSlot, nn::gfx::ShaderStage_Compute, copy);
    } else if (slots.kind == BufferKind_Uniform) {
        pBuf->BindConstantBuffer(pCmd, slots.vertexSlot, nn::gfx::ShaderStage_Compute, copy);
    }
}

void BindComputeEmitterBuffer(nn::gfx::CommandBuffer* pCmd, const EmitterBuffer* pBuf, const BufferSlots& slots,
                              s32 copy) {
    if (slots.vertexSlot < 0) return;
    if (slots.kind == BufferKind_Storage) {
        pBuf->BindStorageBuffer(pCmd, slots.vertexSlot, nn::gfx::ShaderStage_Compute, copy);
    } else if (slots.kind == BufferKind_Uniform) {
        pBuf->BindConstantBuffer(pCmd, slots.vertexSlot, nn::gfx::ShaderStage_Compute, copy);
    }
}

}  // namespace

void System::InvokeComputeBind(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, ComputeInfo& info) {
    for (CallbackObject* pObj : m_ComputeBind) {
        pObj->OnComputeBind(pCmd, pEmitter, info);
    }
}

void System::InvokeComputePost(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, ComputeInfo& info) {
    for (CallbackObject* pObj : m_ComputePost) {
        pObj->OnComputePost(pCmd, pEmitter, info);
    }
}

void Emitter::DispatchCompute(nn::gfx::CommandBuffer* pCmd, ComputeInfo& info) {
    if (m_ComputeEmitCount <= 0.0f) return;
    if ((m_ComputeMask & info.methodMask) == 0) return;

    if (m_pOwner && m_pOwner->BindComputeProgram(pCmd, this, info)) {
        BindComputeRingBuffer(pCmd, &m_pOwner->buffer, m_pOwner->computeRingSlots, 0);
        BindComputeEmitterBuffer(pCmd, &m_EmitterBuffer, m_pOwner->computeEmitterSlots, info.copy);
        m_EmitterBlock4f0.BindComputeSlot(pCmd, m_pOwner->computeBlockSlots, info.copy);
        BindComputeEmitterBuffer(pCmd, &m_Buffer288, m_pOwner->computeBuffer288Slots, 0);

        if (info.pSystem->HasComputeBindCallbacks()) {
            info.pSystem->InvokeComputeBind(pCmd, this, info);
        }

        for (s64 i = 0; i < static_cast<s64>(m_ComputeModuleCount); ++i) {
            const u8 k = m_pComputeModuleIndices[i];
            m_ppModules[k]->OnCompute(pCmd, info);
        }

        for (s64 i = 0; i < static_cast<s64>(m_ComputeRendererCount); ++i) {
            const u8 k = m_pComputeRendererIndices[i];
            m_ppRenderers[k]->OnComputePre(pCmd, info);
            m_ppRenderers[k]->OnComputePost(pCmd, info);
        }

        if (info.pSystem->HasComputeProgramCallbacks() && info.pSystem->HasComputeBindCallbacks()) {
            info.pSystem->InvokeComputeBind(pCmd, this, info);
        }

        const f32 groups = static_cast<f32>(m_ComputeParticleCount) / static_cast<f32>(m_pOwner->computeGroupSize);
        pCmd->Dispatch(static_cast<s32>(std::ceil(groups)), 1, 1);
    }

    if (info.pSystem->HasComputePostCallbacks()) {
        info.pSystem->InvokeComputePost(pCmd, this, info);
    }
    const f32 nextCounter = m_ComputeCounterE8;
    m_ComputeEmitCount = 0.0f;
    m_ComputeCounterE0 = nextCounter;
}

void System::DispatchComputePass(nn::gfx::CommandBuffer* pCmd, s32 program, s32 copy, u64 methodMask,
                                 const ComputeView& view, s32 core) {
    ComputeInfo info;
    nn::util::FillMemory(&info, 0, sizeof(info));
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
    info.cacheViewHash = 0;
    info.cacheViewSlot0 = -1;
    info.bufferSlot = static_cast<u32>(m_BufferSlot);
    info.pCoreRingBuffer = &m_pCoreRingBuffers[core].buffer;
    info.pCoreCursor = m_pCoreCursors[core].pCursors + m_BufferSlot;
    info.reserved80 = 0;

    const s64 groups = m_ComputeGroupCount;
    if (groups == 0) return;

    for (s64 k = 0; k < groups; ++k) {
        if (m_pComputeCounts[k] < 1) continue;
        for (s64 j = 0; j < static_cast<s64>(m_pComputeCounts[k]); ++j) {
            Emitter* pEm = m_pComputeGroups[k].ppEmitters[j];
            if (!pEm->IsComputeActive()) continue;

            for (CallbackObject* pObj : m_ComputeBegin) {
                pObj->OnComputeBegin(pCmd, pEm, info);
            }
            if (m_ComputeCheck.IsPresent()) {
                bool all = true;
                for (CallbackObject* pObj : m_ComputeCheck) {
                    all = pObj->OnComputeCheck(pCmd, pEm, info) && all;
                }
                if (all) continue;
            }
            if (pEm->IsComputeEmitter()) {
                pEm->DispatchCompute(pCmd, info);
            }
            for (CallbackObject* pObj : m_ComputeEnd) {
                pObj->OnComputeEnd(pCmd, pEm, info);
            }
        }
    }
}

}  // namespace nn::vfx
