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
    if (pContext == nullptr || pContext->pHeap == nullptr) return nullptr;
    void* pMemory = pContext->pHeap->Allocate(sizeof(T), alignof(T));
    return pMemory != nullptr ? std::construct_at(static_cast<T*>(pMemory)) : nullptr;
}

template <typename T>
T* AllocateModuleFromInfo(ModuleCreateInfo& info) {
    void* pMemory = nullptr;
    if (info.pAllocator != nullptr) {
        pMemory = info.pAllocator->Allocate(sizeof(T), alignof(T));
    } else if (info.pContext != nullptr && info.pContext->pSetHeap != nullptr) {
        pMemory = info.pContext->pSetHeap->Allocate(sizeof(T), alignof(T));
    }
    return pMemory != nullptr ? std::construct_at(static_cast<T*>(pMemory)) : nullptr;
}

template <typename ResourceBase, typename ModuleType>
class TypedModuleResource final : public ResourceBase {
public:
    Module* CreateModule(ModuleCreateInfo& info) override { return AllocateModuleFromInfo<ModuleType>(info); }
    AlignedSize GetModuleSize() override { return {sizeof(ModuleType), alignof(ModuleType)}; }
};

class ParticleRendererModuleResource final : public RendererModuleResource {
public:
    Renderer* CreateRenderer(RendererCreateInfo& info) override {
        void* pMemory = nullptr;
        if (info.pAllocator != nullptr) {
            pMemory = info.pAllocator->Allocate(sizeof(ParticleRenderer), alignof(ParticleRenderer));
        } else if (info.pContext != nullptr && info.pContext->pSetHeap != nullptr) {
            pMemory = info.pContext->pSetHeap->Allocate(sizeof(ParticleRenderer), alignof(ParticleRenderer));
        }
        return pMemory != nullptr ? std::construct_at(static_cast<ParticleRenderer*>(pMemory)) : nullptr;
    }

    AlignedSize GetRendererSize() override { return {sizeof(ParticleRenderer), alignof(ParticleRenderer)}; }
};

class StripeRendererModuleResource final : public RendererModuleResource {
public:
    explicit StripeRendererModuleResource(RendererKind kind) : m_Kind(kind) {}

    AlignedSize GetGpuMemorySize() override { return m_GpuMemorySize; }

    void SetGpuMemorySize(AlignedSize size) { m_GpuMemorySize = size; }
    RendererKind GetKind() const { return m_Kind; }

private:
    RendererKind m_Kind;
    AlignedSize m_GpuMemorySize{};
};

}  // namespace

bool DefaultModuleFactory::IsModule(const char* pName) {
    switch (static_cast<ModuleKind>(ReadTypeId(pName))) {
        case ModuleKind::Wind:
        case ModuleKind::Physics:
        case ModuleKind::EmissionDistanceBased:
        case ModuleKind::RandomEmissionPosition:
        case ModuleKind::PositionAddon:
        case ModuleKind::RandomPosition:
        case ModuleKind::Fluctuation:
        case ModuleKind::EmitterShapeBoxSurface:
        case ModuleKind::Gravity:
        case ModuleKind::Random2:
        case ModuleKind::Lifetime:
        case ModuleKind::CurlNoise:
        case ModuleKind::EmitterShapeCylinder:
        case ModuleKind::EmitterShapeSphereFill:
        case ModuleKind::EmitterEvent:
        case ModuleKind::SimpleCollision:
        case ModuleKind::EmitterShapeBoxFill:
        case ModuleKind::FadeIn:
        case ModuleKind::EmitterDivide64:
        case ModuleKind::Randomness:
        case ModuleKind::EmitterShapeDisc:
        case ModuleKind::EmitterShapeSphere:
        case ModuleKind::EmitterShapeCircleFill:
        case ModuleKind::EmitterDivide16:
        case ModuleKind::EmitterShapeBox:
        case ModuleKind::InheritVelocity:
        case ModuleKind::Spin:
        case ModuleKind::Noop:
        case ModuleKind::EmitterShapePoint:
        case ModuleKind::EmitterMatrixPerParticle:
        case ModuleKind::VelocityDelta:
        case ModuleKind::EmissionTimeBased:
        case ModuleKind::EmissionTimeBased2:
        case ModuleKind::EmitterShapeCircle:
        case ModuleKind::EmitterDivideCircle:
        case ModuleKind::Converge:
        case ModuleKind::EmitterDivide32:
        case ModuleKind::EmitterShapeLine:
        case ModuleKind::StartingVelocity: return true;
        default: return false;
    }
}

ModuleResource* DefaultModuleFactory::CreateModule(InitContext* pContext, const char* pName, EmitterOwner*,
                                                   SystemGpuInfo*, std::string_view) {
    switch (static_cast<ModuleKind>(ReadTypeId(pName))) {
        case ModuleKind::Wind:
            return AllocateFromContext<TypedModuleResource<ModuleResource, WindModule>>(pContext);
        case ModuleKind::Physics:
            return AllocateFromContext<TypedModuleResource<ModuleResource, PhysicsModule>>(pContext);
        case ModuleKind::EmissionDistanceBased:
            return AllocateFromContext<TypedModuleResource<EmissionDistanceBasedResource, EmissionDistanceBasedModule>>(
                pContext);
        case ModuleKind::RandomEmissionPosition:
            return AllocateFromContext<TypedModuleResource<RandomEmissionPositionResource, EmitterShapePointModule>>(
                pContext);
        case ModuleKind::PositionAddon:
            return AllocateFromContext<TypedModuleResource<ModuleResource, PositionAddonModule>>(pContext);
        case ModuleKind::RandomPosition:
            return AllocateFromContext<TypedModuleResource<ModuleResource, RandomPositionModule>>(pContext);
        case ModuleKind::Fluctuation:
            return AllocateFromContext<TypedModuleResource<FluctuationResource, FluctuationModule>>(pContext);
        case ModuleKind::EmitterShapeBoxSurface:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeBoxSurfaceModule>>(pContext);
        case ModuleKind::Gravity:
            return AllocateFromContext<TypedModuleResource<GravityResource, GravityModule>>(pContext);
        case ModuleKind::Random2:
            return AllocateFromContext<TypedModuleResource<RandomnessResource, RandomnessModule>>(pContext);
        case ModuleKind::Lifetime:
            return AllocateFromContext<TypedModuleResource<LifetimeResource, LifetimeModule>>(pContext);
        case ModuleKind::CurlNoise:
            return AllocateFromContext<TypedModuleResource<ModuleResource, CurlNoiseModule>>(pContext);
        case ModuleKind::EmitterShapeCylinder:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeCylinderModule>>(pContext);
        case ModuleKind::EmitterShapeSphereFill:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeSphereFillModule>>(pContext);
        case ModuleKind::EmitterEvent:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterEventModule>>(pContext);
        case ModuleKind::SimpleCollision:
            return AllocateFromContext<TypedModuleResource<ModuleResource, SimpleCollisionModule>>(pContext);
        case ModuleKind::EmitterShapeBoxFill:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeBoxFillModule>>(pContext);
        case ModuleKind::FadeIn:
            return AllocateFromContext<TypedModuleResource<FadeInResource, FadeInModule>>(pContext);
        case ModuleKind::EmitterDivide16:
            return AllocateFromContext<
                TypedModuleResource<EmissionDivideResource, EmissionDivideModuleT<DivideShapeKind::Divide16>>>(
                pContext);
        case ModuleKind::EmitterDivide32:
            return AllocateFromContext<
                TypedModuleResource<EmissionDivideResource, EmissionDivideModuleT<DivideShapeKind::Divide32>>>(
                pContext);
        case ModuleKind::EmitterDivide64:
            return AllocateFromContext<
                TypedModuleResource<EmissionDivideResource, EmissionDivideModuleT<DivideShapeKind::Divide64>>>(
                pContext);
        case ModuleKind::EmitterDivideCircle:
            return AllocateFromContext<
                TypedModuleResource<EmissionDivideResource, EmissionDivideModuleT<DivideShapeKind::DivideCircle>>>(
                pContext);
        case ModuleKind::Randomness:
            return AllocateFromContext<TypedModuleResource<RandomnessResource, RandomnessModule>>(pContext);
        case ModuleKind::EmitterShapeDisc:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeDiscModule>>(pContext);
        case ModuleKind::EmitterShapeSphere:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeSphereModule>>(pContext);
        case ModuleKind::EmitterShapeCircleFill:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeCircleFillModule>>(pContext);
        case ModuleKind::EmitterShapeBox:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeBoxModule>>(pContext);
        case ModuleKind::InheritVelocity:
            return AllocateFromContext<TypedModuleResource<InheritVelocityResource, InheritVelocityModule>>(pContext);
        case ModuleKind::Spin:
            return AllocateFromContext<TypedModuleResource<ModuleResource, SpinModule>>(pContext);
        case ModuleKind::Noop:
        case ModuleKind::EmitterShapePoint:
            return AllocateFromContext<TypedModuleResource<ModuleResource, NoopModule>>(pContext);
        case ModuleKind::EmitterMatrixPerParticle:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterMatrixPerParticleModule>>(pContext);
        case ModuleKind::VelocityDelta:
            return AllocateFromContext<TypedModuleResource<VelocityDeltaResource, VelocityDeltaModule>>(pContext);
        case ModuleKind::EmissionTimeBased:
        case ModuleKind::EmissionTimeBased2:
            return AllocateFromContext<TypedModuleResource<EmissionTimeBasedResource, EmissionTimeBasedModule>>(
                pContext);
        case ModuleKind::EmitterShapeCircle:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeCircleModule>>(pContext);
        case ModuleKind::Converge:
            return AllocateFromContext<TypedModuleResource<ModuleResource, ConvergeModule>>(pContext);
        case ModuleKind::EmitterShapeLine:
            return AllocateFromContext<TypedModuleResource<ModuleResource, EmitterShapeLineModule>>(pContext);
        case ModuleKind::StartingVelocity:
            return AllocateFromContext<TypedModuleResource<StartingVelocityResource, StartingVelocityModule>>(pContext);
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

RendererModuleResource* DefaultModuleFactory::CreateRenderer(InitContext* pContext, const char* pName,
                                                             SystemGpuInfo*, std::string_view) {
    switch (static_cast<RendererKind>(ReadTypeId(pName))) {
        case RendererKind::Particle: return AllocateFromContext<ParticleRendererModuleResource>(pContext);
        case RendererKind::StripeA:
        case RendererKind::StripeB:
        case RendererKind::StripeC: {
            if (pContext == nullptr || pContext->pHeap == nullptr) return nullptr;
            void* pMemory = pContext->pHeap->Allocate(sizeof(StripeRendererModuleResource),
                                                      alignof(StripeRendererModuleResource));
            return pMemory != nullptr ? std::construct_at(static_cast<StripeRendererModuleResource*>(pMemory),
                                                          static_cast<RendererKind>(ReadTypeId(pName)))
                                      : nullptr;
        }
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
