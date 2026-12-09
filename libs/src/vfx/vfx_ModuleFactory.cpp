#include "nn/vfx/vfx_ModuleFactory.h"

#include <memory>

#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterShape.h"
#include "nn/vfx/vfx_ParticleCalcModules.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_StatefulModules.h"
#include "vfx_RendererResources.h"

namespace nn::vfx {
namespace {

u64 ReadTypeId(const char* pData) {
    if (pData == nullptr) return 0;
    return *reinterpret_cast<const u64*>(pData + NN_OFFSETOF(RendererData, typeId));
}

template <typename T>
T* AllocateFromContext(InitContext* pContext) {
    if (pContext == nullptr || pContext->GetHostHeap() == nullptr) return nullptr;
    void* pMemory = pContext->GetHostHeap()->Allocate(sizeof(T), alignof(T));
    return pMemory != nullptr ? std::construct_at(static_cast<T*>(pMemory)) : nullptr;
}

// f_8128ab40: in the emitter's memory when it gives some, then set up (Module::Init); null when that fails
template <typename T>
T* AllocateModuleFromInfo(ModuleResource& resource, ModuleCreateInfo& info) {
    void* pMemory = nullptr;
    if (info.pAllocator != nullptr) {
        pMemory = info.pAllocator->Allocate(sizeof(T), alignof(T));
    } else if (info.pContext != nullptr && info.pContext->GetHostSetHeap() != nullptr) {
        pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(T), alignof(T));
    }
    if (pMemory == nullptr) return nullptr;
    T* pModule = std::construct_at(static_cast<T*>(pMemory));
    return pModule->Init(resource, info) ? pModule : nullptr;
}

template <typename ResourceBase, typename ModuleType>
class TypedModuleResource final : public ResourceBase {
public:
    Module* CreateModule(ModuleCreateInfo& info) override { return AllocateModuleFromInfo<ModuleType>(*this, info); }
    AlignedSize GetModuleSize() override { return {sizeof(ModuleType), alignof(ModuleType)}; }
};

// The particle renderer's resource and what makes its renderers
class ParticleRendererResource final : public ParticleResource {
public:
    // f_81290550: the renderer, in the emitter's memory when it gives some
    Renderer* CreateRenderer(RendererCreateInfo& info) override {
        void* pMemory = nullptr;
        if (info.pAllocator == nullptr) {
            pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(ParticleRenderer), alignof(ParticleRenderer));
        } else {
            const AlignedSize size = GetRendererSize();
            pMemory = info.pAllocator->Allocate(size.size, size.alignment);
        }
        if (pMemory == nullptr) return nullptr;
        ParticleRenderer* pRenderer = std::construct_at(static_cast<ParticleRenderer*>(pMemory));
        return pRenderer->Init(*this, info) ? pRenderer : nullptr;
    }
    // vfx_particle_renderer_res_init: its record is the name the factory was given
    bool Init(const char* pName, RendererResourceInitInfo& info) override {
        return ParticleResource::Init(*reinterpret_cast<const RendererData*>(pName), info);
    }
    AlignedSize GetRendererSize() override { return {sizeof(ParticleRenderer), alignof(ParticleRenderer)}; }   // f_81290530
};

}  // namespace

bool DefaultModuleFactory::IsModule(const char* pName) {
    switch (static_cast<ModuleKind>(ReadTypeId(pName))) {
        case ModuleKind::Wind:
        case ModuleKind::Magnet:
        case ModuleKind::Unnamed219e:
        case ModuleKind::RandomEmissionPosition:
        case ModuleKind::PositionAddon:
        case ModuleKind::RandomPosition:
        case ModuleKind::GpuNoise:
        case ModuleKind::EmitterShapeBoxSurface:
        case ModuleKind::Vfx2Physics:
        case ModuleKind::Randomness:
        case ModuleKind::FadeOut:
        case ModuleKind::CurlNoise:
        case ModuleKind::EmitterShapeCylinder:
        case ModuleKind::EmitterShapeSphereFill:
        case ModuleKind::EmitterShapeMesh:
        case ModuleKind::SimpleCollision:
        case ModuleKind::EmitterShapeBoxFill:
        case ModuleKind::FadeIn:
        case ModuleKind::EmitterDivide64:
        case ModuleKind::ParticleLifetime:
        case ModuleKind::EmitterShapeDisc:
        case ModuleKind::EmitterShapeSphere:
        case ModuleKind::EmitterShapeCircleFill:
        case ModuleKind::EmitterDivide16:
        case ModuleKind::EmitterShapeBox:
        case ModuleKind::EmissionDistanceBased:
        case ModuleKind::Spin:
        case ModuleKind::Noop:
        case ModuleKind::EmitterShapePoint:
        case ModuleKind::EmitterMatrixPerParticle:
        case ModuleKind::VelocityDelta:
        case ModuleKind::InitialVelocitySetting:
        case ModuleKind::EmissionTimeBased:
        case ModuleKind::EmitterShapeCircle:
        case ModuleKind::EmitterDivideCircle:
        case ModuleKind::Converge:
        case ModuleKind::EmitterDivide32:
        case ModuleKind::EmitterShapeLine:
        case ModuleKind::InheritEmitterVelocity: return true;
        default: return false;
    }
}

ModuleResource* DefaultModuleFactory::CreateModule(InitContext* pContext, const char* pName, EmitterOwner*,
                                                   SystemGpuInfo*, std::string_view) {
    switch (static_cast<ModuleKind>(ReadTypeId(pName))) {
        case ModuleKind::Wind:
            return AllocateFromContext<TypedModuleResource<ModuleResource, WindModule>>(pContext);
        case ModuleKind::Magnet:
            return AllocateFromContext<TypedModuleResource<ModuleResource, MagnetModule>>(pContext);
        case ModuleKind::Unnamed219e:
            return AllocateFromContext<TypedModuleResource<EmissionDistanceBasedResource, EmissionDistanceBasedModule>>(
                pContext);
        case ModuleKind::RandomEmissionPosition:
            return AllocateFromContext<TypedModuleResource<RandomEmissionPositionResource, EmitterShapePointModule>>(
                pContext);
        case ModuleKind::PositionAddon:
            return AllocateFromContext<TypedModuleResource<ModuleResource, PositionAddonModule>>(pContext);
        case ModuleKind::RandomPosition:
            return AllocateFromContext<TypedModuleResource<ModuleResource, RandomPositionModule>>(pContext);
        case ModuleKind::GpuNoise:
            return AllocateFromContext<TypedModuleResource<GpuNoiseResource, GpuNoiseModule>>(pContext);
        case ModuleKind::EmitterShapeBoxSurface:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeBoxSurfaceModule>>(pContext);
        case ModuleKind::Vfx2Physics:
            return AllocateFromContext<TypedModuleResource<Vfx2PhysicsResource, Vfx2PhysicsModule>>(pContext);
        case ModuleKind::Randomness:
            return AllocateFromContext<TypedModuleResource<RandomnessResource, RandomnessModule>>(pContext);
        case ModuleKind::FadeOut:
            return AllocateFromContext<TypedModuleResource<FadeOutResource, FadeOutModule>>(pContext);
        case ModuleKind::CurlNoise:
            return AllocateFromContext<TypedModuleResource<ModuleResource, CurlNoiseModule>>(pContext);
        case ModuleKind::EmitterShapeCylinder:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeCylinderModule>>(pContext);
        case ModuleKind::EmitterShapeSphereFill:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeSphereFillModule>>(pContext);
        case ModuleKind::EmitterShapeMesh:
            return AllocateFromContext<TypedModuleResource<EmitterShapeMeshResource, EmitterShapeMeshModule>>(pContext);
        case ModuleKind::SimpleCollision:
            return AllocateFromContext<TypedModuleResource<ModuleResource, SimpleCollisionModule>>(pContext);
        case ModuleKind::EmitterShapeBoxFill:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeBoxFillModule>>(pContext);
        case ModuleKind::FadeIn:
            return AllocateFromContext<TypedModuleResource<FadeInResource, FadeInModule>>(pContext);
        case ModuleKind::EmitterDivide16:
            return AllocateFromContext<TypedModuleResource<EmitterDivide16Resource, EmitterDivide16Module>>(pContext);
        case ModuleKind::EmitterDivide32:
            return AllocateFromContext<TypedModuleResource<EmitterDivide32Resource, EmitterDivide32Module>>(pContext);
        case ModuleKind::EmitterDivide64:
            return AllocateFromContext<TypedModuleResource<EmitterDivide64Resource, EmitterDivide64Module>>(pContext);
        case ModuleKind::EmitterDivideCircle:
            return AllocateFromContext<TypedModuleResource<EmitterDivideCircleResource, EmitterDivideCircleModule>>(pContext);
        case ModuleKind::ParticleLifetime:
            return AllocateFromContext<TypedModuleResource<LifetimeResource, LifetimeModule>>(pContext);
        case ModuleKind::EmitterShapeDisc:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeDiscModule>>(pContext);
        case ModuleKind::EmitterShapeSphere:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeSphereModule>>(pContext);
        case ModuleKind::EmitterShapeCircleFill:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeCircleFillModule>>(pContext);
        case ModuleKind::EmitterShapeBox:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeBoxModule>>(pContext);
        case ModuleKind::EmissionDistanceBased:
            return AllocateFromContext<TypedModuleResource<EmissionDistanceBasedResource, EmissionDistanceBasedModule>>(
                pContext);
        case ModuleKind::Spin:
            return AllocateFromContext<TypedModuleResource<ModuleResource, SpinModule>>(pContext);
        case ModuleKind::Noop:
        case ModuleKind::EmitterShapePoint:
            return AllocateFromContext<TypedModuleResource<ModuleResource, NoopModule>>(pContext);
        case ModuleKind::EmitterMatrixPerParticle:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterMatrixPerParticleModule>>(pContext);
        case ModuleKind::VelocityDelta:
            return AllocateFromContext<TypedModuleResource<VelocityDeltaResource, VelocityDeltaModule>>(pContext);
        case ModuleKind::InitialVelocitySetting:
            return AllocateFromContext<TypedModuleResource<StartingVelocityResource, StartingVelocityModule>>(pContext);
        case ModuleKind::EmissionTimeBased:
            return AllocateFromContext<TypedModuleResource<EmissionTimeBasedResource, EmissionTimeBasedModule>>(
                pContext);
        case ModuleKind::EmitterShapeCircle:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeCircleModule>>(pContext);
        case ModuleKind::Converge:
            return AllocateFromContext<TypedModuleResource<ModuleResource, ConvergeModule>>(pContext);
        case ModuleKind::EmitterShapeLine:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeLineModule>>(pContext);
        case ModuleKind::InheritEmitterVelocity:
            return AllocateFromContext<TypedModuleResource<InheritVelocityResource, InheritVelocityModule>>(pContext);
        default: return nullptr;
    }
}

bool DefaultModuleFactory::IsRenderer(const char* pName) {
    switch (static_cast<RendererKind>(ReadTypeId(pName))) {
        case RendererKind::Particle:
        case RendererKind::StripeA:
        case RendererKind::StripeB:
        case RendererKind::StripeC: return true;
        default: return false;
    }
}

RendererResource* DefaultModuleFactory::CreateRenderer(InitContext* pContext, const char* pName,
                                                             SystemGpuInfo*, std::string_view) {
    switch (static_cast<RendererKind>(ReadTypeId(pName))) {
        case RendererKind::Particle: return AllocateFromContext<ParticleRendererResource>(pContext);
        case RendererKind::StripeA: return AllocateFromContext<StripeAResource>(pContext);
        case RendererKind::StripeB: return AllocateFromContext<StripeB2Resource>(pContext);
        case RendererKind::StripeC: return AllocateFromContext<StripeCResource>(pContext);
        default: return nullptr;
    }
}

bool DefaultModuleFactory::IsDrawModule(const char* pName) {
    return static_cast<DrawModuleKind>(ReadTypeId(pName)) == DrawModuleKind::Default;
}

DrawModuleResource* DefaultModuleFactory::CreateDrawModule(InitContext* pContext, const char* pName, SystemGpuInfo*,
                                                           std::string_view) {
    if (static_cast<DrawModuleKind>(ReadTypeId(pName)) == DrawModuleKind::Default) {
        return AllocateFromContext<DefaultDrawModuleResource>(pContext);
    }
    return nullptr;
}

}  // namespace nn::vfx
