#pragma once

#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Resource.h"

namespace nn::vfx {

/// RandomEmissionPositionResource (0x22a5378f24599759, f_81281fb0): provides radius for EmitterShapePointModule.
struct RandomEmissionPositionResource : public ModuleResource {
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;
    const f32* pRandomPositionRadius = nullptr;
};

/// FadeInResource + FadeInModule (0x7ba960684b0cdee7, f_8127c3d0 / f_8127c7c0).
struct FadeInResource : public ModuleResource {
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;
    const s32* pAlphaFadeInType = nullptr;
    const s32* pScaleFadeInType = nullptr;
    const s32* pFadeInTime = nullptr;   // an Int channel
};

class FadeInModule final : public Module {
public:
    bool OnInit(ModuleInitInfo& info) override;
    bool OnStart(ModuleStartInfo& info) override;
    void OnCalc(f32 step, ModuleCalcInfo& info) override;
    bool HasInitEvent() const override { return true; }
    bool HasStartEvent() const override { return true; }
    bool HasCalcEvent() const override { return true; }

private:
    s32 m_AlphaFadeInType = 0;   // +0x2c
    s32 m_ScaleFadeInType = 0;   // +0x30
    f32 m_FadeInTime = 0.0f;     // +0x34
};

/// Vfx2Physics (0x405aae24d2dfd8f6): gravity, air resistance and the particle's random momentum. Resource f_812812b0;
/// module OnStart f_81281620, OnAttributeBind f_812817d0, OnCalc f_81281850, OnParticleInit f_81281db0, OnParticlePreCalc
/// f_81281e00 (0xa8 bytes, f_81281f70)
struct Vfx2PhysicsResource : public ModuleResource {
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;
    u8 reserved20[8] = {};
    const u8* pIsWorldCoordinates = nullptr;   // +0x28
    const f32* pGravity = nullptr;             // +0x30
    const f32* pAirResistance = nullptr;       // +0x38
    u8 reserved40[8] = {};
    const nn::util::Float3* pGravityDirection = nullptr;   // +0x48
};

class Vfx2PhysicsModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnAttributeBind(AttributeBindInfo& info) override;
    void OnCalc(f32 step, ModuleCalcInfo& info) override;
    bool OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) override;
    void OnParticlePreCalc(f32 step, ParticleAccessor& particle, ParticlePreCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasAttributeBindEvent() const override { return true; }
    bool HasCalcEvent() const override { return true; }
    bool HasParticleInitEvent() const override { return true; }
    bool HasParticlePreCalcEvent() const override { return true; }

private:
    const nn::util::Float3* m_pGravityDirection = nullptr;   // +0x30
    const f32* m_pGravity = nullptr;                         // +0x38
    const f32* m_pAirResistance = nullptr;                   // +0x40
    u8 m_IsWorldCoordinates = 0;                             // +0x48
    f32 m_RandomMomentum = 0.0f;                             // +0x4c: the range of the particles' momentum
    ParticleAttributeRef m_PositionAttribute{};              // +0x50
    ParticleAttributeRef m_VelocityAttribute{};              // +0x68
    ParticleAttributeRef m_MomentumAttribute{};              // +0x80
    f32 m_Damping = 0.0f;                                    // +0x98: this frame's air resistance
    nn::util::Float3 m_GravityStep{};                        // +0x9c: this frame's gravity

    friend struct Vfx2PhysicsLayoutAssert;
};

struct Vfx2PhysicsLayoutAssert {
    static_assert(NN_OFFSETOF(Vfx2PhysicsResource, pIsWorldCoordinates) == 0x28);
    static_assert(NN_OFFSETOF(Vfx2PhysicsResource, pGravityDirection) == 0x48);
    static_assert(NN_OFFSETOF(Vfx2PhysicsModule, m_pGravityDirection) == 0x30);
    static_assert(NN_OFFSETOF(Vfx2PhysicsModule, m_IsWorldCoordinates) == 0x48);
    static_assert(NN_OFFSETOF(Vfx2PhysicsModule, m_RandomMomentum) == 0x4c);
    static_assert(NN_OFFSETOF(Vfx2PhysicsModule, m_VelocityAttribute) == 0x68);
    static_assert(NN_OFFSETOF(Vfx2PhysicsModule, m_MomentumAttribute) == 0x80);
    static_assert(NN_OFFSETOF(Vfx2PhysicsModule, m_Damping) == 0x98);
    static_assert(NN_OFFSETOF(Vfx2PhysicsModule, m_GravityStep) == 0x9c);
    static_assert(sizeof(Vfx2PhysicsModule) == 0xa8);
};

/// VelocityDeltaResource + VelocityDeltaModule (0xc2c9da3819ab34fd, f_8128bdb0 / f_8128c070).
struct VelocityDeltaResource : public ModuleResource {
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;
    u64 velocityDeltaId = 0;
};

class VelocityDeltaModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasParticleCalcEvent() const override { return true; }

private:
    ParticleAttributeRef m_VelocityDeltaAttr{};
};

/// GpuNoise (0x33ae232530dd08c3): moves the particles by a sum of sine waves per axis, with a period, a phase per
/// particle and an animated strength. Resource OnInit f_81285d90; module OnStart f_812863d0, OnParticlePreCalc f_812868a0
struct GpuNoiseResource : public ModuleResource {
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;
    const s32* pFundamentalPeriod = nullptr;                 // +0x20
    const u8* pIsAirResistanceEnabled = nullptr;
    const u8* pIsRandomUnifiedPhaseEnabled = nullptr;
    const u8* pIsRandomDetailedOptionEnabled = nullptr;
    const f32* pWaveCycleRates[4] = {};                      // +0x40
    const f32* pWaveAddParams[4] = {};                       // +0x60
    const f32* pSpeed = nullptr;                             // +0x80
    const f32* pDistribution = nullptr;
    u8 reserved90[8] = {};
    const nn::util::Float3* pNoiseStrength = nullptr;        // +0x98
};

class GpuNoiseModule final : public Module {
public:
    bool OnStart(ModuleStartInfo& info) override;
    void OnParticlePreCalc(f32 step, ParticleAccessor& particle, ParticlePreCalcInfo& info) override;
    bool HasStartEvent() const override { return true; }
    bool HasParticlePreCalcEvent() const override { return true; }

private:
    f32 CalcWaveSum(f32 phase, f32 frequency) const;   // f_81287630

    const nn::util::Float3* m_pNoiseStrength = nullptr;      // +0x30
    s32 m_FundamentalPeriod = 0;                             // +0x38: in frames
    u8 m_IsAirResistanceEnabled = 0;
    u8 m_IsRandomUnifiedPhaseEnabled = 0;
    u8 m_IsRandomDetailedOptionEnabled = 0;                  // +0x3e: the waves of the parameters, not the fixed ones
    const f32* m_pWaveAddParams[4] = {};                     // +0x40: each wave's weight
    const f32* m_pWaveCycleRates[4] = {};                    // +0x60: each wave's period, in fundamental periods
    const f32* m_pDistribution = nullptr;                    // +0x80: per cent of the period
    const f32* m_pSpeed = nullptr;                           // +0x88: per cent of the period
    const f32* m_pAirResistance = nullptr;                   // +0x90: Vfx2Physics'
    Float3ChannelRef m_NoiseStrength{};                      // +0x98

    friend struct GpuNoiseLayoutAssert;
};

struct GpuNoiseLayoutAssert {
    static_assert(NN_OFFSETOF(GpuNoiseResource, pWaveCycleRates) == 0x40);
    static_assert(NN_OFFSETOF(GpuNoiseResource, pNoiseStrength) == 0x98);
    static_assert(NN_OFFSETOF(GpuNoiseModule, m_FundamentalPeriod) == 0x38);
    static_assert(NN_OFFSETOF(GpuNoiseModule, m_pWaveAddParams) == 0x40);
    static_assert(NN_OFFSETOF(GpuNoiseModule, m_pAirResistance) == 0x90);
    static_assert(NN_OFFSETOF(GpuNoiseModule, m_NoiseStrength) == 0x98);
};

/// The shapes that emit at even divisions: a line (EmitterDivide16), the vertices of a sphere's table (EmitterDivide32,
/// EmitterDivide64) and a circle (EmitterDivideCircle). Emission type 0 emits once at every division, 1 at a random
/// one, 2 at the next one. vfx_EmitterShapeDivided.cpp
struct EmitterDivideResource : public ModuleResource {
    bool HasParticleCountChange() const override { return *pEmissionType == 0; }
    bool IsRateIgnored() const override { return *pEmissionType == 0; }
    s32 ChangeMaxParticleCount(const MaxParticleArgs&, s32 count) const override {
        return *pEmissionType == 0 ? *pDivisionNum * count : count;
    }

    const s32* pEmissionType = nullptr;   // +0x20
    const s32* pDivisionNum = nullptr;    // +0x28
};

/// Resource OnInit f_81280080
struct EmitterDivide16Resource : public EmitterDivideResource {
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;
};
/// Resource OnInit f_8127c890
struct EmitterDivide32Resource : public EmitterDivideResource {
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;
};
/// Resource OnInit f_812831c0
struct EmitterDivide64Resource : public EmitterDivideResource {
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;
};
/// Resource OnInit f_8128d2e0, then its optional values f_8128d370
struct EmitterDivideCircleResource : public EmitterDivideResource {
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;

    const s32* pDivisionNumRandom = nullptr;          // +0x30
    const u8* pIsStartArcRandom = nullptr;            // +0x38
    const u8* pIsStoppingEmission = nullptr;          // +0x40
    const f32* pArc = nullptr;                        // +0x48
    const f32* pStartArc = nullptr;                   // +0x50
    const f32* pRandomArc = nullptr;                  // +0x58
    const f32* pPositionRandom = nullptr;             // +0x60
    u8 reserved68[8] = {};
    const nn::util::Float3* pRadius = nullptr;        // +0x70
    const nn::util::Float3* pShapeScale = nullptr;    // +0x78
};

/// Points along z, centred by EmitterCenterPosition. OnInit f_812803a0, OnStart f_81280420, OnCalc f_81280560,
/// OnEmitShape f_81280610
class EmitterDivide16Module final : public Module {
public:
    bool OnInit(ModuleInitInfo& info) override;
    bool OnStart(ModuleStartInfo& info) override;
    void OnCalc(f32 step, ModuleCalcInfo& info) override;
    s32 ModifyEmitCount(EmitBatchInfo&, s32 count) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool IsEmissionReplaced() const override { return *m_pEmissionType == 0; }
    bool HasInitEvent() const override { return true; }
    bool HasStartEvent() const override { return true; }
    bool HasCalcEvent() const override { return true; }
    bool HasEmitCountEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    const f32* m_pLength = nullptr;                   // +0x30
    const f32* m_pCenterPosition = nullptr;           // +0x38
    const s32* m_pEmissionType = nullptr;             // +0x40
    const s32* m_pDivisionNum = nullptr;              // +0x48
    const s32* m_pDivisionNumRandom = nullptr;        // +0x50: per cent of the divisions left out, at most
    const nn::util::Float3* m_pScale = nullptr;       // +0x58
    const f32* m_pPositionRandom = nullptr;           // +0x60
    s32 m_DivisionCount = 0;                          // +0x68: this frame's
    s32 m_Division = 0;                               // +0x6c: the next one

    friend struct EmitterDivideLayoutAssert;
};

/// The vertices of a table, kept when they are inside the latitude arc and turned from y to the axis.
/// EmitterDivide32: OnInit f_8127cbc0, OnStart f_8127cc40, OnCalc f_8127cd80, OnEmitShape f_8127cda0;
/// EmitterDivide64: f_812834e0, f_81283560, f_812836a0, f_812836d0
template <bool Is64>
class EmitterDivideSphereModule final : public Module {
public:
    bool OnInit(ModuleInitInfo& info) override;
    bool OnStart(ModuleStartInfo& info) override;
    void OnCalc(f32 step, ModuleCalcInfo& info) override;
    s32 ModifyEmitCount(EmitBatchInfo&, s32 count) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool IsEmissionReplaced() const override { return *m_pEmissionType == 0; }
    bool HasInitEvent() const override { return true; }
    bool HasStartEvent() const override { return true; }
    bool HasCalcEvent() const override { return true; }
    bool HasEmitCountEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    const nn::util::Float3* m_pRadius = nullptr;      // +0x30
    const s32* m_pEmissionType = nullptr;             // +0x38
    const s32* m_pDivisionNum = nullptr;              // +0x40: the table's vertex count
    const s32* m_pLatitudeAxisType = nullptr;         // +0x48
    const f32* m_pLatitudeArc = nullptr;              // +0x50
    const nn::util::Float3* m_pScale = nullptr;       // +0x58
    const f32* m_pPositionRandom = nullptr;           // +0x60
    s32 m_DivisionCount = 0;                          // +0x68
    s32 m_Division = 0;                               // +0x6c
    s32 m_VertexCount = 0;                            // +0x70 (EmitterDivide32's)

    friend struct EmitterDivideLayoutAssert;
};
using EmitterDivide32Module = EmitterDivideSphereModule<false>;
using EmitterDivide64Module = EmitterDivideSphereModule<true>;

/// Points on a circle's arc. OnInit f_8128d940, OnStart f_8128da00, OnEmitBatch f_8128df00, OnEmitShape f_8128dc60
class EmitterDivideCircleModule final : public Module {
public:
    bool OnInit(ModuleInitInfo& info) override;
    bool OnStart(ModuleStartInfo& info) override;
    void OnEmitBatch(EmitBatchInfo& info, s32 count) override;
    s32 ModifyEmitCount(EmitBatchInfo&, s32 count) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool IsEmissionReplaced() const override { return *m_pEmissionType == 0; }
    bool HasInitEvent() const override { return true; }
    bool HasStartEvent() const override { return true; }
    bool HasEmitBatchEvent() const override { return true; }
    bool HasEmitCountEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    const nn::util::Float3* m_pRadius = nullptr;      // +0x30
    const f32* m_pArc = nullptr;                      // +0x38: in degrees
    const f32* m_pStartArc = nullptr;                 // +0x40
    const u8* m_pIsStartArcRandom = nullptr;          // +0x48
    const f32* m_pRandomArc = nullptr;                // +0x50
    const s32* m_pEmissionType = nullptr;             // +0x58
    const s32* m_pDivisionNum = nullptr;              // +0x60
    const s32* m_pDivisionNumRandom = nullptr;        // +0x68
    const nn::util::Float3* m_pShapeScale = nullptr;  // +0x70
    const f32* m_pPositionRandom = nullptr;           // +0x78
    s32 m_Division = 0;                               // +0x80
    s32 m_DivisionCount = 0;                          // +0x84: this batch's
    f32 m_ArcStep = 0.0f;                             // +0x88
    f32 m_RandomStartArc = 0.0f;                      // +0x8c

    friend struct EmitterDivideLayoutAssert;
};

struct EmitterDivideLayoutAssert {
    static_assert(NN_OFFSETOF(EmitterDivideResource, pDivisionNum) == 0x28);
    static_assert(NN_OFFSETOF(EmitterDivideCircleResource, pShapeScale) == 0x78);
    static_assert(NN_OFFSETOF(EmitterDivide16Module, m_Division) == 0x6c);
    static_assert(NN_OFFSETOF(EmitterDivide32Module, m_VertexCount) == 0x70);
    static_assert(NN_OFFSETOF(EmitterDivideCircleModule, m_RandomStartArc) == 0x8c);
};

/// Emits at a mesh's vertices along their normals, or at a random point of a ball without a mesh.
/// The engine's name of the module is not known. Resource OnInit f_8127ee20; vfx_EmitterShapeMesh.cpp
struct EmitterShapeMeshResource : public ModuleResource {
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;
    // (the engine's module +0x3a8)
    bool HasParticleCountChange() const override { return true; }
    s32 ChangeMaxParticleCount(const MaxParticleArgs&, s32 count) const override;

    const s32* pEmissionType = nullptr;   // +0x20
    const Primitive* pPrimitive = nullptr; // +0x28
    u64 meshId = 0;                       // +0x30
};

/// OnInit f_8127f090, OnStart f_8127f180, ModifyEmitCount f_8127f260, OnEmitShape f_8127f2c0
class EmitterShapeMeshModule final : public Module {
public:
    bool OnInit(ModuleInitInfo& info) override;
    bool OnStart(ModuleStartInfo& info) override;
    s32 ModifyEmitCount(EmitBatchInfo&, s32 count) override;
    bool OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection, EmitShapeInfo& info) override;
    bool IsEmissionReplaced() const override { return *m_pEmissionType == 0; }   // f_8127f240
    bool HasInitEvent() const override { return true; }
    bool HasStartEvent() const override { return true; }
    bool HasEmitCountEvent() const override { return true; }
    bool HasEmitShapeEvent() const override { return true; }

private:
    const s32* m_pEmissionType = nullptr;              // +0x30: 0 every vertex, 1 a random one, else the next
    const nn::util::Float3* m_pScale = nullptr;        // +0x38
    const f32* m_pPositionRandom = nullptr;            // +0x40
    const u8* m_pIsInitialVelocityScaled = nullptr;    // +0x48: by the vertex's first colour's red
    s32 m_Vertex = 0;                                  // +0x50: the next

    friend struct EmitterShapeMeshLayoutAssert;
};

struct EmitterShapeMeshLayoutAssert {
    static_assert(NN_OFFSETOF(EmitterShapeMeshResource, meshId) == 0x30);
    static_assert(NN_OFFSETOF(EmitterShapeMeshModule, m_Vertex) == 0x50);
};

/// DefaultDrawModuleResource (0x1d883cc72eced4b8, f_8087cab0).
class DefaultDrawModuleResource final : public DrawModuleResource {
public:
    // f_812a9140
    bool Init(const char* pName, const DrawModuleInitInfo& info) override {
        DrawModuleResource::Init(pName, info);
        m_IsInitialized = 1;
        return true;
    }
    // f_812a9190: the module, from the set heap
    DrawModule* CreateModule(DrawModuleCreateInfo& info) override;

private:
    u8 m_IsInitialized = 0;   // +0x18
};
static_assert(sizeof(DefaultDrawModuleResource) == 0x20);

}  // namespace nn::vfx
