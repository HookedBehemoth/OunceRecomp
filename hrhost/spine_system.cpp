// What libs asks of the game and of the operating system: the engine's global objects, the threads' locks and slots, the
// texture objects' registration, and the virtual functions of objects that the game made
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_Parameter.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_ViewCreate.h"
#include "nvn/nvn_Procs.h"

namespace {

/// The object that a variable of the engine points to
template <typename T>
T& Pointed(void* pVariable) {
    return **static_cast<T* const*>(pVariable);
}

const engine::Addresses& Addresses() { return engine::GetAddresses(); }
const engine::Calls& Calls() { return engine::GetCalls(); }

constexpr usize kTextureCountOffset = 0xd20;   // in the texture view manager
constexpr usize kVirtual_Accepts = 4, kVirtual_ReadyCount = 4, kVirtual_NameHashSeed = 12;

}  // namespace

namespace nn::os {

void LockMutex(MutexType* pMutex) { Calls().lock_mutex(pMutex); }
void UnlockMutex(MutexType* pMutex) { Calls().unlock_mutex(pMutex); }
u64 GetTlsValue(TlsSlot slot) { return reinterpret_cast<u64>(Calls().thread_value(slot.innerValue)); }
s32 GetCurrentCoreNumber() { return static_cast<s32>(Calls().worker_index()); }

}  // namespace nn::os

namespace agl {

u32 GetGraphicsDepthMode() { return *static_cast<const u32*>(Addresses().pGraphicsDepthMode); }
s32 GetViewportMode() { return *static_cast<const s32*>(Addresses().pViewportMode); }

namespace utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId& type) {
    void* pType = &type == &gsys::GameBancParamTypeId ? Addresses().pStageParamType : nullptr;
    if (!pType) Calls().fatal("CastParameterObject: a type without its engine type object");
    // (a type object is made at its first use; it is only its table of virtual functions)
    *static_cast<void**>(pType) = static_cast<u8*>(Addresses().pStageParamTypeVtable) + agl::kVirtualTableHeader;
    void* pTarget = const_cast<void*>(pObject);
    return Calls().settings_cast(engine::GetVirtual(pTarget, 0), pTarget, pType);
}
}  // namespace utl

}  // namespace agl

namespace gsys {

u32 GetGraphicsDepthMode() { return agl::GetGraphicsDepthMode(); }
s32 GetDeviceRotation() { return agl::GetViewportMode(); }
nn::os::TlsSlot GetCoreIndexSlot() { return {*static_cast<const u32*>(Addresses().pCoreSlot)}; }
const void* GetPrimitiveTexture(s32 index) {   // (the set's textures begin at +8)
    return (*static_cast<const void* const* const*>(Addresses().pSystemTextures))[1 + index];
}

// ---- The texture objects of the texture view manager ----

TextureViewManager& GetTextureViewManager() { return Pointed<TextureViewManager>(Addresses().pRenderManager); }
s32& GetTextureCount() {
    return *reinterpret_cast<s32*>(reinterpret_cast<u8*>(&GetTextureViewManager()) + kTextureCountOffset);
}
TextureViewHandle* TextureViewManager::TakeHandle(const s32& id) {
    return reinterpret_cast<TextureViewHandle*>(Calls().desc_texture_slot_b(this, &id));
}
s32 TextureViewManager::RegisterTexture(TextureViewObject* pTexture, const void* pArg, const char* pName, u32 flags) {
    return static_cast<s32>(Calls().desc_register_texture(this, pTexture, pArg, pName, flags));
}
void SetUpTextureBuilder(const void* pTextureData, TextureViewBuilder* pBuilder) {
    Calls().desc_texture_slot_c(pTextureData, pBuilder);
}
void SetTextureBuilderStorage(TextureViewBuilder* pBuilder, const void* pMemoryPool, u64 offset) {
    nvn::GetProcs().TextureBuilderSetStorage(pBuilder, const_cast<void*>(pMemoryPool), static_cast<s64>(offset));
}
u64 GetTextureBuilderStorageSize(const TextureViewBuilder* pBuilder) {
    return nvn::GetProcs().TextureBuilderGetStorageSize(pBuilder);
}
void InitializeTexture(TextureViewObject* pTexture, const TextureViewBuilder* pBuilder) {
    nvn::GetProcs().TextureInitialize(pTexture->nvnTexture, pBuilder);
}
void FinalizeTexture(TextureViewObject* pTexture) { nvn::GetProcs().TextureFinalize(pTexture->nvnTexture); }

// ---- The environment ----

u64 CalcMurmurHash64A(const char* str, u64 seed) { return Calls().util_hash_murmur64a_cstr(str, seed); }
bool ResourceReleaseFilter::Accepts(const GameBancParamResource* pResource) const {
    return Calls().release_filter_accepts(engine::GetVirtual(this, kVirtual_Accepts), this, pResource) != 0;
}
u64 GameBancParam::GetNameHashSeed() const { return Calls().stage_name_seed(engine::GetVirtual(this, kVirtual_NameHashSeed), this); }
s32 NamedFlagObject::GetReadyCount() const {
    return Calls().flag_object_count(engine::GetVirtual(this, kVirtual_ReadyCount), this);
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
