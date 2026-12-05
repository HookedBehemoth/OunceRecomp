// What the environment block's write asks the game: an environment object's class, the classes' indices in an object set.
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_EnvObject.h"
#include "gsys/gsys_RenderPipelineSetup.h"

namespace gsys {

namespace {

/// The set makes an object of a type index by that class, so an object of another class is a mistake of libs
EnvObject* ExpectClass(EnvObject* pObject, const void* pVtable) {
    const auto* pVirtuals = *reinterpret_cast<const u8* const*>(pObject);
    if (pVirtuals - agl::kVirtualTableHeader != pVtable) engine::Fatal("gsys: an environment object is not of its type's class");
    return pObject;
}
s16 GetTypeIndex(const void* pIndex) { return **static_cast<const s16* const*>(pIndex); }

}  // namespace

EnvObject* EnvObject::AsDirectionalLight() { return ExpectClass(this, hr_pEnvDirectionalLightVtable); }
EnvObject* EnvObject::AsAmbientLight() { return ExpectClass(this, hr_pEnvAmbientLightVtable); }
EnvObject* EnvObject::AsHemisphereLight() { return ExpectClass(this, hr_pEnvHemisphereLightVtable); }
EnvObject* EnvObject::AsFog() { return ExpectClass(this, hr_pEnvFogVtable); }

s16 EnvObject::GetDirectionalLightType() { return GetTypeIndex(hr_pEnvIndexDirectionalLight); }
s16 EnvObject::GetAmbientLightType() { return GetTypeIndex(hr_pEnvIndexAmbientLight); }
s16 EnvObject::GetHemisphereLightType() { return GetTypeIndex(hr_pEnvIndexHemisphereLight); }
s16 EnvObject::GetFogType() { return GetTypeIndex(hr_pEnvIndexFog); }

VfxManager* GetPipelineVfxManager() { return static_cast<VfxManager*>(hr_pVfxManager); }

}  // namespace gsys
