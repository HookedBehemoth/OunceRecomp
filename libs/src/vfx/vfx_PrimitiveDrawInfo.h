#pragma once

#include "nn/vfx/vfx_Primitive.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {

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
