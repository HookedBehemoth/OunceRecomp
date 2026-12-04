// What the environment block's write asks the game: an environment object's class, the classes' indices in an object set.
#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"
#include "gsys/gsys_EnvObject.h"
#include "gsys/gsys_RenderPipelineSetup.h"

namespace gsys {

namespace {

constexpr usize kCastSlot = 0x58 / 8;

EnvObject* Cast(EnvObject* pObject, const void* pType) {
    return static_cast<EnvObject*>(engine::CallVirtual<void*>("env_object_cast", kCastSlot, pObject, pType));
}
s16 GetTypeIndex(const void* pIndex) { return **static_cast<const s16* const*>(pIndex); }

}  // namespace

EnvObject* EnvObject::AsDirectionalLight() { return Cast(this, engine::GetAddresses().pEnvTypeDirectionalLight); }
EnvObject* EnvObject::AsAmbientLight() { return Cast(this, engine::GetAddresses().pEnvTypeAmbientLight); }
EnvObject* EnvObject::AsHemisphereLight() { return Cast(this, engine::GetAddresses().pEnvTypeHemisphereLight); }
EnvObject* EnvObject::AsFog() { return Cast(this, engine::GetAddresses().pEnvTypeFog); }

s16 EnvObject::GetDirectionalLightType() { return GetTypeIndex(engine::GetAddresses().pEnvIndexDirectionalLight); }
s16 EnvObject::GetAmbientLightType() { return GetTypeIndex(engine::GetAddresses().pEnvIndexAmbientLight); }
s16 EnvObject::GetHemisphereLightType() { return GetTypeIndex(engine::GetAddresses().pEnvIndexHemisphereLight); }
s16 EnvObject::GetFogType() { return GetTypeIndex(engine::GetAddresses().pEnvIndexFog); }

VfxManager* GetPipelineVfxManager() { return *static_cast<VfxManager* const*>(engine::GetAddresses().pVfxManager); }

}  // namespace gsys
