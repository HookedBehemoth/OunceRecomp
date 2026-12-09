#pragma once

#include "nn/vfx/vfx_Primitive.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {

/// The mesh's vertex buffers that the shader reads (a module's mesh or the renderer's)
void BindVertexBuffers(nn::gfx::CommandBuffer* pCmd, const VariationRecord& variation, const Primitive* pPrimitive,
                       const RenderInfo& info);
/// The mesh, or a quad when there is none
void DrawPrimitive(nn::gfx::CommandBuffer* pCmd, const Primitive* pPrimitive, s32 instanceCount, s32 baseInstance,
                   const RenderInfo& info);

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
