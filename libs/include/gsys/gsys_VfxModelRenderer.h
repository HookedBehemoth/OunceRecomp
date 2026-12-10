#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::vfx {
struct InitContext;
class RendererResource;
}  // namespace nn::vfx

namespace gsys {

/// gsys' custom renderer 4 (resource vtable g_84b3c458, from the host heap; gsys_VfxModelRenderer.cpp). Its renderers
/// draw nothing themselves: each particle gets a model of the scene's effect model pool, the broken grass piece, which
/// follows the particle. No effect file of the game has one
nn::vfx::RendererResource* CreateVfxModelResource(nn::vfx::InitContext* pContext);

// ---- the engine's effect models (not ported) ----

struct VfxSceneModel;   // gsys_VfxCallback.h

/// An effect model's resource entry (res_effect_model_request): +0x14 its model's index in the scene's pool
struct EffectModelResource {
    u8 reserved00[0x14];
    u32 modelIndex;   // +0x14
};

/// res_effect_model_request: the resources' entry of (archive, model), else a free one of 64 with its load started; null
/// when none is free
GUEST_CALL(res_effect_model_request) const EffectModelResource* RequestEffectModel(void* pResources, const char* pArchive,
                                                                                   const char* pModel, const char* pUser,
                                                                                   bool flag);
/// model_effect_model_create: a model instance of the pool (by its index, a name or null), null when none is left
GUEST_CALL(model_effect_model_create) VfxSceneModel* CreateEffectModel(void* pPool, u32 modelIndex, const char* pName);
/// model_effect_model_release: the instance back to the pool
GUEST_CALL(model_effect_model_release) void ReleaseEffectModel(void* pPool, VfxSceneModel* pModel);

}  // namespace gsys
