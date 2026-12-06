#pragma once

#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Resource.h"

namespace nn::vfx {

/// RandomEmissionPositionResource (0x22a5378f24599759, f_81281fb0): provides radius for EmitterShapePointModule.
struct RandomEmissionPositionResource : public ModuleResource {
    bool Init(const char* pName, ModuleResourceInitInfo& info) override;
    const f32* pRandomPositionRadius = nullptr;
};

/// FadeInResource + FadeInModule (0x7ba960684b0cdee7, f_8127c3d0 / f_8127c7c0).
struct FadeInResource : public ModuleResource {
    bool Init(const char* pName, ModuleResourceInitInfo& info) override;
    const s32* pAlphaFadeInType = nullptr;
    const s32* pScaleFadeInType = nullptr;
    const f32* pFadeInTime = nullptr;
};

class FadeInModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnCalc(f32 step, ModuleCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasCalcEvent() const override { return true; }

private:
    const s32* m_pAlphaFadeInType = nullptr;
    const s32* m_pScaleFadeInType = nullptr;
    const f32* m_pFadeInTime = nullptr;
};

/// GravityResource + GravityModule (0x405aae24d2dfd8f6, f_812812b0 / f_81281e00).
struct GravityResource : public ModuleResource {
    bool Init(const char* pName, ModuleResourceInitInfo& info) override;
    const u8* pIsWorldCoordinates = nullptr;
    const f32* pGravity = nullptr;
    const f32* pAirResistance = nullptr;
    const nn::util::Float3* pGravityDirection = nullptr;
};

class GravityModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasParticleCalcEvent() const override { return true; }

private:
    bool m_IsWorldCoordinates = false;
    const f32* m_pGravity = nullptr;
    const f32* m_pAirResistance = nullptr;
    const nn::util::Float3* m_pGravityDirection = nullptr;
};

/// VelocityDeltaResource + VelocityDeltaModule (0xc2c9da3819ab34fd, f_8128bdb0 / f_8128c070).
struct VelocityDeltaResource : public ModuleResource {
    bool Init(const char* pName, ModuleResourceInitInfo& info) override;
    u64 velocityDeltaId = 0;
};

class VelocityDeltaModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnAttributeBind(AttributeBindInfo& info) override;
    void OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasAttributeBindEvent() const override { return true; }
    bool HasParticleCalcEvent() const override { return true; }

private:
    ParticleAttributeRef m_VelocityDeltaAttr{};
};

/// FluctuationResource + FluctuationModule (0x33ae232530dd08c3, f_81285d90 / f_812868a0).
struct FluctuationResource : public ModuleResource {
    bool Init(const char* pName, ModuleResourceInitInfo& info) override;
    const f32* pFundamentalPeriod = nullptr;
    const u8* pIsAirResistanceEnabled = nullptr;
    const f32* pSpeed = nullptr;
    const f32* pDistribution = nullptr;
    const f32* pNoiseStrength = nullptr;
};

class FluctuationModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasParticleCalcEvent() const override { return true; }

private:
    const f32* m_pSpeed = nullptr;
    const f32* m_pNoiseStrength = nullptr;
};

/// EmissionDivideResource + EmissionDivideModule (0xee0ed1dd361ad654, 0x9e900252014a05de, 0x87e6de52c5f710cf,
/// 0xd4fb8e94c8d9b8b3).
enum class DivideShapeKind : u8 {
    Divide16,
    Divide32,
    Divide64,
    DivideCircle,
};

struct EmissionDivideResource : public ModuleResource {
    bool Init(const char* pName, ModuleResourceInitInfo& info) override;
    bool HasParticleCountChange() const override { return pEmissionType != nullptr && *pEmissionType == 0; }
    bool IsRateIgnored() const override { return pEmissionType != nullptr && *pEmissionType == 0; }
    s32 ChangeMaxParticleCount(const MaxParticleArgs&, s32 count) const override {
        if (pEmissionType != nullptr && *pEmissionType == 0 && pDivisionNum != nullptr) {
            return count * (*pDivisionNum);
        }
        return count;
    }

    const s32* pEmissionType = nullptr;
    const s32* pDivisionNum = nullptr;
};

class EmissionDivideModule : public Module {
public:
    explicit EmissionDivideModule(DivideShapeKind kind = DivideShapeKind::Divide32) : m_Kind(kind) {}
    bool OnStart(ModuleStartInfo& info) override;
    s32 ModifyEmitCount(EmitBatchInfo&, s32 count) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool IsEmissionReplaced() const override { return m_EmissionType == 0; }
    bool HasStartEvent() const override { return true; }
    bool HasEmitCountEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    DivideShapeKind m_Kind = DivideShapeKind::Divide32;
    s32 m_EmissionType = 0;
    s32 m_DivisionNum = 1;
    s32 m_Index = 0;
    const nn::util::Float3* m_pScale = nullptr;
    const f32* m_pRandomRadius = nullptr;
};

template <DivideShapeKind Kind>
class EmissionDivideModuleT final : public EmissionDivideModule {
public:
    EmissionDivideModuleT() : EmissionDivideModule(Kind) {}
};

/// EmitterEventModule (0x59e13f4211f60d0f, f_8127ee20 / f_8127f2c0).
class EmitterEventModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    s32 m_EmissionType = 0;
    const nn::util::Float3* m_pScale = nullptr;
    const f32* m_pRandomOffset = nullptr;
};

/// DefaultDrawModuleResource (0x1d883cc72eced4b8, f_8087cab0).
class DefaultDrawModuleResource final : public DrawModuleResource {};

}  // namespace nn::vfx
