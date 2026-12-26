#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

// What the 3D layer still calls in the game, by the label of the game's function (the bodies are the
// boundary's, engine/engine_Boundary.h)

namespace agl { struct DrawHolder; }

namespace gsys {

GUEST_CALL() void DrawViewObject78(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pBuffer, void* pUnk);
GUEST_CALL() void MakeDebugValues(void* pValues, void* pView, void* pConfig);
GUEST_CALL() void DrawDebugObject(void* pObject, agl::DrawHolder& holder, u32 viewSlot, void* pValues);
GUEST_CALL() void CopyTurnedView(void* pTurns, agl::DrawHolder& holder, u32 view, void* pBuffer, void* pViewport);
GUEST_CALL() void FlipDebugView(void* pObject, void* pView);
GUEST_CALL() void ReportRenderJob(void* pObject, void* pArg);
GUEST_CALL() void DrawViewItems(void* pItemRenderer, agl::DrawHolder& holder, void* pView, void* pConfig, void* pShadow);
GUEST_CALL() void DrawViewItemsLight(void* pItemRenderer, agl::DrawHolder& holder, s32 view, void* pConfig, void* pReceiver, void* pLight);
GUEST_CALL() void DispatchVfxAfter(void* pVfx, agl::DrawHolder& holder, void* pView, void* pConfig, u32 point);
GUEST_CALL() bool BeginPreDeferred(void* pDeferred, agl::DrawHolder& holder, void* pView, void* pProbeCapture);
GUEST_CALL() void DrawBeforeXlu(void* pDeferred, agl::DrawHolder& holder, void* pView);
GUEST_CALL() void DrawShadowTargetDebug(void* pTarget, agl::DrawHolder& holder, u32 cascade, const void* pMatrix, const void* pCamera, const void* pProjection);

}  // namespace gsys
