// What libs asks of the game and of the operating system: the engine's global objects, the threads' locks and slots, the
// texture objects' registration, and the virtual functions of objects that the game made
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_Parameter.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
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

/// The object that a variable of the engine points to
template <typename T>
T& Pointed(void* pVariable) {
    return **static_cast<T* const*>(pVariable);
}

const engine::Addresses& Addresses() { return engine::GetAddresses(); }
const engine::Calls& Calls() { return engine::GetCalls(); }

constexpr usize kDefaultBlockOffset = 0x9a0;    // in the texture view manager
constexpr usize kCameraNameTableOffset = 0x38;
constexpr usize kVirtual_Accepts = 4, kVirtual_ReadyCount = 4, kVirtual_NameHashSeed = 12;

}  // namespace

namespace nn::os {

void LockMutex(MutexType* pMutex) { engine::LockMutex(pMutex); }
void UnlockMutex(MutexType* pMutex) { engine::UnlockMutex(pMutex); }
u64 GetTlsValue(TlsSlot slot) { return reinterpret_cast<u64>(engine::ThreadValue(slot.innerValue)); }
s32 GetCurrentCoreNumber() { return static_cast<s32>(engine::WorkerIndex()); }

}  // namespace nn::os

namespace agl {

u32 GetGraphicsDepthMode() { return *static_cast<const u32*>(Addresses().pGraphicsDepthMode); }
s32 GetViewportMode() { return *static_cast<const s32*>(Addresses().pViewportMode); }

namespace utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId& type) {
    const engine::Addresses& addresses = Addresses();
    void* pType = nullptr;
    void* pVtable = addresses.pParamTypeVtable;
    if (&type == &gsys::GameBancParamTypeId) {
        pType = addresses.pStageParamType;
        pVtable = addresses.pStageParamTypeVtable;
    } else if (&type == &gsys::HeightMapParamTypeId) {
        pType = addresses.pHeightMapParamType;
    } else if (&type == &gsys::WaterSurfaceParamTypeId) {
        pType = addresses.pWaterSurfaceParamType;
    }
    if (pType == nullptr) engine::Fatal("CastParameterObject: a type without its engine type object");
    // (a type object is made at its first use; it is only its table of virtual functions)
    *static_cast<void**>(pType) = static_cast<u8*>(pVtable) + agl::kVirtualTableHeader;
    void* pTarget = const_cast<void*>(pObject);
    return engine::CallVirtual<void*>("settings_cast", 0, pTarget, pType);
}
}  // namespace utl

}  // namespace agl

namespace gsys {

u32 GetGraphicsDepthMode() { return agl::GetGraphicsDepthMode(); }
s32 GetDeviceRotation() { return agl::GetViewportMode(); }
nn::os::TlsSlot GetCoreIndexSlot() { return {*static_cast<const u32*>(Addresses().pCoreSlot)}; }
const void* GetDefaultBlock() {   // (of the graphics system, which the texture view manager is)
    return *reinterpret_cast<const void* const*>(reinterpret_cast<const u8*>(&GetTextureViewManager()) + kDefaultBlockOffset);
}
const void* GetPrimitiveTexture(s32 index) {   // (the set's textures begin at +8)
    return (*static_cast<const void* const* const*>(Addresses().pSystemTextures))[1 + index];
}

TextureViewManager& GetTextureViewManager() { return Pointed<TextureViewManager>(Addresses().pRenderManager); }

// ---- The environment ----

CameraNameTable* GetCameraNameTable() {
    const u8* pOwner = *static_cast<const u8* const*>(Addresses().pCameraNameOwner);
    return *reinterpret_cast<CameraNameTable* const*>(pOwner + kCameraNameTableOffset);
}

// (the second word is the name of the resource's type)
u64 CalcMurmurHash64A(const char* str, u64 seed) { return CalcResourceNameHash(str, reinterpret_cast<const char*>(seed)); }

bool ResourceReleaseFilter::Accepts(const GameBancParamResource* pResource) const {
    return engine::CallVirtual<u32>("release_filter_accepts", kVirtual_Accepts, this, pResource) != 0;
}
u64 GameBancParam::GetNameHashSeed() const { return engine::CallVirtual<u64>("stage_name_seed", kVirtual_NameHashSeed, this); }
s32 NamedFlagObject::GetReadyCount() const {
    return engine::CallVirtual<s32>("flag_object_count", kVirtual_ReadyCount, this);
}

// ---- The foliage ----

const FoliageSystem& GetFoliageSystem() { return Pointed<const FoliageSystem>(Addresses().pFoliageSystem); }
const NamedFlagTable& GetNamedFlagTable() { return Pointed<const NamedFlagTable>(Addresses().pNamedFlagTable); }
const FoliageLodSwitch& GetFoliageLodSwitch() { return Pointed<const FoliageLodSwitch>(Addresses().pFoliageLodSwitch); }
const FoliageLodBands& GetFoliageLodBands() { return *static_cast<const FoliageLodBands*>(Addresses().pFoliageLodBands); }
const FoliageGameScene& GetFoliageGameScene() { return Pointed<const FoliageGameScene>(Addresses().pWorld); }
const FoliageWindManager* GetFoliageWindManager() {
    return *static_cast<const FoliageWindManager* const*>(Addresses().pWindManager);
}
const FoliageEnvValues* GetFoliageEnvValues() { return *static_cast<const FoliageEnvValues* const*>(Addresses().pEnvValues); }

}  // namespace gsys
