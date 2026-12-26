#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

// What the scene's passes still call in the game, by the label of the game's function (the
// bodies are the boundary's, engine/engine_Boundary.h)

namespace agl { struct DrawHolder; }

namespace gsys {

GUEST_CALL() void DrawProbeObjects(void* pObject, agl::DrawHolder& holder, u32 viewSlot, u32 isProbeView);
GUEST_CALL() void SetVolumeMaskCamera(f32 nearDistance, f32 farDistance, void* pMask, u32 viewSlot, const void* pProjection, const void* pViewMatrix);
GUEST_CALL() void DrawVolumeMaskModels(void* pMask, agl::DrawHolder& holder, u32 viewSlot);
GUEST_CALL() void* GetActorModels(void* pActor);
GUEST_CALL() void CalcModelListSphere(void* pList, void* pSphere);
GUEST_CALL() void RepeatSnapshotRequest(void* pRequest);
GUEST_CALL() void MoveSnapshotRequest(void* pList, void* pNode);
GUEST_CALL() void FilterCubeMap(void* pEntry, agl::DrawHolder& holder);
GUEST_CALL() void ReleaseEnvCubeEntry(void* pEntry, u32 keeps);
GUEST_CALL() void RestartLightActor(void* pActor);
GUEST_CALL() void ReportVfxLightPools(void* pManager);
GUEST_CALL() void UnregisterFluidArea(void* pRenderer);   // and given back   // f_831e9600: when an effect's light could not be made: counts the pools'
GUEST_CALL() void RemakeLocalShadowMemory(void* pManager, void* pMap, void* pMemory, u32 size);

}  // namespace gsys
