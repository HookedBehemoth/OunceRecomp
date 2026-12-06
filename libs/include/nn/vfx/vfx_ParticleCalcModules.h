#pragma once

#include "nn/vfx/vfx_Renderer.h"

namespace nn::vfx {

/// No-op 0x30-byte module (0xb601a23f278390cf, 0xb279c2c6a2f7fcd8).
class NoopModule final : public Module {};

/// PositionAddonModule (0x2b8836ff479e3771, f_8127e9e0 / f_8127ea50).
class PositionAddonModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) override;
    bool HasParticleCalcEvent() const override { return true; }

private:
    const nn::util::Float3* m_pAddonValue = nullptr;
    bool m_IsWorldCoordinates = false;
};

/// SpinModule (0xaf652da5133eac15, f_8127baf0 / f_8127bbb0).
class SpinModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) override;
    bool HasParticleCalcEvent() const override { return true; }

private:
    const f32* m_pSpinSpeed = nullptr;
    const f32* m_pDiffusionSpeed = nullptr;
    s32 m_SpinAxisType = 0;
};

/// CurlNoiseModule (0x4c638ccd5eb30fc3, f_812855a0 / f_81285730).
class CurlNoiseModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) override;
    bool HasParticleCalcEvent() const override { return true; }

private:
    const nn::util::Float3* m_pInfluence = nullptr;
    const f32* m_pNoiseScale = nullptr;
    const nn::util::Float3* m_pSpeed = nullptr;
    const f32* m_pInitialValue = nullptr;
    bool m_IsInterpolationEnabled = false;
    bool m_IsWorldCoordinates = false;
    bool m_IsRandomOffsetEnabled = false;
};

/// WindModule (0x11222c7d4e925cb9, f_81288400 / f_81288500).
class WindModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) override;
    bool HasParticleCalcEvent() const override { return true; }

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
    void OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) override;
    bool HasParticleCalcEvent() const override { return true; }

private:
    const nn::util::Float3* m_pRandomWidth = nullptr;
    const s32* m_pApplyInterval = nullptr;
};

/// SimpleCollisionModule (0x70c8d12622b6f593, f_81289770 / f_81289900 / f_81289930).
class SimpleCollisionModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnAttributeBind(AttributeBindInfo& info) override;
    bool OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) override;
    void OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasAttributeBindEvent() const override { return true; }
    bool HasParticleInitEvent() const override { return true; }
    bool HasParticleCalcEvent() const override { return true; }

private:
    bool m_IsWorldCoordinates = false;
    s32 m_CollisionType = 0;
    const f32* m_pCoordinate = nullptr;
    const f32* m_pBounceRate = nullptr;
    ParticleAttributeRef m_CurrentBounceAttr{};
    s32 m_FollowType = 0;
    s32 m_BounceCount = -1;
    const f32* m_pFriction = nullptr;
};

/// ConvergeModule (0xdd9f04040724b6a4, f_8128c320 / f_8128c460).
class ConvergeModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) override;
    bool HasParticleCalcEvent() const override { return true; }

private:
    const f32* m_pConvergeStrength = nullptr;
    bool m_IsFollowEmitterEnabled = false;
    bool m_IsTargetPositionReferenceEnabled = false;
    const nn::util::Float3* m_pPosition = nullptr;
    s32 m_FollowType = 0;
};

}  // namespace nn::vfx
