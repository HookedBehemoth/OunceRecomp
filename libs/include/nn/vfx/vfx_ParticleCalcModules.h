#pragma once

#include "nn/vfx/vfx_Renderer.h"

namespace nn::vfx {

/// No-op 0x30-byte module (0xb601a23f278390cf, 0xb279c2c6a2f7fcd8).
class NoopModule final : public Module {};

/// Magnet (0x1b8422e5e27fa8d0): pulls the velocity toward a target, on the axes it is enabled for. OnStart f_81284e90,
/// OnParticlePreCalc f_81285040 (0x48 bytes)
class MagnetModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticlePreCalc(f32 step, ParticleAccessor& particle, ParticlePreCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasParticlePreCalcEvent() const override { return true; }

private:
    const f32* m_pMagneticForce = nullptr;          // +0x30
    const nn::util::Float3* m_pPosition = nullptr;  // +0x38: the target, unless the set's is used
    u8 m_IsAxisXEnabled = 0;                        // +0x40
    u8 m_IsAxisYEnabled = 0;
    u8 m_IsAxisZEnabled = 0;
    u8 m_IsTargetPositionReferenceEnabled = 0;      // +0x43: the set's target (EmitterSet::GetVector330)
    u8 m_IsFollowEmitterEnabled = 0;                // +0x44

    friend struct MagnetLayoutAssert;
};

struct MagnetLayoutAssert {
    static_assert(NN_OFFSETOF(MagnetModule, m_pMagneticForce) == 0x30);
    static_assert(NN_OFFSETOF(MagnetModule, m_IsAxisXEnabled) == 0x40);
    static_assert(NN_OFFSETOF(MagnetModule, m_IsFollowEmitterEnabled) == 0x44);
    static_assert(sizeof(MagnetModule) == 0x48);
};

/// PositionAddonModule (0x2b8836ff479e3771, f_8127e9e0 / f_8127ea50).
class PositionAddonModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticlePreCalc(f32 step, ParticleAccessor& particle, ParticlePreCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasParticlePreCalcEvent() const override { return true; }

private:
    const nn::util::Float3* m_pAddonValue = nullptr;
    bool m_IsWorldCoordinates = false;
};

/// SpinModule (0xaf652da5133eac15, f_8127baf0 / f_8127bbb0).
class SpinModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticlePreCalc(f32 step, ParticleAccessor& particle, ParticlePreCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasParticlePreCalcEvent() const override { return true; }

private:
    const f32* m_pSpinSpeed = nullptr;
    const f32* m_pDiffusionSpeed = nullptr;
    s32 m_SpinAxisType = 0;
};

/// CurlNoise (0x4c638ccd5eb30fc3): pushes the velocity by a baked noise field (engine::pCurlNoiseTable). OnStart
/// f_812855a0, OnParticlePreCalc f_81285730
class CurlNoiseModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticlePreCalc(f32 step, ParticleAccessor& particle, ParticlePreCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasParticlePreCalcEvent() const override { return true; }

private:
    const nn::util::Float3* m_pInfluence = nullptr;   // +0x30: CurlNoiseInfluence
    const f32* m_pScale = nullptr;                    // +0x38: CurlNoiseScale
    const nn::util::Float3* m_pSpeed = nullptr;       // +0x40
    const f32* m_pInitialValue = nullptr;             // +0x48
    u8 m_IsInterpolationEnabled = 0;                  // +0x50
    u8 m_IsWorldCoordinates = 0;                      // +0x51
    u8 m_IsRandomOffsetEnabled = 0;                   // +0x52

    friend struct CurlNoiseLayoutAssert;
};

struct CurlNoiseLayoutAssert {
    static_assert(NN_OFFSETOF(CurlNoiseModule, m_pInfluence) == 0x30);
    static_assert(NN_OFFSETOF(CurlNoiseModule, m_pInitialValue) == 0x48);
    static_assert(NN_OFFSETOF(CurlNoiseModule, m_IsRandomOffsetEnabled) == 0x52);
};

/// WindModule (0x11222c7d4e925cb9, f_81288400 / f_81288500).
class WindModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticlePreCalc(f32 step, ParticleAccessor& particle, ParticlePreCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasParticlePreCalcEvent() const override { return true; }

private:
    const f32* m_pWindImpact = nullptr;
    const f32* m_pRandomImpact = nullptr;
    const f32* m_pTimeToReachMaxSpeed = nullptr;
    s32 m_FollowType = 0;
};

/// RandomPositionModule (0x2dd50f60a9abeccc, f_812893c0 / f_81289430).
class RandomPositionModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticlePreCalc(f32 step, ParticleAccessor& particle, ParticlePreCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasParticlePreCalcEvent() const override { return true; }

private:
    const nn::util::Float3* m_pRandomWidth = nullptr;
    const s32* m_pApplyInterval = nullptr;
};

/// SimpleCollisionModule (0x70c8d12622b6f593, f_81289770 / f_81289900 / f_81289930).
class SimpleCollisionModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    bool OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) override;
    void OnParticlePreCalc(f32 step, ParticleAccessor& particle, ParticlePreCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasParticleInitEvent() const override { return true; }
    bool HasParticlePreCalcEvent() const override { return true; }

private:
    bool m_IsWorldCoordinates = false;
    s32 m_CollisionType = 0;
    const f32* m_pCoordinate = nullptr;
    const f32* m_pBounceRate = nullptr;
    ParticleAttributeRef m_CurrentBounceAttr{};
    s32 m_BounceCount = -1;
    const f32* m_pFriction = nullptr;
};

/// ConvergeModule (0xdd9f04040724b6a4, f_8128c320 / f_8128c460).
class ConvergeModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticlePreCalc(f32 step, ParticleAccessor& particle, ParticlePreCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasParticlePreCalcEvent() const override { return true; }

private:
    const f32* m_pConvergeStrength = nullptr;
    bool m_IsFollowEmitterEnabled = false;
    bool m_IsTargetPositionReferenceEnabled = false;
    const nn::util::Float3* m_pPosition = nullptr;
    s32 m_FollowType = 0;
};

}  // namespace nn::vfx
