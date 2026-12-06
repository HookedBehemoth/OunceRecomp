#include "gsys/gsys_VfxModuleFactory.h"

#include <memory>

#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_System.h"

namespace gsys {
namespace {

u64 ReadTypeId(const char* pData) {
    if (pData == nullptr) return 0;
    return *reinterpret_cast<const u64*>(pData + NN_OFFSETOF(nn::vfx::RendererData, typeId));
}

template <typename T>
T* AllocateFromContext(nn::vfx::InitContext* pContext) {
    if (pContext == nullptr || pContext->pHeap == nullptr) return nullptr;
    void* pMemory = pContext->pHeap->Allocate(sizeof(T), alignof(T));
    return pMemory != nullptr ? std::construct_at(static_cast<T*>(pMemory)) : nullptr;
}

template <typename T, typename Fn>
void CacheOptional(nn::vfx::EmitterOwner* pOwner, const T** ppOut, std::string_view name, Fn find) {
    if (pOwner != nullptr && ppOut != nullptr) {
        (pOwner->*find)(ppOut, name);
    }
}

class CustomNoopModule final : public nn::vfx::Module {};

class CustomModuleResource final : public nn::vfx::ModuleResource {
public:
    nn::vfx::Module* CreateModule(nn::vfx::ModuleCreateInfo& info) override {
        if (info.pContext == nullptr || info.pContext->pHeap == nullptr) return nullptr;
        void* pMemory = info.pContext->pHeap->Allocate(sizeof(CustomNoopModule), alignof(CustomNoopModule));
        return pMemory != nullptr ? std::construct_at(static_cast<CustomNoopModule*>(pMemory)) : nullptr;
    }
    nn::vfx::AlignedSize GetModuleSize() override { return {sizeof(CustomNoopModule), alignof(CustomNoopModule)}; }
};

class CustomRendererLightResource final : public nn::vfx::RendererModuleResource {
public:
    bool Init(const char*, nn::vfx::RendererResourceInitInfo& info) override {
        CacheOptional(info.pOwner, &pLightType, "LightType", &nn::vfx::ValueSource::FindInt);
        CacheOptional(info.pOwner, &pAlphaWaveType, "AlphaFluctuation/WaveType", &nn::vfx::ValueSource::FindInt);
        CacheOptional(info.pOwner, &pRotationType, "ParticleRotationEulerAngles/RotationType",
                      &nn::vfx::ValueSource::FindInt);
        CacheOptional(info.pOwner, &pFluctWaveX, "ParticleRotationEulerAngles/FluctuationWaveTypeX",
                      &nn::vfx::ValueSource::FindInt);
        CacheOptional(info.pOwner, &pFluctWaveY, "ParticleRotationEulerAngles/FluctuationWaveTypeY",
                      &nn::vfx::ValueSource::FindInt);
        CacheOptional(info.pOwner, &pFluctWaveZ, "ParticleRotationEulerAngles/FluctuationWaveTypeZ",
                      &nn::vfx::ValueSource::FindInt);
        CacheOptional(info.pOwner, &pStartChangeDist, "AmplifierStartChangeDist", &nn::vfx::ValueSource::FindFloat);
        CacheOptional(info.pOwner, &pEndChangeDist, "AmplifierEndChangeDist", &nn::vfx::ValueSource::FindFloat);
        CacheOptional(info.pOwner, &pScaleBase, "ParticleScaleBasic/ParticleScaleBaseValue",
                      &nn::vfx::ValueSource::FindFloat);
        CacheOptional(info.pOwner, &pScaleRandom, "ParticleScaleBasic/ParticleScaleRandomness",
                      &nn::vfx::ValueSource::FindFloat);
        return true;
    }

    const s32* pLightType = nullptr;
    const s32* pAlphaWaveType = nullptr;
    const s32* pRotationType = nullptr;
    const s32* pFluctWaveX = nullptr;
    const s32* pFluctWaveY = nullptr;
    const s32* pFluctWaveZ = nullptr;
    const f32* pStartChangeDist = nullptr;
    const f32* pEndChangeDist = nullptr;
    const f32* pScaleBase = nullptr;
    const f32* pScaleRandom = nullptr;
};

class GsysPostRendererResource final : public nn::vfx::RendererModuleResource {
public:
    bool Init(const char*, nn::vfx::RendererResourceInitInfo& info) override {
        CacheOptional(info.pOwner, &pIsZBufferTestEnabled, "RenderSettings/IsZBufferTestEnabled",
                      &nn::vfx::ValueSource::FindBool);
        CacheOptional(info.pOwner, &pZBufferTestPassType, "RenderSettings/ZBufferTestPassType",
                      &nn::vfx::ValueSource::FindInt);
        CacheOptional(info.pOwner, &pIsZBufferWriteEnabled, "RenderSettings/IsZBufferWriteEnabled",
                      &nn::vfx::ValueSource::FindBool);
        CacheOptional(info.pOwner, &pIsBlendEnabled, "RenderSettings/IsBlendEnabled", &nn::vfx::ValueSource::FindBool);
        CacheOptional(info.pOwner, &pBlendType, "RenderSettings/BlendType", &nn::vfx::ValueSource::FindInt);
        CacheOptional(info.pOwner, &pDisplaySurfaceType, "DisplaySurfaceType/DisplaySurfaceType",
                      &nn::vfx::ValueSource::FindInt);
        CacheOptional(info.pOwner, &pDrawPass, "DrawPass/DrawPass", &nn::vfx::ValueSource::FindInt);
        return true;
    }

    const u8* pIsZBufferTestEnabled = nullptr;
    const s32* pZBufferTestPassType = nullptr;
    const u8* pIsZBufferWriteEnabled = nullptr;
    const u8* pIsBlendEnabled = nullptr;
    const s32* pBlendType = nullptr;
    const s32* pDisplaySurfaceType = nullptr;
    const s32* pDrawPass = nullptr;
};

class CustomDrawModuleResource final : public nn::vfx::DrawModuleResource {};

}  // namespace

bool VfxModuleFactory::IsModule(const char* pName) {
    if (DefaultModuleFactory::IsModule(pName)) return true;
    switch (static_cast<CustomModuleKind>(ReadTypeId(pName))) {
        case CustomModuleKind::Custom0:
        case CustomModuleKind::Custom1:
        case CustomModuleKind::Custom2:
        case CustomModuleKind::Custom3:
        case CustomModuleKind::Custom4:
        case CustomModuleKind::Custom5: return true;
        default: return false;
    }
}

nn::vfx::ModuleResource* VfxModuleFactory::CreateModule(nn::vfx::InitContext* pContext, const char* pName,
                                                        nn::vfx::EmitterOwner* pOwner,
                                                        nn::vfx::SystemGpuInfo* pGpuInfo, std::string_view name) {
    if (auto* pBase = DefaultModuleFactory::CreateModule(pContext, pName, pOwner, pGpuInfo, name)) return pBase;
    switch (static_cast<CustomModuleKind>(ReadTypeId(pName))) {
        case CustomModuleKind::Custom0:
        case CustomModuleKind::Custom1:
        case CustomModuleKind::Custom2:
        case CustomModuleKind::Custom3:
        case CustomModuleKind::Custom4:
        case CustomModuleKind::Custom5: return AllocateFromContext<CustomModuleResource>(pContext);
        default: return nullptr;
    }
}

bool VfxModuleFactory::IsRenderer(const char* pName) {
    if (DefaultModuleFactory::IsRenderer(pName)) return true;
    switch (static_cast<CustomRendererKind>(ReadTypeId(pName))) {
        case CustomRendererKind::Light:
        case CustomRendererKind::Volume:
        case CustomRendererKind::RadialBlur:
        case CustomRendererKind::Custom3:
        case CustomRendererKind::Custom4: return true;
        default: return false;
    }
}

nn::vfx::RendererModuleResource* VfxModuleFactory::CreateRenderer(nn::vfx::InitContext* pContext, const char* pName,
                                                                  nn::vfx::SystemGpuInfo* pGpuInfo,
                                                                  std::string_view name) {
    if (auto* pBase = DefaultModuleFactory::CreateRenderer(pContext, pName, pGpuInfo, name)) return pBase;
    switch (static_cast<CustomRendererKind>(ReadTypeId(pName))) {
        case CustomRendererKind::Light:
            return AllocateFromContext<CustomRendererLightResource>(pContext);
        case CustomRendererKind::Volume:
        case CustomRendererKind::RadialBlur:
        case CustomRendererKind::Custom3:
        case CustomRendererKind::Custom4:
            return AllocateFromContext<GsysPostRendererResource>(pContext);
        default: return nullptr;
    }
}

bool VfxModuleFactory::IsDrawModule(const char* pName) {
    if (DefaultModuleFactory::IsDrawModule(pName)) return true;
    return static_cast<CustomDrawModuleKind>(ReadTypeId(pName)) == CustomDrawModuleKind::Custom0;
}

nn::vfx::DrawModuleResource* VfxModuleFactory::CreateDrawModule(nn::vfx::InitContext* pContext, const char* pName,
                                                                  nn::vfx::SystemGpuInfo* pGpuInfo,
                                                                  std::string_view name) {
    if (auto* pBase = DefaultModuleFactory::CreateDrawModule(pContext, pName, pGpuInfo, name)) return pBase;
    if (static_cast<CustomDrawModuleKind>(ReadTypeId(pName)) == CustomDrawModuleKind::Custom0) {
        return AllocateFromContext<CustomDrawModuleResource>(pContext);
    }
    return nullptr;
}

}  // namespace gsys
