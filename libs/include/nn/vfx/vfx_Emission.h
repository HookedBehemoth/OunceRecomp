#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/vfx/vfx_Random.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {

/// The particle a value per particle is read for (a curve over the particle's age or life). The engine passes the
/// module or renderer that asks and the particle's index; their particle readers are their emitter's.
struct ChannelParticle {
    const Emitter* pEmitter = nullptr;
    s32 index = 0;
};

/// An animated integer
class IntChannel {
public:
    struct Args {
        const Module* pModule = nullptr;
        s32 particleIndex = 0;
    };
    /// f_812c9aa0 (vfx_Curve.cpp, for the ways the game's effect files use): a curve per particle reads the module's
    /// emitter's particle
    s32 Evaluate(const Args& args) const;

private:
    ChannelAnimation m_Animation{};
};

// What a module finds an animated value with: the smallest and largest it gets, and how it is computed
// (f_812c5d80, f_812c5fb0, f_812c6510)
struct FloatChannelRef {
    f32 range[2] = {};
    const ChannelAnimation* pAnimation = nullptr;

    /// Its value now (f_812c6660; vfx_Curve.cpp, for the ways the game's effect files use)
    f32 Evaluate() const;
    /// The same for a particle: a curve over its age or life reads its values
    f32 Evaluate(const ChannelParticle& particle) const;
};
struct Float3ChannelRef {
    nn::util::Float3 range[2] = {};
    const ChannelAnimation* pAnimation = nullptr;

    /// Its value now (f_812c8760; vfx_Curve.cpp, for the ways the game's effect files use)
    nn::util::Float3 Evaluate() const;
    /// The same for a particle: a curve over its age or life, or a pick by its random number, reads its values
    nn::util::Float3 Evaluate(const ChannelParticle& particle) const;
};
struct Float2ChannelRef {
    nn::util::Float2 range[2] = {};
    const ChannelAnimation* pAnimation = nullptr;

    /// Its value now (f_812c7610; vfx_Curve.cpp, for the ways the game's effect files use)
    nn::util::Float2 Evaluate() const;
    /// The same for a particle: a curve over its age or life reads its values
    nn::util::Float2 Evaluate(const ChannelParticle& particle) const;
};
static_assert(sizeof(Float2ChannelRef) == 0x18);
struct IntChannelRef {
    s32 range[2] = {};
    const IntChannel* pChannel = nullptr;
};
static_assert(sizeof(Float3ChannelRef) == 0x20);

/// What a module emits a batch with (Emitter::EmitParticles)
struct EmitInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    Random* pRandom = nullptr;
    u64 userData = 0;
    s32 core = 0;
    u32 reserved2c = 0;
    nn::util::MatrixColumnMajor4x3f setMatrix{};       // +0x30
    nn::util::MatrixColumnMajor4x3f emitterMatrix{};   // +0x70: the emitter's matrix in its set
};
static_assert(NN_OFFSETOF(EmitInfo, setMatrix) == 0x30);
static_assert(sizeof(EmitInfo) == 0xb0);

/// The batch events' arguments
struct EmitBatchInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    Random* pRandom = nullptr;
    u64 userData = 0;
    s32 core = 0;
    u32 reserved2c = 0;
};
static_assert(sizeof(EmitBatchInfo) == 0x30);

/// The shape event's arguments
struct EmitShapeInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    s32 index = 0;                                     // the particle's place in the batch
    s32 count = 0;                                     // the batch's size
    f32 batchRandom = 0.0f;
    u32 reserved24 = 0;
    Random* pRandom = nullptr;
    u64 userData = 0;
    s32 core = 0;
    u32 reserved3c = 0;
    nn::util::MatrixColumnMajor4x3f setMatrix{};
    nn::util::MatrixColumnMajor4x3f emitterMatrix{};
};
static_assert(NN_OFFSETOF(EmitShapeInfo, pRandom) == 0x28);
static_assert(sizeof(EmitShapeInfo) == 0xc0);

/// The particle init event's arguments
struct ParticleInitInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    Random* pRandom = nullptr;
    f32 batchRandom = 0.0f;                            // one random number for the whole batch
    u32 reserved24 = 0;
    u64 userData = 0;                                  // kept per particle; the events may change it
    nn::util::MatrixColumnMajor4x3f setMatrix{};
    nn::util::MatrixColumnMajor4x3f emitterMatrix{};
    ParticleLifeSlot* const* ppLifeSlots = nullptr;
    ParticleCpuSlot* const* ppCpuSlots = nullptr;
};
static_assert(NN_OFFSETOF(ParticleInitInfo, userData) == 0x28);
static_assert(NN_OFFSETOF(ParticleInitInfo, ppLifeSlots) == 0xb0);
static_assert(sizeof(ParticleInitInfo) == 0xc0);

/// The particle kill event's arguments
struct ParticleKillInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    u64 userData = 0;
};
static_assert(sizeof(ParticleKillInfo) == 0x20);

/// The per frame event's arguments
struct ModuleCalcInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    Random* pRandom = nullptr;
    u64 userData = 0;
    s32 core = 0;
    u32 reserved2c = 0;
    f32* pFadeValue = nullptr;
    f32* pFadeScale = nullptr;                 // +0x38: the fade out lowers it (FadeOutModule)
    const u8* pIsEmissionEnabled = nullptr;
};
static_assert(NN_OFFSETOF(ModuleCalcInfo, pIsEmissionEnabled) == 0x40);

/// How many particle records a module asks for
struct MaxParticleArgs {
    const EmitterOwner* pOwner = nullptr;
    s32 lifespan = 0;
    u8 isRateIgnored = 0;                              // counts one particle per emission (?)
};
static_assert(NN_OFFSETOF(MaxParticleArgs, isRateIgnored) == 0x0c);

/// Emits by time: rate particles every interval, between the start and (one time emission) the end
class EmissionTimeBasedModule : public Module {
public:
    void OnCalc(f32 step, ModuleCalcInfo& info) override;
    void Reset();
    bool OnInit(ModuleInitInfo& info) override;
    bool OnStart(ModuleStartInfo& info) override;
    bool HasInitEvent() const override { return true; }
    bool HasStartEvent() const override { return true; }
    bool HasCalcEvent() const override { return true; }
    bool HasUnk16Event() const override { return true; }
    bool HasRestartEvent() const override { return true; }

private:
    f32 CalcEmissionCount(f32 step, f32 time, f32 rate, f32 randomScale, f32* pPhase);

    const f32* m_pEmissionRate = nullptr;
    FloatChannelRef m_EmissionRateRange{};             // range[0]: what the particle count is sized for
    u8 m_IsOneTime = 0;
    u8 m_IsInfiniteLifespan = 0;
    u8 m_Reserved4a[2] = {};
    s32 m_EmissionDuration = 0;
    f32 m_EmissionInterval = 0.0f;
    f32 m_RandomEmissionInterval = 0.0f;
    f32 m_EmissionRateRandom = 0.0f;                   // per cent
    f32 m_CurrentInterval = 0.0f;
    f32 m_Accumulator = 0.0f;                          // particles owed
    f32 m_Phase = 0.0f;                                // the time since the last emission
    u8 m_IsFirstEmissionDone = 0;
    u8 m_Reserved69[3] = {};
    f32 m_StartTime = 0.0f;
    f32 m_EndTime = 0.0f;

    friend struct EmissionModuleLayoutAssert;
};

/// Emits by the distance the emitter moves, with the new particles spread along the way
class EmissionDistanceBasedModule : public Module {
public:
    void OnCalc(f32 step, ModuleCalcInfo& info) override;
    bool OnInit(ModuleInitInfo& info) override;
    bool OnStart(ModuleStartInfo& info) override;
    void Reset() { m_Accumulator = -1.0f; }
    s32 GetMaxParticleCount() const { return m_MaxParticleCount; }
    bool HasInitEvent() const override { return true; }
    bool HasStartEvent() const override { return true; }
    bool HasCalcEvent() const override { return true; }
    bool HasUnk16Event() const override { return true; }
    bool HasRestartEvent() const override { return true; }

private:
    const f32* m_pDistancePerParticle = nullptr;
    const f32* m_pMaxDistance = nullptr;               // counted for a frame, at most
    const f32* m_pMinDistance = nullptr;               // and at least
    const f32* m_pIgnoredDistance = nullptr;           // a frame with less does not count
    u8 m_IsOneTime = 0;
    u8 m_Reserved51[3] = {};
    s32 m_MaxParticleCount = 0;
    f32 m_StartTime = 0.0f;
    f32 m_EndTime = 0.0f;
    f32 m_Accumulator = 0.0f;                          // particles owed; < 0: the first frame
    u8 m_Reserved64[0x70 - 0x64] = {};
    nn::util::Float4 m_LastPosition{};

    friend struct EmissionModuleLayoutAssert;
};

/// How long the particle lives
class LifetimeModule : public Module {
public:
    bool OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) override;
    bool OnStart(ModuleStartInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasParticleInitEvent() const override { return true; }

private:
    IntChannelRef m_Lifespan{};
    ParticleAttributeRef m_LifespanAttribute{};
    const f32* m_pRandomPercent = nullptr;             // taken off, at most
    u8 m_IsInfinite = 0;                               // with an endless emitter

    friend struct EmissionModuleLayoutAssert;
};

/// The velocity a particle starts with: its velocity away from the emitter, the same away from the emitter's y axis, a
/// random spread, and a speed along a direction or in a cone around it
class StartingVelocityModule : public Module {
public:
    bool OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) override;
    bool OnStart(ModuleStartInfo& info) override;
    void OnAttributeBind(AttributeBindInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasAttributeBindEvent() const override { return true; }
    bool HasParticleInitEvent() const override { return true; }

private:
    nn::util::Float3 CalcDirection(const ParticleInitInfo& info) const;

    const nn::util::Float3* m_pDirection = nullptr;
    const f32* m_pOutwardSpeed = nullptr;
    const f32* m_pHorizontalSpeed = nullptr;
    const nn::util::Float3* m_pSpread = nullptr;
    const f32* m_pDirectionalSpeed = nullptr;
    const f32* m_pConeAngle = nullptr;                 // degrees (90: the half sphere)
    u8 m_IsWorldDirection = 0;
    u8 m_Reserved61[7] = {};
    const f32* m_pRandomPercent = nullptr;             // taken off the velocity, at most
    ParticleAttributeRef m_VelocityAttribute{};

    friend struct EmissionModuleLayoutAssert;
};

/// A part of the emitter's own velocity
class InheritVelocityModule : public Module {
public:
    bool OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) override;
    bool OnStart(ModuleStartInfo& info) override;
    void OnAttributeBind(AttributeBindInfo& info) override;
    void OnCalcBegin(f32 step, ModuleCalcBeginInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasAttributeBindEvent() const override { return true; }
    bool HasCalcBeginEvent() const override { return true; }
    bool HasParticleInitEvent() const override { return true; }
    bool HasRestartEvent() const override { return true; }

private:
    const f32* m_pRate = nullptr;
    const f32* m_pMaxSpeed = nullptr;
    u8 m_Reserved40[0x10] = {};
    f32 m_Step = 1.0f;                                 // the frame's step
    u8 m_Reserved54[4] = {};
    ParticleAttributeRef m_VelocityAttribute{};

    friend struct EmissionModuleLayoutAssert;
};

/// FadeOut (0x4a4ffd72046d5cbc; vtable f_81288f30 OnInit, f_81289020 OnStart, f_812890f0 OnCalc): once its emitter
/// fades out, the fade scale goes down to 0 over the fade time and the emitter finishes
class FadeOutModule : public Module {
public:
    bool OnInit(ModuleInitInfo& info) override;
    bool OnStart(ModuleStartInfo& info) override;
    void OnCalc(f32 step, ModuleCalcInfo& info) override;
    bool HasInitEvent() const override { return true; }
    bool HasStartEvent() const override { return true; }
    bool HasCalcEvent() const override { return true; }

private:
    s32 m_AlphaFadeOutType = 0;      // +0x2c
    s32 m_ScaleFadeOutType = 0;      // +0x30
    f32 m_FadeOutTime = 0.0f;        // +0x34
    u8 m_IsStoppingEmission = 0;     // +0x38

    friend struct EmissionModuleLayoutAssert;
};

/// Four random numbers per particle
class RandomnessModule : public Module {
public:
    bool OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) override;
    bool OnCreate(ModuleResource& resource, ModuleCreateInfo& info) override;
    bool OnStart(ModuleStartInfo& info) override;
    void OnAttributeBind(AttributeBindInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasAttributeBindEvent() const override { return true; }
    bool HasParticleInitEvent() const override { return true; }
    Random& RandomRef() { return m_Random; }

private:
    const s32* m_pRandomType = nullptr;
    u32 m_Seed = 0;
    u8 m_Reserved3c[4] = {};
    Random m_Random{};
    ParticleAttributeRef m_ValueAttributes[4] = {};

    friend struct EmissionModuleLayoutAssert;
};

/// The birth time and the emitter's matrix at the particle's birth (OnAttributeBind f_8128d0c0, OnParticleInit
/// vfx_matrix_per_particle_init)
class EmitterMatrixPerParticleModule : public Module {
public:
    bool OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) override;
    void OnAttributeBind(AttributeBindInfo& info) override;
    bool HasAttributeBindEvent() const override { return true; }
    bool HasParticleInitEvent() const override { return true; }

private:
    ParticleAttributeRef m_RowAttributes[3] = {};

    friend struct EmissionModuleLayoutAssert;
};

/// Emits from a point: a random offset on a sphere, and an unrelated random direction (OnStart f_812821b0, OnEmitShape
/// f_81282230)
class EmitterShapePointModule : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    const f32* m_pRandomPositionRadius = nullptr;

    friend struct EmissionModuleLayoutAssert;
};

struct EmissionModuleLayoutAssert {
    static_assert(NN_OFFSETOF(FadeOutModule, m_AlphaFadeOutType) == 0x2c);
    static_assert(NN_OFFSETOF(FadeOutModule, m_IsStoppingEmission) == 0x38);
    static_assert(NN_TAIL_OPEN_SIZEOF(FadeOutModule) == 0x40);
    static_assert(NN_OFFSETOF(StartingVelocityModule, m_pDirection) == 0x30);
    static_assert(NN_OFFSETOF(StartingVelocityModule, m_IsWorldDirection) == 0x60);
    static_assert(NN_OFFSETOF(StartingVelocityModule, m_VelocityAttribute) == 0x70);
    static_assert(NN_OFFSETOF(EmissionDistanceBasedModule, m_pDistancePerParticle) == 0x30);
    static_assert(NN_OFFSETOF(EmissionDistanceBasedModule, m_MaxParticleCount) == 0x54);
    static_assert(NN_OFFSETOF(EmissionDistanceBasedModule, m_LastPosition) == 0x70);
    static_assert(NN_OFFSETOF(LifetimeModule, m_Lifespan) == 0x30);
    static_assert(NN_OFFSETOF(LifetimeModule, m_pRandomPercent) == 0x58);
    static_assert(NN_OFFSETOF(InheritVelocityModule, m_Step) == 0x50);
    static_assert(NN_OFFSETOF(InheritVelocityModule, m_VelocityAttribute) == 0x58);
    static_assert(NN_OFFSETOF(EmissionTimeBasedModule, m_pEmissionRate) == 0x30);
    static_assert(NN_OFFSETOF(EmissionTimeBasedModule, m_IsOneTime) == 0x48);
    static_assert(NN_OFFSETOF(EmissionTimeBasedModule, m_EmissionInterval) == 0x50);
    static_assert(NN_OFFSETOF(EmissionTimeBasedModule, m_Phase) == 0x64);
    static_assert(NN_OFFSETOF(EmissionTimeBasedModule, m_EndTime) == 0x70);
    static_assert(NN_OFFSETOF(RandomnessModule, m_Random) == 0x40);
    static_assert(NN_OFFSETOF(RandomnessModule, m_pRandomType) == 0x30);
    static_assert(NN_OFFSETOF(RandomnessModule, m_ValueAttributes) == 0x60);
    static_assert(NN_OFFSETOF(EmitterMatrixPerParticleModule, m_RowAttributes) == 0x30);
    static_assert(NN_OFFSETOF(EmitterShapePointModule, m_pRandomPositionRadius) == 0x30);
};

}  // namespace nn::vfx
