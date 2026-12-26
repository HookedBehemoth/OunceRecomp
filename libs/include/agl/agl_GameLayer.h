#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

// What the layers, the recording and the textures still call in the game, by the label of the game's function
// (the bodies are the boundary's, engine/engine_Boundary.h)

namespace agl { struct DrawHolder; }

namespace agl {

GUEST_CALL() void WaitForHolder(void* pHolder);
GUEST_CALL() void FinishHolder(void* pHolder);
GUEST_CALL() void RestartLayerDisplay(void* pDisplay);
GUEST_CALL() void DrawLayerDisplay(void* pDisplay, agl::DrawHolder& holder);
GUEST_CALL() void DrawLayerDebug(void* pLayer, void* pStep);
GUEST_CALL() void DrawLayerDither(void* pObject, agl::DrawHolder& holder, u32 unk, void* pBuffer, void* pViewport);
GUEST_CALL() void DrawLayerCapture(void* pObject, agl::DrawHolder& holder, void* pBuffer, void* pViewport);
GUEST_CALL() void DrawOutputObject(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pBuffer);
/// What the game draws over the window's blit (the engine's object; null: none)
struct BlitOverlay;
__attribute__((weak)) extern BlitOverlay* const s_pBlitOverlay;
GUEST_CALL() void DrawBlitOverlay(BlitOverlay* pOverlay, agl::DrawHolder& holder, void* pWindow);
GUEST_CALL() void ReleaseGpuMemory(void* pAddress);
GUEST_CALL() void CreateTexturePoolRecord(void* pRecord, u32 unk, u32 index, u32 arenas, u32 textures, u64 size, u32 flags, void* pHeap);
GUEST_CALL() void CheckTextureLeaks(void* pAllocator);
GUEST_CALL() void AllocateReducedShadow(void* pReduced, agl::DrawHolder& holder, void* pTexture, u32 unk);

}  // namespace agl
