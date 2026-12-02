#pragma once

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/types.h"
#include "nn/vfx/vfx_EmitterBuffer.h"
#include "nn/vfx/vfx_Random.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_TemporaryBuffer.h"

namespace nn::vfx {

struct DrawEntry {
    EmitterSet* pEmitterSet = nullptr;
    f32 key = 0.0f;
    u32 zero = 0;
};
static_assert(sizeof(DrawEntry) == 0x10);

struct DrawEntryVector {
    DrawEntry* pBegin = nullptr;
    DrawEntry* pEnd = nullptr;
    DrawEntry* pCapacity = nullptr;

    usize size() const { return pEnd >= pBegin ? static_cast<usize>(pEnd - pBegin) : 0; }
    bool empty() const { return pBegin == pEnd; }
    void clear() { pEnd = pBegin; }
    DrawEntry* begin() { return pBegin; }
    DrawEntry* end() { return pEnd; }
    const DrawEntry* begin() const { return pBegin; }
    const DrawEntry* end() const { return pEnd; }
};

struct DrawContext {
    ViewParam* pView = nullptr;
    CameraBlock* pCamera = nullptr;
    u32 variation = 0;
    u32 reserved14 = 0;
};
static_assert(sizeof(DrawContext) == 0x18);

struct DrawKeyArgs {
    System* pSystem = nullptr;
    ViewParam* pView = nullptr;
    CameraBlock* pCamera = nullptr;
};
static_assert(sizeof(DrawKeyArgs) == 0x18);

using DrawKeyFunction = f32 (*)(EmitterSet* pEmitterSet, const DrawKeyArgs& args);

void EmplaceDrawEntry(DrawEntryVector& vec, const DrawEntry& entry);
void SortDrawEntries(DrawEntry* pBegin, DrawEntry* pEnd);

struct CoreDrawList {
    DrawEntryVector* pEntries = nullptr;
    u8 reserved08[0x10] = {};
};
static_assert(sizeof(CoreDrawList) == 0x18);

struct GroupRange {
    s32 begin = 0;
    s32 end = 0;
    u32 reserved08 = 0;
};
static_assert(sizeof(GroupRange) == 0x0c);

struct GroupEsets {
    EmitterSet** ppEmitterSets = nullptr;
    u8 reserved08[0x10] = {};
};
static_assert(sizeof(GroupEsets) == 0x18);

// What a core's calc jobs add up
struct CoreCalcResult {
    u64 unk00 = 0;
    u64 unk08 = 0;
    u64 reserved10 = 0;
    s32 emitterSetCount = 0;
    s32 emitterCount = 0;
    s32 cpuParticleCount = 0;
    s32 computeParticleCount = 0;
    s32 gpuParticleCount = 0;
    s32 emitterSetCalcCount = 0;
    s32 emitterCalcCount = 0;
    u32 reserved34 = 0;
    u64* pGroupMasks = nullptr;        // by group: the sets' method masks
    u64 reserved40[2] = {};
    u64* pGroupRendererMasksA0 = nullptr;
    u64 reserved58[2] = {};
    u64* pGroupRendererMasksA8 = nullptr;
    u64 reserved70[2] = {};
};
static_assert(NN_OFFSETOF(CoreCalcResult, pGroupMasks) == 0x38);
static_assert(sizeof(CoreCalcResult) == 0x80);

struct ComputeGroup {
    Emitter** ppEmitters = nullptr;
    u8 reserved08[0x10] = {};
};
static_assert(sizeof(ComputeGroup) == 0x18);

struct MethodInfo {
    SystemTextureSet textures{};
    ViewParam* pView = nullptr;
    System* pSystem = nullptr;
    CameraBlock* pCamera = nullptr;
    u32 variation = 0;
    u32 reserved44 = 0;
    BindCache cache{};
    TemporaryBuffer* pCoreRingBuffer = nullptr;
    u64* pCoreCursor = nullptr;
    u32 bufferSlot = 0;
    u32 reserved8c = 0;
    CoreSortRunStorage* pSortRunStorage = nullptr;
};
static_assert(NN_OFFSETOF(MethodInfo, cache) == 0x48);
static_assert(NN_OFFSETOF(MethodInfo, pCoreRingBuffer) == 0x78);
static_assert(sizeof(MethodInfo) == 0x98);

struct EmitterSetInfo {
    SystemTextureSet textures{};
    u64 methodMask = 0;
    ViewParam* pView = nullptr;
    System* pSystem = nullptr;
    CameraBlock* pCamera = nullptr;
    u64 cacheViewHash = 0;
    u32 cacheViewSlot0 = ~0u;
    u32 cacheViewSlot1 = ~0u;
    s32 drawPass = 0;
    s32 core = 0;
    u32 zero = 0;
    u32 reserved64 = 0;
    TemporaryBuffer* pCoreRingBuffer = nullptr;
    u64* pCoreCursor = nullptr;
    u32 bufferSlot = 0;
    u32 reserved7c = 0;
};
static_assert(NN_OFFSETOF(EmitterSetInfo, cacheViewHash) == 0x48);
static_assert(NN_OFFSETOF(EmitterSetInfo, drawPass) == 0x58);
static_assert(sizeof(EmitterSetInfo) == 0x80);

struct EmitterInfo {
    SystemTextureSet textures{};
    u64 methodMask = 0;
    ViewParam* pView = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    CameraBlock* pCamera = nullptr;
    BindCache cache{};
    s32 core = 0;
    s32 drawPass = 0;
    u32 variation = 0;
    u32 reserved8c = 0;
    TemporaryBuffer* pCoreRingBuffer = nullptr;
    u64* pCoreCursor = nullptr;
    u32 bufferSlot = 0;
    u32 reservedA4 = 0;
    CoreSortRunStorage* pSortRunStorage = nullptr;
};
static_assert(NN_OFFSETOF(EmitterInfo, cache) == 0x50);
static_assert(NN_OFFSETOF(EmitterInfo, core) == 0x80);
static_assert(sizeof(EmitterInfo) == 0xb0);

struct CallbackDrawArgs {
    SystemTextureSet textures{};
    ViewParam* pView = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    CameraBlock* pCamera = nullptr;
    u64 cacheViewHash = 0;
    u64 methodMask = 0;
    s32 drawPass = 0;
    u32 cacheViewSlot0 = 0;
    u32 cacheViewSlot1 = 0;
    s32 core = 0;
    u32 zero = 0;
    u32 reserved74 = 0;
    TemporaryBuffer* pCoreRingBuffer = nullptr;
    u64* pCoreCursor = nullptr;
    u32 bufferSlot = 0;
    u32 pad8c = 0;
};
static_assert(NN_OFFSETOF(CallbackDrawArgs, methodMask) == 0x58);
static_assert(NN_OFFSETOF(CallbackDrawArgs, core) == 0x6c);
static_assert(NN_OFFSETOF(CallbackDrawArgs, bufferSlot) == 0x88);

struct PassDrawArgs {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    Renderer* pRenderer = nullptr;
    CameraBlock* pCamera = nullptr;
    s32 rendererPass = 0;
    s32 variation = 0;
};
static_assert(sizeof(PassDrawArgs) == 0x30);

struct ComputeInfo {
    SystemTextureSet textures{};
    u64 methodMask = 0;
    ViewParam* pView = nullptr;
    System* pSystem = nullptr;
    CameraBlock* pCamera = nullptr;
    s32 core = 0;
    s32 program = 0;
    s32 copy = 0;
    u32 reserved54 = 0;
    u64 cacheViewHash = 0;
    s32 cacheViewSlot0 = -1;
    u32 reserved64 = 0;
    TemporaryBuffer* pCoreRingBuffer = nullptr;
    u64* pCoreCursor = nullptr;
    u32 bufferSlot = 0;
    u32 reserved7c = 0;
    u64 reserved80 = 0;
};
static_assert(NN_OFFSETOF(ComputeInfo, core) == 0x48);
static_assert(NN_OFFSETOF(ComputeInfo, cacheViewSlot0) == 0x60);
static_assert(NN_OFFSETOF(ComputeInfo, bufferSlot) == 0x78);
static_assert(sizeof(ComputeInfo) == 0x88);

struct ComputeView {
    ViewParam* pView = nullptr;
    CameraBlock* pCamera = nullptr;
};

struct ParticleAccessor;
struct ParticleInitInfo;
struct ParticleKillInfo;
struct EmitterCalcInfo;
struct EmitterSetCalcInfo;
struct StateCallbackInfo;
struct EmitterGpuWriteInfo;
struct GpuWriteInfo;

class CallbackObject {
public:
    virtual bool OnEmitterSetCheck(EmitterSet*, EmitterSetInfo&) { return true; }
    virtual bool OnEmitterCheck(Emitter*, EmitterInfo&) { return true; }
    virtual void OnRendererPrepare(Renderer*, RenderInfo&) {}
    virtual bool OnRendererCheck(Renderer*, RenderInfo&) { return true; }
    virtual bool OnRendererCheckCommand(nn::gfx::CommandBuffer*, Renderer*, RenderInfo&) { return true; }
    virtual void OnProgramBind(nn::gfx::CommandBuffer*, Renderer*, const nn::gfx::Shader*, RenderInfo&) {}
    virtual void OnProgramBindArgs(nn::gfx::CommandBuffer*, Renderer*, const nn::gfx::Shader*, CallbackDrawArgs&) {}
    virtual void OnRendererBind(nn::gfx::CommandBuffer*, Renderer*, RenderInfo&) {}
    virtual void OnRendererBindPass(nn::gfx::CommandBuffer*, Renderer*, s32, u64, CallbackDrawArgs&) {}
    virtual void OnPassBind(nn::gfx::CommandBuffer*, Renderer*, s32, u64, CallbackDrawArgs&) {}
    virtual void OnRendererPost(nn::gfx::CommandBuffer*, Renderer*, RenderInfo&) {}
    virtual bool OnComputeCheck(nn::gfx::CommandBuffer*, Emitter*, ComputeInfo&) { return true; }
    virtual void OnComputeProgram(nn::gfx::CommandBuffer*, Emitter*, const nn::gfx::Shader*, ComputeInfo&) {}
    virtual void OnComputeBind(nn::gfx::CommandBuffer*, Emitter*, ComputeInfo&) {}
    virtual void OnComputePost(nn::gfx::CommandBuffer*, Emitter*, ComputeInfo&) {}
    virtual void OnEmitterSetBegin(nn::gfx::CommandBuffer*, EmitterSet*, EmitterSetInfo&) {}
    virtual void OnEmitterSetEnd(nn::gfx::CommandBuffer*, EmitterSet*, EmitterSetInfo&) {}
    virtual void OnEmitterBegin(nn::gfx::CommandBuffer*, Emitter*, EmitterInfo&) {}
    virtual void OnEmitterEnd(nn::gfx::CommandBuffer*, Emitter*, EmitterInfo&) {}
    virtual void OnEmitterSetCalcBegin(EmitterSet*, EmitterSetCalcInfo&) {}
    virtual void OnEmitterSetCalcEnd(EmitterSet*, EmitterSetCalcInfo&) {}
    virtual EmitterState OnEmitterSetState(f32 step, EmitterSet*, StateCallbackInfo&) { return EmitterState(0); }
    virtual EmitterState OnEmitterState(f32 step, Emitter*, StateCallbackInfo&) { return EmitterState(0); }
    virtual void OnEmitterGpuWrite(Emitter*, EmitterGpuWriteInfo&) {}
    virtual void OnEmitterCalcBegin(Emitter*, EmitterCalcInfo&) {}
    virtual void OnEmitterCalcEnd(Emitter*, EmitterCalcInfo&) {}
    virtual bool OnParticleInit(ParticleAccessor&, ParticleInitInfo&) { return true; }   // false: the particle dies
    virtual void OnParticleKill(ParticleAccessor&, ParticleKillInfo&) {}
    virtual void OnComputeBegin(nn::gfx::CommandBuffer*, Emitter*, ComputeInfo&) {}
    virtual void OnComputeEnd(nn::gfx::CommandBuffer*, Emitter*, ComputeInfo&) {}

protected:
    ~CallbackObject() = default;
};
static_assert(sizeof(CallbackObject) == 0x08);

struct CallbackList {
    CallbackObject* const* ppItems = nullptr;
    s32 count = 0;
    u8 reserved0c[0x0c] = {};

    bool IsPresent() const { return count != 0; }
    s32 size() const { return count > 0 ? count : 0; }
    bool empty() const { return count <= 0; }
    CallbackObject* const* begin() const { return ppItems; }
    CallbackObject* const* end() const { return ppItems + size(); }
};
static_assert(sizeof(CallbackList) == 0x18);
static_assert(NN_OFFSETOF(CallbackList, count) == 0x08);

using PassDrawFunction = void (*)(nn::gfx::CommandBuffer* pCmd, PassDrawArgs& args);

struct PassDrawCallback {
    PassDrawFunction pFunction = nullptr;
    u64 passMask = 0;
};
static_assert(sizeof(PassDrawCallback) == 0x10);

struct EmitterSetOwnerState {
    u8 reserved00[0x60] = {};
    u8 ready = 0;
};
static_assert(NN_OFFSETOF(EmitterSetOwnerState, ready) == 0x60);

struct EmitterSetOwner {
    u8 reserved00[0x48] = {};
    const EmitterSetOwnerState* pState = nullptr;
    u8 reserved50[0xe8 - 0x50] = {};
    TemporaryBuffer buffer{};

    bool IsReady() const { return pState ? ((pState->ready & 1u) != 0) : false; }
};
static_assert(NN_OFFSETOF(EmitterSetOwner, pState) == 0x48);
static_assert(NN_OFFSETOF(EmitterSetOwner, buffer) == 0xe8);

struct EmitterOwnerState {
    u8 reserved00[0x88] = {};
    u8 ready = 0;
};
static_assert(NN_OFFSETOF(EmitterOwnerState, ready) == 0x88);

// The slots of one compute program's binds
struct ComputeVariation {
    u64 reserved00 = 0;
    s8 viewSlot = -1;
    u8 reserved09[0x3c - 0x09] = {};
    s8 textureCSlot = -1;
    u8 reserved3d[0x58 - 0x3d] = {};
};
static_assert(NN_OFFSETOF(ComputeVariation, viewSlot) == 0x08);
static_assert(NN_OFFSETOF(ComputeVariation, textureCSlot) == 0x3c);
static_assert(sizeof(ComputeVariation) == 0x58);

struct EmitterOwner {
    u8 reserved00[0x19] = {};
    u8 isEndless = 0;                  // it does not start again after its duration (?)
    u8 isEndlessIgnored = 0;
    u8 isFinishedByStop = 0;
    u8 reserved1c[0x30 - 0x1c] = {};
    const EmitterOwnerState* pState = nullptr;
    u8 reserved38[0x50 - 0x38] = {};
    BufferSlots computeRingSlots{};
    BufferSlots computeEmitterSlots{};
    BufferSlots computeBlockSlots{};
    BufferSlots computeBuffer288Slots{};
    s32 computeGroupSize = 1;
    s32 particleLifespan = 0;          // f_8126a170: the longest a particle lives (?)
    u8 reserved78[0x80 - 0x78] = {};
    const nn::gfx::Shader* const* ppComputeShaders = nullptr;   // by variation
    u32 computeShaderCount = 0;
    u8 reserved8c[0xc8 - 0x8c] = {};
    TemporaryBuffer buffer{};
    u8 reserved158[0x180 - 0x158] = {};
    s8 computeVariationIndices[8] = {};                         // by ComputeInfo::program; -1: none
    const ComputeVariation* pComputeVariations = nullptr;
    u8 reserved190[0x1a0 - 0x190] = {};
    u64 viewBlockAlignment = 0x100;

    bool IsReady() const { return pState ? ((pState->ready & 1u) != 0) : false; }
    // Binds the owner's compute program for info.program, the view's block and the system's texture C
    // (vfx_ComputeProgram.cpp). False: the emitter can't run, and nothing more is bound or dispatched.
    bool BindComputeProgram(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, ComputeInfo& info) const;
};
static_assert(NN_OFFSETOF(EmitterOwner, pState) == 0x30);
static_assert(NN_OFFSETOF(EmitterOwner, computeRingSlots) == 0x50);
static_assert(NN_OFFSETOF(EmitterOwner, computeEmitterSlots) == 0x58);
static_assert(NN_OFFSETOF(EmitterOwner, computeBlockSlots) == 0x60);
static_assert(NN_OFFSETOF(EmitterOwner, computeBuffer288Slots) == 0x68);
static_assert(NN_OFFSETOF(EmitterOwner, computeGroupSize) == 0x70);
static_assert(NN_OFFSETOF(EmitterOwner, ppComputeShaders) == 0x80);
static_assert(NN_OFFSETOF(EmitterOwner, buffer) == 0xc8);
static_assert(NN_OFFSETOF(EmitterOwner, computeVariationIndices) == 0x180);
static_assert(NN_OFFSETOF(EmitterOwner, pComputeVariations) == 0x188);
static_assert(NN_OFFSETOF(EmitterOwner, viewBlockAlignment) == 0x1a0);

// How an emitter's particles are computed (Emitter +0x20)
enum EmitterCalcType : s32 {
    EmitterCalcType_Cpu = 1,       // by the CPU (its buffer +0x288 is per draw pass)
    EmitterCalcType_Compute = 2,   // by a compute dispatch (Emitter::DispatchCompute)
    EmitterCalcType_Gpu = 3,       // in the draw's shaders
};

// Whose animated values are updated
struct AttributeUpdateArgs {
    void* pOwner = nullptr;   // an Emitter or an EmitterSet
    s32 unk08 = -1;
    u32 reserved0c = 0;
};

// The emitter's per-particle attribute records (Emitter +0x1f8, RenderInfo::pEmitterField1f8): particle i's record
// is at pData + stride * i
struct ParticleAttributeBuffer {
    u8* pData = nullptr;
    u64 size = 0;
    u64 stride = 0;
    u32 dirtyByteBegin = 0;   // the bytes the animations changed
    u32 dirtyByteEnd = 0;     // past the last
    s32 dirtyBegin = 0;   // the records written since the last copy: first
    s32 dirtyEnd = 0;     // and last
    s32 recordCount = 0;
    u8 reserved2c[0x88 - 0x2c] = {};
    u8 isValid = 0;       // f_812f0100
    u8 reserved89[7] = {};

    bool IsValid() const { return (isValid & 1u) != 0; }
    void ClearDirtyRange() {
        dirtyBegin = recordCount - 1;
        dirtyEnd = 0;
    }
    /// f_812f5340, the engine's (not ported: one case per value type, about 1950): brings the animated values to their
    /// owner's time
    void UpdateAnimations(const AttributeUpdateArgs& args);
};
static_assert(NN_OFFSETOF(ParticleAttributeBuffer, isValid) == 0x88);
static_assert(NN_OFFSETOF(ParticleAttributeBuffer, stride) == 0x10);
static_assert(NN_OFFSETOF(ParticleAttributeBuffer, dirtyBegin) == 0x20);
static_assert(sizeof(ParticleAttributeBuffer) == 0x90);

// A particle's birth / life slot (Emitter +0x970 points at one per particle record)
struct ParticleLifeSlot {
    f32 birthTime = 0.0f;
    s32 lifespan = 0;
};
static_assert(sizeof(ParticleLifeSlot) == 0x8);

// A particle's CPU slot (Emitter +0x988 points at one per particle record); the attribute sources 3..9 read its
// vectors and values
struct ParticleCpuSlot {
    nn::util::Float3 unk00{};
    nn::util::Float3 unk0c{};
    f32 unk18 = 0.0f;
    f32 unk1c = 0.0f;
    f32 unk20 = 0.0f;
    f32 unk24 = 0.0f;
    nn::util::Float3 unk28{};
};
static_assert(NN_OFFSETOF(ParticleCpuSlot, unk18) == 0x18);
static_assert(NN_OFFSETOF(ParticleCpuSlot, unk28) == 0x28);
static_assert(sizeof(ParticleCpuSlot) == 0x34);

// Where a particle attribute is kept (ParticleAttributeRef::source); any other source: the attribute buffer
enum ParticleAttributeSource : s32 {
    ParticleAttributeSource_LifeSlot = 1,      // ParticleLifeSlot::birthTime
    ParticleAttributeSource_Lifespan = 2,      // ParticleLifeSlot::lifespan
    ParticleAttributeSource_CpuSlot00 = 3,     // ParticleCpuSlot::unk00
    ParticleAttributeSource_CpuSlot0c = 4,     // ParticleCpuSlot::unk0c
    ParticleAttributeSource_CpuSlot28 = 5,     // ParticleCpuSlot::unk28
    ParticleAttributeSource_CpuSlot18 = 6,     // ParticleCpuSlot::unk18
    ParticleAttributeSource_CpuSlot1c = 7,     // ParticleCpuSlot::unk1c
    ParticleAttributeSource_CpuSlot20 = 8,     // ParticleCpuSlot::unk20
    ParticleAttributeSource_CpuSlot24 = 9,     // ParticleCpuSlot::unk24
};

// A particle attribute's location (Emitter +0x758 / +0x770, returned by value by f_805e9f50 / f_8003d220)
struct ParticleAttributeRef {
    u64 unk00 = 0;
    u64 offset = 0;                            // in the attribute buffer's record
    u32 unk10 = 0;
    ParticleAttributeSource source{};
};
static_assert(NN_OFFSETOF(ParticleAttributeRef, offset) == 0x08);
static_assert(NN_OFFSETOF(ParticleAttributeRef, source) == 0x14);
static_assert(sizeof(ParticleAttributeRef) == 0x18);

// A particle accessor (vfx_particle_accessor_init): the emitter's particle arrays, no particle selected yet
struct ParticleAccessor {
    s32 index = -1;
    u32 reserved04 = 0;                        // (never written by SortParticles)
    ParticleAttributeBuffer* pAttributes = nullptr;
    ParticleLifeSlot* const* ppLifeSlots = nullptr;
    ParticleCpuSlot* const* ppCpuSlots = nullptr;
    ParticleLifeSlot* pLifeSlot = nullptr;     // the selected particle's slots
    ParticleCpuSlot* pCpuSlot = nullptr;

    /// Store one value of the selected particle. A value kept in the attribute buffer marks its record dirty when it
    /// changes.
    void SetFloat(const ParticleAttributeRef& attr, f32 value);
    void SetInt(const ParticleAttributeRef& attr, s32 value);
    void SetFloat3(const ParticleAttributeRef& attr, const nn::util::Float3& value);
    void SetFloat4(const ParticleAttributeRef& attr, const nn::util::Float4& value);
};
static_assert(NN_OFFSETOF(ParticleAccessor, pAttributes) == 0x08);
static_assert(NN_OFFSETOF(ParticleAccessor, pCpuSlot) == 0x28);
static_assert(sizeof(ParticleAccessor) == 0x30);

// The arguments of the system's particle sort callback (System +0x938, ParticleSortKind_Callback)
struct ParticleSortArgs {
    Emitter* pEmitter = nullptr;
    ParticleAccessor* pAccessor = nullptr;
    ViewParam* pView = nullptr;
    CameraBlock* pCamera = nullptr;
};
static_assert(sizeof(ParticleSortArgs) == 0x20);

using ParticleSortCallback = void (*)(SortRunEntry* pEntries, s32* pCount, ParticleSortArgs* pArgs);

struct EmitInfo;
struct ParticleInitInfo;

struct EmitterCalcInfo;
struct EmitterStateInfo;
struct GpuWriteInfo;
struct ParticleKillInfo;

// What an emitter's modules want it to do
enum EmitterState : s32 {
    EmitterState_Continue = 0,
    EmitterState_Finish = 1,
    EmitterState_Stop = 2,
};

// One particle to draw: its record
struct LiveListEntry {
    s32 record = 0;
    u32 reserved04[3] = {};
};
static_assert(sizeof(LiveListEntry) == 0x10);

class Emitter {
public:
    EmitterCalcType GetCalcType() const { return m_CalcType; }
    bool IsCpuEmitter() const { return m_CalcType == EmitterCalcType_Cpu; }
    bool IsComputeEmitter() const { return m_CalcType == EmitterCalcType_Compute; }
    u64 GetMethodMask() const { return m_MethodMask; }
    s32 GetLiveCount() const { return m_LiveCount; }
    s32 GetParticleCapacity() const { return m_ComputeParticleCount; }   // the particle record count (the ring's size)
    s32 GetParticleHead() const { return m_ParticleHead; }
    ParticleAttributeRef GetSortValueAttribute() const { return m_SortValueAttribute; }   // f_805e9f50
    ParticleAttributeRef GetPositionAttribute() const { return m_PositionAttribute; }     // f_8003d220
    const ParticleAttributeBuffer& GetAttributeBuffer() const { return m_AttributeBuffer; }
    const ParticleLifeSlot* GetLifeSlots() const { return m_pLifeSlots; }
    const ParticleCpuSlot* GetCpuSlots() const { return m_pCpuSlots; }
    ParticleAttributeBuffer& AttributeBufferRef() { return m_AttributeBuffer; }
    ParticleLifeSlot*& LifeSlotsRef() { return m_pLifeSlots; }
    ParticleCpuSlot*& CpuSlotsRef() { return m_pCpuSlots; }
    bool IsComputeActive() const { return m_IsInitialized == 1 && (m_IsFinished & 1u) == 0; }

    const EmitterOwner* GetOwner() const { return m_pOwner; }
    const EmitterOwner*& OwnerRef() { return m_pOwner; }
    Renderer* const*& RenderersRef() { return m_ppRenderers; }
    s32 GetRendererCount() const { return m_RendererCount; }
    const TemporaryBuffer* GetOwnerBuffer() const { return m_pOwner ? &m_pOwner->buffer : nullptr; }
    const EmitterBuffer* GetEmitterBuffer() const { return &m_EmitterBuffer; }
    const EmitterBuffer* GetBuffer288() const { return &m_Buffer288; }
    const EmitterBuffer* GetParticleBuffer() const { return &m_ParticleBuffer; }
    const EmitterBlock* GetEmitterBlock4f0() const { return &m_EmitterBlock4f0; }
    const nn::util::Float3& GetScale() const { return *m_pScale; }   // f_8003d210

    // The emitter's rotation in degrees (vfx_emitter_rotation): the base plus the emitter's random factor times the
    // random range, per axis
    nn::util::Float3 CalcRotate() const {
        nn::util::Float3 rotate;
        rotate.x = m_pRotate->x + m_RotateRandom.x * m_pRotateRandomRange->x;
        rotate.y = m_pRotate->y + m_RotateRandom.y * m_pRotateRandomRange->y;
        rotate.z = m_pRotate->z + m_RotateRandom.z * m_pRotateRandomRange->z;
        return rotate;
    }

    // The emitter's translation (vfx_emitter_translation): as the rotation
    nn::util::Float3 CalcTranslate() const {
        nn::util::Float3 translate;
        translate.x = m_pTranslate->x + m_TranslateRandom.x * m_pTranslateRandomRange->x;
        translate.y = m_pTranslate->y + m_TranslateRandom.y * m_pTranslateRandomRange->y;
        translate.z = m_pTranslate->z + m_TranslateRandom.z * m_pTranslateRandomRange->z;
        return translate;
    }

    // The attribute rows of the emitter matrix a particle keeps (rows 0 / 1 / 2 of a row-major 4x3 matrix;
    // f_812627d0 / f_812627f0 / f_81262810)
    ParticleAttributeRef GetEmitterMatrixRow0Attribute() const { return m_EmitterMatrixRow0Attribute; }
    ParticleAttributeRef GetEmitterMatrixRow1Attribute() const { return m_EmitterMatrixRow1Attribute; }
    ParticleAttributeRef GetEmitterMatrixRow2Attribute() const { return m_EmitterMatrixRow2Attribute; }

    const nn::util::Float3*& ScaleRef() { return m_pScale; }
    const nn::util::Float3*& RotateRef() { return m_pRotate; }
    const nn::util::Float3*& RotateRandomRangeRef() { return m_pRotateRandomRange; }

    void Draw(nn::gfx::CommandBuffer* pCmd, EmitterInfo& emi);
    void DispatchCompute(nn::gfx::CommandBuffer* pCmd, ComputeInfo& info);

    /// The emitter's scale, rotation and translation, without its set's matrix
    nn::util::MatrixColumnMajor4x3f CalcLocalMatrix() const;
    nn::util::MatrixColumnMajor4x3f CalcLocalUnitMatrix() const;   // without the scale
    /// The first particle record from start on (around the ring) whose particle is dead; -1: all live
    s32 FindDeadRecord(s32 start) const;
    /// Emits a batch of particles. False when the records ran out.
    bool EmitParticles(s32 count, const EmitInfo& info);

    /// One frame: emits, moves and kills particles, lists the live ones
    void Calc(f32 step, EmitterCalcInfo& info);
    /// The emitter's part of its set's frame
    void CalcInSet(f32 step, EmitterSet* pEmitterSet, const EmitterSetCalcInfo& setInfo, EmitterCalcInfo& info);
    /// Moves the particles of an emitter the CPU computes, and lists them
    void CalcCpuParticles(f32 step, EmitterCalcInfo& info);
    /// Copies what changed, and the emitter's block, to the GPU's buffers
    void WriteGpuData(EmitterGpuWriteInfo& info);
    /// Lists the particles from the oldest live one to the newest (the dead ones in between too)
    void UpdateLiveList();
    /// Kills every particle, once
    void KillAllParticles(const EmitterCalcInfo& info);
    /// Back to the start
    void Restart(const EmitterCalcInfo& info);
    /// Ends it at once
    void Finish();
    /// Emits no more; its particles live on, or it ends, as its owner says
    void Stop();
    /// What its modules want it to do
    EmitterState CheckModuleState(f32 step, EmitterStateInfo& info);

    u64 GetRendererMaskA0() const { return m_RendererMaskA0; }
    u64 GetRendererMaskA8() const { return m_RendererMaskA8; }
    bool IsInitialized() const { return m_IsInitialized == 1; }
    bool IsFinished() const { return (m_IsFinished & 1u) != 0; }
    f32 GetTime() const { return m_Time; }
    f32 GetLastEmitTime() const { return m_LastEmitTime; }
    const nn::util::MatrixColumnMajor4x3f& GetSetMatrix() const { return m_SetMatrix; }

private:
    bool IsLifeSlotAlive(s32 record) const;
    void CopyEmitterValues(s32 copy);
    void CopyParticles(s32 copy, s32 bufferCount);
    void WriteBlock(const EmitterGpuWriteInfo& info);
    void BeginCopyInterval();
    void UpdateState(f32 step, EmitterSet* pEmitterSet, const EmitterSetCalcInfo& setInfo);
    void KillFinishedParticles(const EmitterCalcInfo& info);
    void NotifyKill(ParticleAccessor& particle, ParticleKillInfo& info);
    bool IsEndReached() const;
    bool CheckFinish(const EmitterCalcInfo& info);
    void KillNewParticle(ParticleAccessor& particle, const ParticleInitInfo& init);

    u8 m_Reserved000[0x20] = {};
    EmitterCalcType m_CalcType{};
    u8 m_IsInitialized = 0;
    u8 m_IsFinished = 0;
    u8 m_IsStopping = 0;             // +0x26: emits no more
    u8 m_IsParticlesKilled = 0;
    u64 m_MethodMask = 0;
    u8 m_Reserved030[8] = {};
    Module* const* m_ppModules = nullptr;
    s32 m_ModuleCount = 0;
    u8 m_Reserved044[0x50 - 0x44] = {};
    Renderer* const* m_ppRenderers = nullptr;
    s32 m_RendererCount = 0;
    u8 m_Reserved05c[0x68 - 0x5c] = {};
    Random* m_pRandom = nullptr;     // +0x68
    u8 m_Reserved070[0x7c - 0x70] = {};
    s32 m_ComputeParticleCount = 0;
    u8 m_IsFirstCalc = 0;            // +0x80: the first step since the GPU's last copy
    u8 m_IsFadingIn = 0;             // +0x81 (?): the fade value starts at 0
    u8 m_IsEmissionStopped = 0;      // +0x82 (?)
    u8 m_IsEmissionEnabled = 0;
    u8 m_Reserved084[4] = {};
    const EmitterOwner* m_pOwner = nullptr;
    const Emitter* m_pParent = nullptr;   // +0x90 (?): its set does not step such an emitter
    u64 m_ComputeMask = 0;
    u64 m_RendererMaskA0 = 0;        // +0xa0: the method masks of the renderers with the one or the other property
    u64 m_RendererMaskA8 = 0;
    u8 m_Reserved0b0 = 0;
    u8 m_ModuleEvents = 0;        // +0xb1: the events (ParticleEvent) any module has
    u8 m_Reserved0b2[0xb9 - 0xb2] = {};
    u8 m_RendererEvents = 0;      // +0xb9: the events any renderer has
    u8 m_Reserved0ba[0xc0 - 0xba] = {};
    f32 m_EndTime = 0.0f;            // +0xc0: an endless emitter's last emission (?)
    f32 m_LastEmitTime = 0.0f;
    s32 m_ParticleHead = 0;   // the newest particle's record (ring head)
    s32 m_ParticleTail = 0;   // the oldest listed record (ring tail; < 0: empty)
    s32 m_LiveCount = 0;
    f32 m_FadeValue = 1.0f;          // +0xd4
    f32 m_FadeScale = 1.0f;
    f32 m_ComputeEmitCount = 0.0f;
    f32 m_ComputeCounterE0 = 0.0f;
    f32 m_TimeSinceCopy = 0.0f;      // +0xe4: the steps since the GPU's last copy
    f32 m_Time = 0.0f;               // +0xe8: the emitter's age
    f32 m_Duration = 0.0f;           // +0xec: it starts again after this time
    u64* m_pParticleUserData = nullptr;   // +0xf0: one value per particle record
    u8 m_Reserved0f8[0x108 - 0xf8] = {};
    f32* m_pTimeChannel = nullptr;   // +0x108
    s32 m_CopyDirtyBegin[3] = {};   // +0x110: by GPU buffer: the particle records it does not have yet: first
    s32 m_CopyDirtyEnd[3] = {};     // and last
    ParticleAttributeBuffer m_EmitterAttributes{};   // the emitter's own values
    EmitterBuffer m_EmitterBuffer{};
    u8 m_Reserved1f0[0x1f8 - 0x1f0] = {};
    ParticleAttributeBuffer m_AttributeBuffer{};   // handed to the renderers (RenderInfo::pEmitterField1f8)
    EmitterBuffer m_Buffer288{};
    u8 m_Reserved2c0[8] = {};
    LiveListEntry* m_pLiveList = nullptr;   // +0x2c8
    s32 m_LiveListCapacity = 0;
    u8 m_Reserved2d4[0x2e0 - 0x2d4] = {};
    EmitterBuffer m_ParticleBuffer{};
    u8 m_Reserved318[0x4f0 - 0x318] = {};
    EmitterBlock m_EmitterBlock4f0{};
    u8 m_Reserved528[0x530 - 0x528] = {};
    const nn::util::Float3* m_pScale = nullptr;               // +0x530
    const nn::util::Float3* m_pRotate = nullptr;              // degrees
    const nn::util::Float3* m_pRotateRandomRange = nullptr;
    nn::util::Float3 m_RotateRandom{};                        // the emitter's random factors (?)
    u8 m_Reserved554[4] = {};
    const nn::util::Float3* m_pTranslate = nullptr;           // +0x558 (gsys::VfxEmitterTranslation::pBase)
    const nn::util::Float3* m_pTranslateRandomRange = nullptr;
    nn::util::Float3 m_TranslateRandom{};                     // the emitter's random factors (?)
    u8 m_Reserved574[4] = {};
    ModuleList m_CopyRenderers{};          // +0x578: the modules and renderers with one event, by index
    ModuleList m_GpuWriteSecondRenderers{};
    ModuleList m_GpuWriteModules{};
    ModuleList m_GpuWriteRenderers{};
    u8 m_Reserved5d8[0x5f0 - 0x5d8] = {};
    ModuleList m_CalcModules{};            // +0x5f0
    ModuleList m_PostCalcModules{};
    u8 m_Reserved620[0x638 - 0x620] = {};
    ModuleList m_ParticlePreCalcModules{};
    ModuleList m_ParticleCalcModules{};
    const u8* m_pComputeModuleIndices = nullptr;
    s32 m_ComputeModuleCount = 0;
    u8 m_Reserved674[0x680 - 0x674] = {};
    ModuleList m_StateModules{};           // +0x680
    u8 m_Reserved698[0x6b0 - 0x698] = {};
    ModuleList m_CalcRenderers{};
    ModuleList m_PostCalcRenderers{};
    u8 m_Reserved6e0[0x6f8 - 0x6e0] = {};
    ModuleList m_ParticleCalcRenderers{};
    const u8* m_pComputeRendererIndices = nullptr;
    s32 m_ComputeRendererCount = 0;
    u8 m_Reserved71c[0x728 - 0x71c] = {};
    const u8* m_pIsRandomWidthUpdateEnabled = nullptr;   // +0x728: new transform factors for each batch
    u8 m_Reserved730[0x740 - 0x730] = {};
    ParticleAttributeRef m_LifespanAttribute{};    // +0x740
    ParticleAttributeRef m_SortValueAttribute{};   // the birth time (particle sort kinds 1 / 3 order by it)
    ParticleAttributeRef m_PositionAttribute{};    // the particle position (vfx_particle_world_pos)
    ParticleAttributeRef m_DirectionAttribute{};   // +0x788: the emission direction, then the velocity (?)
    ParticleAttributeRef m_DeltaAttribute{};       // +0x7a0: the particle's last move
    u8 m_Reserved7b8[0x818 - 0x7b8] = {};
    ParticleAttributeRef m_EmitterMatrixRow0Attribute{};   // the emitter matrix a particle keeps (EmitterFollowType_None)
    ParticleAttributeRef m_EmitterMatrixRow1Attribute{};
    ParticleAttributeRef m_EmitterMatrixRow2Attribute{};
    u8 m_Reserved860[0x878 - 0x860] = {};
    // Where the slots' values are copied once the particle is set up (the record the shaders read)
    ParticleAttributeRef m_RecordLifespan{};       // +0x878
    ParticleAttributeRef m_RecordBirthTime{};      // +0x890
    ParticleAttributeRef m_RecordSlot00{};         // +0x8a8: ParticleCpuSlot::unk00
    ParticleAttributeRef m_RecordSlot0c{};
    ParticleAttributeRef m_RecordSlot28{};
    ParticleAttributeRef m_RecordSlot18{};
    ParticleAttributeRef m_RecordSlot1c{};
    ParticleAttributeRef m_RecordSlot20{};
    ParticleAttributeRef m_RecordSlot24{};
    u8 m_Reserved950[0x970 - 0x950] = {};
    ParticleLifeSlot* m_pLifeSlots = nullptr;   // handed to the renderers (RenderInfo::pEmitterField970)
    u8 m_Reserved978[0x988 - 0x978] = {};
    ParticleCpuSlot* m_pCpuSlots = nullptr;     // handed to the renderers (RenderInfo::pEmitterField988)
    u8 m_Reserved990[0xa80 - 0x990] = {};
    nn::util::MatrixColumnMajor4x3f m_LocalMatrix{};   // +0xa80
    nn::util::MatrixColumnMajor4x3f m_SetMatrix{};    // +0xac0: the set's matrix the emitter keeps (f_812620c0)
    nn::util::MatrixColumnMajor4x3f m_PreviousSetMatrix{};

    friend struct SystemLayoutAssert;
};

struct EmitterSetCalcInfo;
struct SetGpuWriteInfo;

class EmitterSet {
public:
    bool IsAlive() const { return m_Alive == 1u; }
    bool IsFinished() const { return (m_IsFinished & 1u) != 0; }
    bool IsOwnerGated() const { return (m_OwnerGated & 1u) != 0; }
    bool IsOccluderCullEnabled() const { return m_OccluderCull == 1u; }
    bool IsViewCullEnabled() const { return m_ViewCull == 1u; }
    u64 GetGroupMask() const { return m_GroupMask; }
    u64 GetMethodMask() const { return m_MethodMask; }
    s64 GetHandle() const { return m_Handle; }
    f32 GetSortBias() const { return m_SortBias; }
    f32 GetSortOffset() const { return m_pSortOffset ? *m_pSortOffset : 0.0f; }
    const f32* GetSortAxis() const { return m_SortAxis; }

    // The set's matrix (columns): its axes and m_SortAxis, its position, as the translation
    nn::util::MatrixColumnMajor4x3f GetMatrix() const {
        nn::util::MatrixColumnMajor4x3f matrix;
        matrix.c[0] = m_MatrixAxisX;
        matrix.c[1] = m_MatrixAxisY;
        matrix.c[2] = m_MatrixAxisZ;
        matrix.c[3] = {m_SortAxis[0], m_SortAxis[1], m_SortAxis[2], m_SortAxis[3]};
        return matrix;
    }
    const f32* GetCullRadius() const { return m_pCullRadius; }
    const f32* GetCullCentre() const { return m_pCullCentre; }
    const f32*& CullRadiusRef() { return m_pCullRadius; }
    const f32*& CullCentreRef() { return m_pCullCentre; }
    const u8*& CullStateRef() { return m_pCullState; }
    const f32*& SortOffsetRef() { return m_pSortOffset; }
    const EmitterSetOwner*& OwnerRef() { return m_pOwner; }
    Emitter**& EmittersRef() { return m_ppEmitters; }
    s32 GetEmitterCount() const { return m_EmitterCount; }
    const f32 (*GetWorldMatrix() const)[4] { return m_World; }
    const f32* GetScale() const { return m_Scale; }
    const u8* GetCullState() const { return m_pCullState; }
    u64 GetValue360() const { return m_Value360; }
    f32 GetEmissionRateScale() const { return m_EmissionRateScale; }
    f32 GetEmissionIntervalScale() const { return m_EmissionIntervalScale; }
    f32 GetLifeScale() const { return m_LifeScale; }
    /// Sets the set's matrix, and from it the axes' lengths and the matrix with unit axes
    void SetMatrix(const nn::util::MatrixColumnMajor4x3f& matrix);
    const TemporaryBuffer* GetBuffer() const { return &m_Buffer; }
    const TemporaryBuffer* GetOwnerBuffer() const { return m_pOwner ? &m_pOwner->buffer : nullptr; }

    void Draw(nn::gfx::CommandBuffer* pCmd, s32 pass, u64 methodMask, MethodInfo& mi, s32 core);

    /// One frame: the time to catch up in steps of a frame, then the step
    void Calc(f32 step, EmitterSetCalcInfo& info, s32 core);
    /// One step of a frame (vfx_calc_b)
    void CalcStep(f32 step, EmitterSetCalcInfo& info, s32 core, bool isCatchUp);
    /// Ends it and its emitters. Without force a set that is not drawn since its last frame ends later.
    void Finish(bool isForced);
    /// Its emitters emit no more. Without force as Finish.
    void Fade(bool isForced);
    /// Kills every emitter's particles
    void KillAllParticles(const EmitterCalcInfo& info);
    /// Writes its emitters' GPU data, and lists the emitters to draw
    void WriteGpuData(s32 copy, const SetGpuWriteInfo& info);
    /// vfx_eset_init, the engine's (not ported): its values' buffers, its emitters. False: the set ends.
    bool Init(EmitterSetCalcInfo& info);
    /// f_8126ff40, the engine's (not ported): its emitters that start later
    void InitPendingEmitters(EmitterSetCalcInfo& info);

    /// Adds an emitter's frame to the set's counts and masks
    void AddCalcedEmitter(const Emitter& emitter);
    void AddToResult(CoreCalcResult& result) const;
    /// Whether an end that waited can be carried out now, and which
    bool TakePendingFinish(bool* pOutIsFinish);

    s32 GetIndex() const { return m_Index; }
    s32 GetEmitterCalcCount() const { return m_EmitterCalcCount; }
    u64 GetCalcGroupMask() const { return m_CalcGroupMask; }
    u64 GetValue368() const { return m_Value368; }
    // The set's matrix with unit axes
    nn::util::MatrixColumnMajor4x3f GetUnitMatrix() const {
        nn::util::MatrixColumnMajor4x3f matrix;
        for (s32 i = 0; i < 4; ++i) matrix.c[i] = {m_World[i][0], m_World[i][1], m_World[i][2], m_World[i][3]};
        return matrix;
    }
    nn::util::Float4 GetColor() const { return m_Color; }       // vfx_eset_color_get
    nn::util::Float4 GetVector330() const { return m_Vector330; }
    const nn::util::Float4& GetAxisLengths() const { return m_AxisLengths; }

private:
    bool IsFinishDeferred() const;
    bool AreAllEmittersFinished() const;

    u8 m_Reserved000[0x18] = {};
    u8 m_Alive = 0;
    u8 m_IsInitPending = 0;
    u8 m_IsFinished = 0;
    u8 m_IsFinishPending = 0;
    s32 m_InitPendingEmitterCount = 0;
    s32 m_EmitterCount = 0;             // +0x20: of m_ppEmitters
    s32 m_DrawOrderCount = 0;
    f32 m_SortBias = 0.0f;
    u8 m_Reserved02c[4] = {};
    u64 m_GroupMask = 0;
    u64 m_MethodMask = 0;
    s64 m_Handle = -1;
    u64* m_pCalcedSetBits = nullptr;    // +0x48: one bit per set: calculated, not drawn since (?)
    const f32* m_pSortOffset = nullptr;
    u8 m_Reserved058[4] = {};
    s32 m_Index = -1;                   // +0x5c: in the bits
    s32 m_GroupIndex = 0;
    u8 m_Reserved064[0x70 - 0x64] = {};
    nn::util::Float4 m_MatrixAxisX{};   // +0x70: the set's matrix's columns 0..2 (GetMatrix)
    nn::util::Float4 m_MatrixAxisY{};
    nn::util::Float4 m_MatrixAxisZ{};
    f32 m_SortAxis[4] = {};             // +0xa0: the matrix's translation column (the set's position)
    u8 m_OccluderCull = 0;
    u8 m_IsFading = 0;                  // +0xb1: its emitters are stopped
    u8 m_IsFadePending = 0;
    u8 m_Reserved0b3 = 0;
    u8 m_ViewCull = 0;
    u8 m_OwnerGated = 0;
    u8 m_Reserved0b6[0xc0 - 0xb6] = {};
    Emitter** m_ppAllEmitters = nullptr;
    s32 m_AllEmitterCount = 0;
    u8 m_Reserved0cc[4] = {};
    u8 m_IsEmitterListReady = 0;        // +0xd0
    u8 m_Reserved0d1[7] = {};
    Emitter** m_ppDrawOrder = nullptr;  // +0xd8: the emitters in the order they are drawn
    u8 m_Reserved0e0[0xf0 - 0xe0] = {};
    Emitter** m_ppEmitters = nullptr;   // +0xf0: the emitters to draw
    u8 m_Reserved0f8[0x108 - 0xf8] = {};
    const f32* m_pCullRadius = nullptr;
    const f32* m_pCullCentre = nullptr;
    u8 m_Reserved118[0x148 - 0x118] = {};
    ParticleAttributeBuffer m_Attributes{};   // +0x148: the set's own values
    TemporaryBuffer m_Buffer{};
    u8 m_Reserved268[0x270 - 0x268] = {};
    f32 m_World[4][4] = {};
    nn::util::Float4 m_AxisLengths{};   // +0x2b0: the matrix's axes' lengths; w 0
    u8 m_Reserved2c0[0x300 - 0x2c0] = {};
    f32 m_Scale[3] = {};
    u8 m_Reserved30c[0x320 - 0x30c] = {};
    nn::util::Float4 m_Color{};         // +0x320
    nn::util::Float4 m_Vector330{};
    u64 m_RendererMaskA0 = 0;           // +0x340: its emitters'
    u64 m_RendererMaskA8 = 0;
    u8 m_Reserved350[8] = {};
    u64 m_CalcGroupMask = 0;            // +0x358 (?)
    u64 m_Value360 = 0;
    u64 m_Value368 = 0;
    u8 m_Reserved370[0x378 - 0x370] = {};
    const EmitterSetOwner* m_pOwner = nullptr;
    const u8* m_pCullState = nullptr;
    u8 m_Reserved388[8] = {};
    f32 m_Time = 0.0f;                  // +0x390
    f32 m_EmissionRateScale = 1.0f;
    f32 m_EmissionIntervalScale = 1.0f;
    f32 m_LifeScale = 1.0f;
    u8 m_Reserved3a0[0x3ac - 0x3a0] = {};
    f32 m_CatchUpTime = 0.0f;           // +0x3ac: to calculate before the next step
    f32 m_Duration = 0.0f;
    u8 m_Reserved3b4[4] = {};
    u64 m_Value3b8 = 0;
    s32 m_CalcedEmitterCount = 0;       // +0x3c0: this frame's counts
    s32 m_CpuParticleCount = 0;
    s32 m_ComputeParticleCount = 0;
    s32 m_GpuParticleCount = 0;
    s32 m_EmitterCalcCount = 0;

    friend struct SystemLayoutAssert;
};

// What the calc jobs get from the system's resource at +0x5b8
struct CalcResource {
    u8 reserved00[0x10] = {};
    u64 unk10 = 0;                      // f_81277290
};

class System {
public:
    TextureBindCallback GetTextureBindCallbackA() const { return m_pTextureBindA; }
    TextureBindCallback GetTextureBindCallbackB() const { return m_pTextureBindB; }

    bool HasPassBindCallbacks() const { return m_PassBind.IsPresent(); }
    bool HasEmitterSetCheckCallbacks() const { return m_EsetCheck.IsPresent(); }
    bool HasEmitterCheckCallbacks() const { return m_EmitterCheck.IsPresent(); }
    bool HasRendererPrepareCallbacks() const { return m_RendererPrepare.IsPresent(); }
    bool HasRendererCheckCallbacks() const { return m_RendererCheck.IsPresent(); }
    bool HasRendererCheckCmdCallbacks() const { return m_RendererCheckCmd.IsPresent(); }
    bool HasProgramBindCallbacks() const { return m_ProgramBind.IsPresent(); }
    bool HasRendererBindCallbacks() const { return m_RendererBind.IsPresent(); }
    bool HasRendererPostCallbacks() const { return m_RendererPost.IsPresent(); }
    bool HasComputeProgramCallbacks() const { return m_ComputeProgram.IsPresent(); }
    bool HasComputeBindCallbacks() const { return m_ComputeBind.IsPresent(); }
    bool HasComputePostCallbacks() const { return m_ComputePost.IsPresent(); }
    bool HasEmitterSetBeginCallbacks() const { return m_EsetBegin.IsPresent(); }
    bool HasEmitterSetEndCallbacks() const { return m_EsetEnd.IsPresent(); }
    bool HasEmitterBeginCallbacks() const { return m_EmitterBegin.IsPresent(); }
    bool HasEmitterEndCallbacks() const { return m_EmitterEnd.IsPresent(); }

    bool IsPassDrawEnabled(s32 pass) const {
        return (m_PassDrawEnabled[pass] & 1u) != 0;
    }

    bool InvokeEmitterSetCheck(EmitterSet* pEmitterSet, EmitterSetInfo& info);
    bool InvokeEmitterCheck(Emitter* pEmitter, EmitterInfo& info);
    void InvokeRendererPrepare(Renderer* pRenderer, RenderInfo& info);
    bool InvokeRendererCheck(Renderer* pRenderer, RenderInfo& info);
    bool InvokeRendererCheckCommand(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info);
    void InvokeProgramBind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, const nn::gfx::Shader* pShader,
                           RenderInfo& info);
    void InvokeRendererBind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info);
    void InvokeRendererPost(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info);
    void InvokeEmitterSetBegin(nn::gfx::CommandBuffer* pCmd, EmitterSet* pEmitterSet, EmitterSetInfo& info);
    void InvokeEmitterSetEnd(nn::gfx::CommandBuffer* pCmd, EmitterSet* pEmitterSet, EmitterSetInfo& info);
    void InvokeEmitterBegin(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, EmitterInfo& info);
    void InvokeEmitterEnd(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, EmitterInfo& info);
    void InvokePassBind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info);
    void InvokePassDrawCallbacks(nn::gfx::CommandBuffer* pCmd, PassDrawArgs& args);

    /// A set's frame, when the group mask names its group (vfx_calc_job)
    void CalcEmitterSet(f32 step, EmitterSet* pEmitterSet, u64 groupMask, s32 core);
    /// What was asked of a set before it was drawn: it ends, or its emitters stop
    void ProcessPendingFinish(EmitterSet* pEmitterSet);
    void InvokeEmitterSetCalcBegin(EmitterSet* pEmitterSet, EmitterSetCalcInfo& info);
    void InvokeEmitterSetCalcEnd(EmitterSet* pEmitterSet, EmitterSetCalcInfo& info);
    EmitterState CheckEmitterSetState(f32 step, EmitterSet* pEmitterSet, StateCallbackInfo& info);
    EmitterState CheckEmitterState(f32 step, Emitter* pEmitter, StateCallbackInfo& info);
    void InvokeEmitterGpuWrite(Emitter* pEmitter, EmitterGpuWriteInfo& info);
    bool IsSetCopied(s32 index) const;
    void ClearSetCopied(s32 index);

    s32 GetBufferCount() const { return m_BufferCount; }
    nn::util::Float4 GetWind() const { return m_Wind; }         // vfx_system_wind_get
    void SetWind(const nn::util::Float4& wind) { m_Wind = wind; }
    f32 GetDuration() const { return m_Duration; }
    void InvokeEmitterCalcBegin(Emitter* pEmitter, EmitterCalcInfo& info);
    void InvokeEmitterCalcEnd(Emitter* pEmitter, EmitterCalcInfo& info);
    bool HasParticleInitCallbacks() const { return m_ParticleInit.IsPresent(); }
    bool HasParticleKillCallbacks() const { return m_ParticleKill.IsPresent(); }
    bool InvokeParticleInit(ParticleAccessor& particle, ParticleInitInfo& info);
    void InvokeParticleKill(ParticleAccessor& particle, ParticleKillInfo& info);

    void InvokeComputeProgram(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, const nn::gfx::Shader* pShader,
                              ComputeInfo& info);
    void InvokeComputeBind(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, ComputeInfo& info);
    void InvokeComputePost(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, ComputeInfo& info);

    s32 GetGroupCount() const { return m_GroupCount; }
    s32 GetLastGroup() const { return m_GroupCount - 1; }
    s32 GetDrawPass() const { return m_DrawPass; }
    s32 GetBufferSlot() const { return m_BufferSlot; }
    f32 GetViewParamFinishScale() const { return m_ViewParamFinishS0; }
    void SetCoreSlot(s32 core, nn::gfx::DescriptorSlot value) { m_pCoreTexturesA[core] = value; }
    void SetCoreTexture(s32 core, nn::gfx::DescriptorSlot value) { m_pCoreTexturesB[core] = value; }

    GroupEsets*& GroupEsetsRef() { return m_pGroupEsets; }
    GroupRange*& GroupRangesRef() { return m_pGroupRanges; }
    CoreDrawList*& DrawListsRef() { return m_pDrawLists; }
    PassDrawCallback (&PassDrawCallbacksRef())[0x40] { return m_PassDraw; }
    CoreRingBuffer*& CoreRingBuffersRef() { return m_pCoreRingBuffers; }
    CoreCursorTable*& CoreCursorsRef() { return m_pCoreCursors; }
    CoreSortRunStorage*& CoreSortRunStorageRef() { return m_pCoreSortRunStorage; }
    nn::gfx::DescriptorSlot*& CoreSlotsRef() { return m_pCoreTexturesA; }
    nn::gfx::DescriptorSlot*& CoreTexturesRef() { return m_pCoreTexturesB; }
    DrawKeyFunction& DrawKeyFunctionRef() { return m_pDrawKeyFunction; }
    ParticleSortCallback GetParticleSortCallback() const { return m_pParticleSortCallback; }
    ParticleSortCallback& ParticleSortCallbackRef() { return m_pParticleSortCallback; }
    TextureBindCallback& TextureBindCallbackARef() { return m_pTextureBindA; }
    TextureBindCallback& TextureBindCallbackBRef() { return m_pTextureBindB; }

    CallbackList& PassBindCallbacksRef() { return m_PassBind; }
    CallbackList& EsetCheckCallbacksRef() { return m_EsetCheck; }
    CallbackList& EmitterCheckCallbacksRef() { return m_EmitterCheck; }
    CallbackList& RendererPrepareCallbacksRef() { return m_RendererPrepare; }
    CallbackList& RendererCheckCallbacksRef() { return m_RendererCheck; }
    CallbackList& RendererCheckCmdCallbacksRef() { return m_RendererCheckCmd; }
    CallbackList& ProgramBindCallbacksRef() { return m_ProgramBind; }
    CallbackList& RendererBindCallbacksRef() { return m_RendererBind; }
    CallbackList& RendererPostCallbacksRef() { return m_RendererPost; }
    CallbackList& EsetBeginCallbacksRef() { return m_EsetBegin; }
    CallbackList& EsetEndCallbacksRef() { return m_EsetEnd; }
    CallbackList& EmitterBeginCallbacksRef() { return m_EmitterBegin; }
    CallbackList& EmitterEndCallbacksRef() { return m_EmitterEnd; }

    bool HasGroupEmitters(s32 group, u64 methodMask) const;
    void ResetDrawList(s32 core);
    void BuildDrawList(s32 group, u64 methodMask, u64 groupMask, const DrawContext& ctx, s32 core);
    void SortDrawList(s32 core);
    void DrawMethod(nn::gfx::CommandBuffer* pCmd, s32 pass, u64 methodMask, const DrawContext& ctx, s32 core);

    void DispatchComputePass(nn::gfx::CommandBuffer* pCmd, s32 program, s32 copy, u64 methodMask,
                             const ComputeView& view, s32 core);

    static CallbackDrawArgs BuildCallbackDrawArgs(const RenderInfo& info);

private:
    u8 m_Reserved0000[8] = {};
    u64* m_pCopiedSetBits = nullptr;    // +0x08: one bit per set: the GPU copied its data since its last frame (?)
    u64* m_pCalcedSetBits = nullptr;
    u8 m_Reserved0018[8] = {};
    GroupEsets* m_pGroupEsets = nullptr;
    s32 m_GroupCount = 0;
    u8 m_Reserved002c[0x38 - 0x2c] = {};
    GroupRange* m_pGroupRanges = nullptr;
    u8 m_Reserved0040[0x50 - 0x40] = {};
    CoreDrawList* m_pDrawLists = nullptr;
    u8 m_Reserved0058[0x68 - 0x58] = {};
    CoreCalcResult* m_pCoreCalcResults = nullptr;
    s32 m_MaskEntryCount = 0;
    u8 m_Reserved0074[0x80 - 0x74] = {};
    PassDrawCallback m_PassDraw[0x40] = {};
    u8 m_PassDrawEnabled[0x40] = {};
    ComputeGroup* m_pComputeGroups = nullptr;
    s32 m_ComputeGroupCount = 0;
    u8 m_Reserved04cc[0x4d8 - 0x4cc] = {};
    s32* m_pComputeCounts = nullptr;
    u8 m_Reserved04e0[0x568 - 0x4e0] = {};
    s32 m_BufferCount = 0;              // +0x568: the GPU buffers one after the other
    u8 m_Reserved056c[0x5b8 - 0x56c] = {};
    const CalcResource* m_pCalcResource = nullptr;
    u8 m_Reserved05c0[0x700 - 0x5c0] = {};
    f32 m_Duration = 0.0f;           // f_812ae2e0: the emitters' and sets' duration
    u8 m_Reserved0704[4] = {};
    s32 m_BufferSlot = 0;
    u8 m_Reserved070c[0x718 - 0x70c] = {};
    CoreRingBuffer* m_pCoreRingBuffers = nullptr;
    u8 m_Reserved0720[0x748 - 0x720] = {};
    CoreCursorTable* m_pCoreCursors = nullptr;
    u8 m_Reserved0750[0x760 - 0x750] = {};
    CoreSortRunStorage* m_pCoreSortRunStorage = nullptr;
    u8 m_Reserved0768[0x8a8 - 0x768] = {};
    nn::gfx::DescriptorSlot m_TextureC{};
    nn::gfx::DescriptorSlot m_SamplerAB{};
    nn::gfx::DescriptorSlot m_SamplerC{};
    u8 m_Reserved08c0[0x900 - 0x8c0] = {};
    nn::gfx::DescriptorSlot* m_pCoreTexturesA = nullptr;
    u8 m_Reserved0908[0x918 - 0x908] = {};
    nn::gfx::DescriptorSlot* m_pCoreTexturesB = nullptr;
    u8 m_Reserved0920[0x930 - 0x920] = {};
    DrawKeyFunction m_pDrawKeyFunction = nullptr;
    ParticleSortCallback m_pParticleSortCallback = nullptr;
    u8 m_Reserved0940[0x950 - 0x940] = {};
    TextureBindCallback m_pTextureBindA = nullptr;
    TextureBindCallback m_pTextureBindB = nullptr;
    u8 m_Reserved0960[0x9a0 - 0x960] = {};
    CallbackList m_PassBind{};
    u8 m_Reserved09b8[0xbc8 - 0x9b8] = {};
    CallbackList m_ParticleInit{};
    CallbackList m_ParticleKill{};
    CallbackList m_EsetState{};
    CallbackList m_EmitterState{};
    u8 m_Reserved0c28[0xc40 - 0xc28] = {};
    CallbackList m_EmitterGpuWrite{};
    CallbackList m_EsetCheck{};
    CallbackList m_EmitterCheck{};
    CallbackList m_RendererPrepare{};
    CallbackList m_RendererCheck{};
    CallbackList m_RendererCheckCmd{};
    CallbackList m_ProgramBind{};
    CallbackList m_RendererBind{};
    CallbackList m_RendererPost{};
    CallbackList m_ComputeCheck{};
    CallbackList m_ComputeProgram{};
    CallbackList m_ComputeBind{};
    CallbackList m_ComputePost{};
    CallbackList m_EsetCalcBegin{};
    CallbackList m_EsetCalcEnd{};
    CallbackList m_EmitterCalcBegin{};
    CallbackList m_EmitterCalcEnd{};
    CallbackList m_EsetBegin{};
    CallbackList m_EsetEnd{};
    CallbackList m_EmitterBegin{};
    CallbackList m_EmitterEnd{};
    u8 m_Reserved0e38[0xe68 - 0xe38] = {};
    CallbackList m_ComputeBegin{};
    CallbackList m_ComputeEnd{};
    u8 m_Reserved0e98[8] = {};
    nn::util::Float4 m_Wind{};          // +0xea0
    u8 m_Reserved0eb0[0x2238 - 0xeb0] = {};
    s32 m_DrawPass = 0;
    u8 m_Reserved223c[0x22d0 - 0x223c] = {};
    f32 m_ViewParamFinishS0 = 0.0f;

    friend struct SystemLayoutAssert;
};

struct SystemLayoutAssert {
    static_assert(NN_OFFSETOF(Emitter, m_CalcType) == 0x20);
    static_assert(NN_OFFSETOF(Emitter, m_IsInitialized) == 0x24);
    static_assert(NN_OFFSETOF(Emitter, m_MethodMask) == 0x28);
    static_assert(NN_OFFSETOF(Emitter, m_ppModules) == 0x38);
    static_assert(NN_OFFSETOF(Emitter, m_ppRenderers) == 0x50);
    static_assert(NN_OFFSETOF(Emitter, m_ComputeParticleCount) == 0x7c);
    static_assert(NN_OFFSETOF(Emitter, m_pOwner) == 0x88);
    static_assert(NN_OFFSETOF(Emitter, m_ComputeMask) == 0x98);
    static_assert(NN_OFFSETOF(Emitter, m_LiveCount) == 0xd0);
    static_assert(NN_OFFSETOF(Emitter, m_ComputeEmitCount) == 0xdc);
    static_assert(NN_OFFSETOF(Emitter, m_ComputeCounterE0) == 0xe0);
    static_assert(NN_OFFSETOF(Emitter, m_Time) == 0xe8);
    static_assert(NN_OFFSETOF(Emitter, m_EmitterBuffer) == 0x1b8);
    static_assert(NN_OFFSETOF(Emitter, m_Buffer288) == 0x288);
    static_assert(NN_OFFSETOF(Emitter, m_ParticleBuffer) == 0x2e0);
    static_assert(NN_OFFSETOF(Emitter, m_EmitterBlock4f0) == 0x4f0);
    static_assert(NN_OFFSETOF(Emitter, m_pComputeModuleIndices) == 0x668);
    static_assert(NN_OFFSETOF(Emitter, m_ComputeModuleCount) == 0x670);
    static_assert(NN_OFFSETOF(Emitter, m_pComputeRendererIndices) == 0x710);
    static_assert(NN_OFFSETOF(Emitter, m_ComputeRendererCount) == 0x718);
    static_assert(NN_OFFSETOF(Emitter, m_ParticleHead) == 0xc8);
    static_assert(NN_OFFSETOF(Emitter, m_ParticleTail) == 0xcc);
    static_assert(NN_OFFSETOF(Emitter, m_AttributeBuffer) == 0x1f8);
    static_assert(NN_OFFSETOF(Emitter, m_SortValueAttribute) == 0x758);
    static_assert(NN_OFFSETOF(Emitter, m_PositionAttribute) == 0x770);
    static_assert(NN_OFFSETOF(Emitter, m_pScale) == 0x530);
    static_assert(NN_OFFSETOF(Emitter, m_pRotate) == 0x538);
    static_assert(NN_OFFSETOF(Emitter, m_pRotateRandomRange) == 0x540);
    static_assert(NN_OFFSETOF(Emitter, m_RotateRandom) == 0x548);
    static_assert(NN_OFFSETOF(Emitter, m_pTranslate) == 0x558);
    static_assert(NN_OFFSETOF(Emitter, m_pTranslateRandomRange) == 0x560);
    static_assert(NN_OFFSETOF(Emitter, m_TranslateRandom) == 0x568);
    static_assert(NN_OFFSETOF(Emitter, m_EmitterMatrixRow0Attribute) == 0x818);
    static_assert(NN_OFFSETOF(Emitter, m_EmitterMatrixRow1Attribute) == 0x830);
    static_assert(NN_OFFSETOF(Emitter, m_EmitterMatrixRow2Attribute) == 0x848);
    static_assert(NN_OFFSETOF(Emitter, m_ModuleCount) == 0x40);
    static_assert(NN_OFFSETOF(Emitter, m_ModuleEvents) == 0xb1);
    static_assert(NN_OFFSETOF(Emitter, m_RendererEvents) == 0xb9);
    static_assert(NN_OFFSETOF(Emitter, m_LastEmitTime) == 0xc4);
    static_assert(NN_OFFSETOF(Emitter, m_pParticleUserData) == 0xf0);
    static_assert(NN_OFFSETOF(Emitter, m_pIsRandomWidthUpdateEnabled) == 0x728);
    static_assert(NN_OFFSETOF(Emitter, m_LifespanAttribute) == 0x740);
    static_assert(NN_OFFSETOF(Emitter, m_DirectionAttribute) == 0x788);
    static_assert(NN_OFFSETOF(Emitter, m_RecordLifespan) == 0x878);
    static_assert(NN_OFFSETOF(Emitter, m_RecordSlot24) == 0x938);
    static_assert(NN_OFFSETOF(Emitter, m_SetMatrix) == 0xac0);
    static_assert(NN_OFFSETOF(Emitter, m_LocalMatrix) == 0xa80);
    static_assert(NN_OFFSETOF(Emitter, m_IsFirstCalc) == 0x80);
    static_assert(NN_OFFSETOF(Emitter, m_RendererMaskA0) == 0xa0);
    static_assert(NN_OFFSETOF(Emitter, m_EndTime) == 0xc0);
    static_assert(NN_OFFSETOF(Emitter, m_FadeValue) == 0xd4);
    static_assert(NN_OFFSETOF(Emitter, m_TimeSinceCopy) == 0xe4);
    static_assert(NN_OFFSETOF(Emitter, m_Duration) == 0xec);
    static_assert(NN_OFFSETOF(Emitter, m_pTimeChannel) == 0x108);
    static_assert(NN_OFFSETOF(Emitter, m_EmitterAttributes) == 0x128);
    static_assert(NN_OFFSETOF(Emitter, m_pLiveList) == 0x2c8);
    static_assert(NN_OFFSETOF(Emitter, m_CalcModules) == 0x5f0);
    static_assert(NN_OFFSETOF(Emitter, m_ParticlePreCalcModules) == 0x638);
    static_assert(NN_OFFSETOF(Emitter, m_StateModules) == 0x680);
    static_assert(NN_OFFSETOF(Emitter, m_CalcRenderers) == 0x6b0);
    static_assert(NN_OFFSETOF(Emitter, m_ParticleCalcRenderers) == 0x6f8);
    static_assert(NN_OFFSETOF(System, m_EmitterCalcBegin) == 0xda8);
    static_assert(NN_OFFSETOF(System, m_Duration) == 0x700);
    static_assert(NN_OFFSETOF(Emitter, m_pLifeSlots) == 0x970);
    static_assert(NN_OFFSETOF(Emitter, m_pCpuSlots) == 0x988);

    static_assert(NN_OFFSETOF(EmitterSet, m_EmitterCount) == 0x20);
    static_assert(NN_OFFSETOF(EmitterSet, m_MethodMask) == 0x38);
    static_assert(NN_OFFSETOF(EmitterSet, m_pSortOffset) == 0x50);
    static_assert(NN_OFFSETOF(EmitterSet, m_MatrixAxisX) == 0x70);
    static_assert(NN_OFFSETOF(EmitterSet, m_SortAxis) == 0xa0);
    static_assert(NN_OFFSETOF(EmitterSet, m_OwnerGated) == 0xb5);
    static_assert(NN_OFFSETOF(EmitterSet, m_ppEmitters) == 0xf0);
    static_assert(NN_OFFSETOF(EmitterSet, m_pCullRadius) == 0x108);
    static_assert(NN_OFFSETOF(EmitterSet, m_Buffer) == 0x1d8);
    static_assert(NN_OFFSETOF(EmitterSet, m_World) == 0x270);
    static_assert(NN_OFFSETOF(EmitterSet, m_Scale) == 0x300);
    static_assert(NN_OFFSETOF(EmitterSet, m_Color) == 0x320);
    static_assert(NN_OFFSETOF(EmitterSet, m_Value360) == 0x360);
    static_assert(NN_OFFSETOF(EmitterSet, m_IsFinishPending) == 0x1b);
    static_assert(NN_OFFSETOF(EmitterSet, m_pCalcedSetBits) == 0x48);
    static_assert(NN_OFFSETOF(EmitterSet, m_Index) == 0x5c);
    static_assert(NN_OFFSETOF(EmitterSet, m_IsFadePending) == 0xb2);
    static_assert(NN_OFFSETOF(EmitterSet, m_ppAllEmitters) == 0xc0);
    static_assert(NN_OFFSETOF(EmitterSet, m_IsEmitterListReady) == 0xd0);
    static_assert(NN_OFFSETOF(EmitterSet, m_ppDrawOrder) == 0xd8);
    static_assert(NN_OFFSETOF(EmitterSet, m_Attributes) == 0x148);
    static_assert(NN_OFFSETOF(EmitterSet, m_Color) == 0x320);
    static_assert(NN_OFFSETOF(EmitterSet, m_CalcGroupMask) == 0x358);
    static_assert(NN_OFFSETOF(EmitterSet, m_Time) == 0x390);
    static_assert(NN_OFFSETOF(EmitterSet, m_CatchUpTime) == 0x3ac);
    static_assert(NN_OFFSETOF(EmitterSet, m_EmitterCalcCount) == 0x3d0);
    static_assert(NN_OFFSETOF(Emitter, m_CopyDirtyBegin) == 0x110);
    static_assert(NN_OFFSETOF(Emitter, m_CopyRenderers) == 0x578);
    static_assert(NN_OFFSETOF(System, m_pCalcedSetBits) == 0x10);
    static_assert(NN_OFFSETOF(System, m_BufferCount) == 0x568);
    static_assert(NN_OFFSETOF(System, m_pCalcResource) == 0x5b8);
    static_assert(NN_OFFSETOF(System, m_EsetState) == 0xbf8);
    static_assert(NN_OFFSETOF(System, m_EmitterGpuWrite) == 0xc40);
    static_assert(NN_OFFSETOF(System, m_EsetCalcBegin) == 0xd78);
    static_assert(NN_OFFSETOF(System, m_Wind) == 0xea0);
    static_assert(NN_OFFSETOF(EmitterSet, m_pOwner) == 0x378);
    static_assert(NN_OFFSETOF(EmitterSet, m_pCullState) == 0x380);

    static_assert(NN_OFFSETOF(System, m_pGroupEsets) == 0x20);
    static_assert(NN_OFFSETOF(System, m_GroupCount) == 0x28);
    static_assert(NN_OFFSETOF(System, m_pGroupRanges) == 0x38);
    static_assert(NN_OFFSETOF(System, m_pDrawLists) == 0x50);
    static_assert(NN_OFFSETOF(System, m_pCoreCalcResults) == 0x68);
    static_assert(NN_OFFSETOF(System, m_MaskEntryCount) == 0x70);
    static_assert(NN_OFFSETOF(System, m_PassDraw) == 0x80);
    static_assert(NN_OFFSETOF(System, m_PassDrawEnabled) == 0x480);
    static_assert(NN_OFFSETOF(System, m_pComputeGroups) == 0x4c0);
    static_assert(NN_OFFSETOF(System, m_ComputeGroupCount) == 0x4c8);
    static_assert(NN_OFFSETOF(System, m_pComputeCounts) == 0x4d8);
    static_assert(NN_OFFSETOF(System, m_BufferSlot) == 0x708);
    static_assert(NN_OFFSETOF(System, m_pCoreRingBuffers) == 0x718);
    static_assert(NN_OFFSETOF(System, m_pCoreCursors) == 0x748);
    static_assert(NN_OFFSETOF(System, m_pCoreSortRunStorage) == 0x760);
    static_assert(NN_OFFSETOF(System, m_TextureC) == 0x8a8);
    static_assert(NN_OFFSETOF(System, m_SamplerC) == 0x8b8);
    static_assert(NN_OFFSETOF(System, m_pCoreTexturesA) == 0x900);
    static_assert(NN_OFFSETOF(System, m_pCoreTexturesB) == 0x918);
    static_assert(NN_OFFSETOF(System, m_pDrawKeyFunction) == 0x930);
    static_assert(NN_OFFSETOF(System, m_pParticleSortCallback) == 0x938);
    static_assert(NN_OFFSETOF(System, m_pTextureBindA) == 0x950);
    static_assert(NN_OFFSETOF(System, m_pTextureBindB) == 0x958);
    static_assert(NN_OFFSETOF(System, m_PassBind) == 0x9a0);
    static_assert(NN_OFFSETOF(System, m_EsetCheck) == 0xc58);
    static_assert(NN_OFFSETOF(System, m_RendererCheckCmd) == 0xcb8);
    static_assert(NN_OFFSETOF(System, m_ProgramBind) == 0xcd0);
    static_assert(NN_OFFSETOF(System, m_RendererBind) == 0xce8);
    static_assert(NN_OFFSETOF(System, m_RendererPost) == 0xd00);
    static_assert(NN_OFFSETOF(System, m_ComputePost) == 0xd60);
    static_assert(NN_OFFSETOF(System, m_EsetBegin) == 0xdd8);
    static_assert(NN_OFFSETOF(System, m_EmitterEnd) == 0xe20);
    static_assert(NN_OFFSETOF(System, m_ComputeBegin) == 0xe68);
    static_assert(NN_OFFSETOF(System, m_ComputeEnd) == 0xe80);
    static_assert(NN_OFFSETOF(System, m_DrawPass) == 0x2238);
    static_assert(NN_OFFSETOF(System, m_ViewParamFinishS0) == 0x22d0);
};

}  // namespace nn::vfx
