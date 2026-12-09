#include "gsys/gsys_VfxModuleFactory.h"

#include <cstring>
#include <memory>

#include "gsys/gsys_VfxBlurModule.h"
#include "gsys/gsys_VfxLightRenderer.h"

#include <memory>

#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Renderer.h"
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
    if (pContext == nullptr || pContext->GetHostHeap() == nullptr) return nullptr;
    void* pMemory = pContext->GetHostHeap()->Allocate(sizeof(T), alignof(T));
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
        if (info.pContext == nullptr || info.pContext->GetHostHeap() == nullptr) return nullptr;
        void* pMemory = info.pContext->GetHostHeap()->Allocate(sizeof(CustomNoopModule), alignof(CustomNoopModule));
        if (pMemory == nullptr) return nullptr;
        CustomNoopModule* pModule = std::construct_at(static_cast<CustomNoopModule*>(pMemory));
        return pModule->Init(*this, info) ? pModule : nullptr;
    }
    nn::vfx::AlignedSize GetModuleSize() override { return {sizeof(CustomNoopModule), alignof(CustomNoopModule)}; }
};

// Custom4's module resource: the base's, which makes no module (f_8087d550)
class BaseModuleResource final : public nn::vfx::ModuleResource {};

// Custom3's and Custom4's renderer resources (vtables g_84b3e3b0, g_84b3c458): the base's Init and Finalize
class BaseRendererResource : public nn::vfx::ShaderResourceBase {
public:
    using nn::vfx::RendererResource::Init;
    bool Init(const char* pName, nn::vfx::RendererResourceInitInfo& info) override {   // f_8087fec0
        return InitModules(*reinterpret_cast<const nn::vfx::RendererData*>(pName), info);
    }
    void Finalize(const nn::vfx::RendererFinalizeInfo& info) override { FinalizeModules(info); }   // f_8087fa20
};

// Custom3's renderer (vtable g_84b3e778): the base's, which draws nothing
class Custom3Renderer final : public nn::vfx::Renderer {};

class Custom3RendererResource final : public BaseRendererResource {
public:
    nn::vfx::AlignedSize GetRendererSize() override { return {sizeof(Custom3Renderer), 8}; }   // f_82becd90
    // f_82becdb0: in the emitter's memory, else from the sets' heap
    nn::vfx::Renderer* CreateRenderer(nn::vfx::RendererCreateInfo& info) override {
        void* pMemory = nullptr;
        if (info.pAllocator != nullptr) {
            const nn::vfx::AlignedSize size = GetRendererSize();
            pMemory = info.pAllocator->Allocate(size.size, size.alignment);
        } else {
            pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(Custom3Renderer), 8);
        }
        if (pMemory == nullptr) return nullptr;
        std::memset(pMemory, 0, sizeof(Custom3Renderer));
        Custom3Renderer* pRenderer = std::construct_at(static_cast<Custom3Renderer*>(pMemory));
        return pRenderer->Init(*this, info) ? pRenderer : nullptr;
    }
};
static_assert(sizeof(Custom3Renderer) == 0x1a0);

// Custom4's resource: its renderer (f_82be97b0, a game object per particle, 0x1c0 bytes) is not in libs, so it makes
// none
class Custom4RendererResource final : public BaseRendererResource {};

class GsysPostRendererResource final : public nn::vfx::RendererResource {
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

// The blur module's resource (vtable g_84b3f600): made initialised
class BlurDrawModuleResource final : public nn::vfx::DrawModuleResource {
public:
    nn::vfx::DrawModule* CreateModule(nn::vfx::DrawModuleCreateInfo& info) override;   // f_80ba1070

private:
    u8 m_IsInitialized = 1;   // +0x18 (f_8087c970)
};
static_assert(sizeof(BlurDrawModuleResource) == 0x20);

}  // namespace

nn::vfx::DrawModule* BlurDrawModuleResource::CreateModule(nn::vfx::DrawModuleCreateInfo& info) {
    void* pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(VfxBlurDrawModule), 8);
    if (pMemory == nullptr) return nullptr;
    VfxBlurDrawModule* pModule = std::construct_at(static_cast<VfxBlurDrawModule*>(pMemory));
    pModule->Init(this, info);
    return pModule;
}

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
        case CustomModuleKind::Custom5: return AllocateFromContext<CustomModuleResource>(pContext);
        case CustomModuleKind::Custom4: return AllocateFromContext<BaseModuleResource>(pContext);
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

nn::vfx::RendererResource* VfxModuleFactory::CreateRenderer(nn::vfx::InitContext* pContext, const char* pName,
                                                                  nn::vfx::SystemGpuInfo* pGpuInfo,
                                                                  std::string_view name) {
    if (auto* pBase = DefaultModuleFactory::CreateRenderer(pContext, pName, pGpuInfo, name)) return pBase;
    switch (static_cast<CustomRendererKind>(ReadTypeId(pName))) {
        case CustomRendererKind::Light:
            return CreateVfxLightResource(pContext);
        case CustomRendererKind::Volume:
        case CustomRendererKind::RadialBlur:
            return AllocateFromContext<GsysPostRendererResource>(pContext);
        case CustomRendererKind::Custom3:
            return AllocateFromContext<Custom3RendererResource>(pContext);
        case CustomRendererKind::Custom4:
            return AllocateFromContext<Custom4RendererResource>(pContext);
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
        return AllocateFromContext<BlurDrawModuleResource>(pContext);
    }
    return nullptr;
}

}  // namespace gsys
