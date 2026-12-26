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

EnvObject* EnvObject::AsDirectionalLight() { return ExpectClass(this, engine::pEnvDirectionalLightVtable); }
EnvObject* EnvObject::AsAmbientLight() { return ExpectClass(this, engine::pEnvAmbientLightVtable); }
EnvObject* EnvObject::AsHemisphereLight() { return ExpectClass(this, engine::pEnvHemisphereLightVtable); }
EnvObject* EnvObject::AsFog() { return ExpectClass(this, engine::pEnvFogVtable); }
EnvObject* EnvObject::AsProjector() { return ExpectClass(this, engine::pEnvProjectorVtable); }

s16 EnvObject::GetDirectionalLightType() { return GetTypeIndex(engine::pEnvIndexDirectionalLight); }
s16 EnvObject::GetAmbientLightType() { return GetTypeIndex(engine::pEnvIndexAmbientLight); }
s16 EnvObject::GetHemisphereLightType() { return GetTypeIndex(engine::pEnvIndexHemisphereLight); }
s16 EnvObject::GetFogType() { return GetTypeIndex(engine::pEnvIndexFog); }
s16 EnvObject::GetProjectorType() { return GetTypeIndex(engine::pEnvIndexProjector); }

VfxManager* GetPipelineVfxManager() { return s_pVfxManager; }

}  // namespace gsys
