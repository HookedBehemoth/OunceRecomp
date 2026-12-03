#pragma once

#include "nn/vfx/vfx_Primitive.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {

class ModulePrimitive;

/// The mesh's vertex buffers that the shader reads. pOverride: a module's mesh, or null
void BindVertexBuffers(nn::gfx::CommandBuffer* pCmd, const VariationRecord& variation, const ModulePrimitive* pOverride,
                       const Primitive* pPrimitive, const RenderInfo& info);
/// The mesh, or a quad when there is none
void DrawPrimitive(nn::gfx::CommandBuffer* pCmd, const ModulePrimitive* pOverride, const Primitive* pPrimitive, s32 instanceCount,
                   s32 baseInstance, const RenderInfo& info);

inline void SetupPrimitiveDrawInfo(PrimitiveDrawInfo* pOut, const RenderInfo& info) {
    pOut->pCamera = info.pCamera;
    pOut->core = info.core;
    pOut->drawPass = info.drawPass;
    pOut->variation = info.variation;
    pOut->pCoreRingBuffer = info.pCoreRingBuffer;
    pOut->pCoreCursor = info.pCoreCursor;
    pOut->bufferSlot = info.bufferSlot;
}

}  // namespace nn::vfx
