// What libs asks of the game and of the operating system: the engine's global objects, the threads' locks and slots, the
// texture objects' registration, and the virtual functions of objects that the game made
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_Parameter.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_HeightMap.h"
#include "gsys/gsys_NamedCamera.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ResourceName.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_ViewCreate.h"
#include "gsys/gsys_Water.h"
#include "nvn/nvn_Procs.h"

namespace {


constexpr usize kDefaultBlockOffset = 0x9a0;    // in the texture view manager
constexpr usize kCameraNameTableOffset = 0x38;

}  // namespace

namespace agl {

namespace utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId& type) {
    const void** pType = nullptr;
    const void* const* pVtable = engine::pParamTypeVtable;
    if (&type == &gsys::GameBancParamTypeId) {
        pType = &engine::pStageParamType;
        pVtable = engine::pStageParamTypeVtable;
    } else if (&type == &gsys::HeightMapParamTypeId) {
        pType = &engine::pHeightMapParamType;
    } else if (&type == &gsys::WaterSurfaceParamTypeId) {
        pType = &engine::pWaterSurfaceParamType;
    }
    if (pType == nullptr) engine::Fatal("CastParameterObject: a type without its engine type object");
    return ParameterObjHeader::Of(pObject).Cast(engine::MakeTypeObject(*pType, pVtable));
}
}  // namespace utl

}  // namespace agl

namespace gsys {

const agl::UniformBlock* GetDefaultBlock() {   // (of the graphics system, which the texture view manager is)
    return *reinterpret_cast<const agl::UniformBlock* const*>(reinterpret_cast<const u8*>(s_pTextureViewManager) + kDefaultBlockOffset);
}
const void* GetPrimitiveTexture(s32 index) {   // (the set's textures begin at +8)
    return (static_cast<const void* const*>(hr_pSystemTextures))[1 + index];
}

// ---- The environment ----

CameraNameTable* GetCameraNameTable() {
    const u8* pOwner = engine::pCameraNameOwner;
    return *reinterpret_cast<CameraNameTable* const*>(pOwner + kCameraNameTableOffset);
}

// (the second word is the name of the resource's type)
u64 CalcMurmurHash64A(const char* str, u64 seed) { return CalcResourceNameHash(str, reinterpret_cast<const char*>(seed)); }


// ---- The foliage ----

}  // namespace gsys
