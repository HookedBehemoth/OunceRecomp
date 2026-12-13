#pragma once

#include "engine/engine_Boundary.h"
#include <string_view>

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_Math.h"
#include "nn/vfx/vfx_EmitterBuffer.h"
#include "nn/vfx/vfx_Heap.h"
#include "nn/vfx/vfx_LinearAllocator.h"
#include "nn/vfx/vfx_StandardHeap.h"
#include "nn/vfx/vfx_ParticleAttribute.h"
#include "nn/vfx/vfx_Random.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_TemporaryBuffer.h"
#include "nn/vfx/vfx_ValueSource.h"

namespace nn::vfx {

struct RendererData;

struct DrawEntry {
    EmitterSet* pEmitterSet = nullptr;
    f32 key = 0.0f;
    u32 zero = 0;
};
static_assert(sizeof(DrawEntry) == 0x10);

class Heap;
class EngineHeap;

struct DrawEntryVector {
    DrawEntry* pBegin = nullptr;
    DrawEntry* pEnd = nullptr;
    DrawEntry* pCapacity = nullptr;
    u64 reserved18 = 0;
    Heap* pHeap = nullptr;

    /// (vfx_draw_list_add: its memory is the game's)
    DrawEntry& Add(const DrawEntry& entry);
    /// f_812b9ab0: room for count entries
    void Reserve(usize count);

    usize size() const { return pEnd >= pBegin ? static_cast<usize>(pEnd - pBegin) : 0; }
    bool empty() const { return pBegin == pEnd; }
    void clear() { pEnd = pBegin; }
    DrawEntry* begin() { return pBegin; }
    DrawEntry* end() { return pEnd; }
    const DrawEntry* begin() const { return pBegin; }
    const DrawEntry* end() const { return pEnd; }
};

static_assert(NN_OFFSETOF(DrawEntryVector, pHeap) == 0x20);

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

/// The game's draw key of an emitter set (the system's +0x930: vfx_step_write sets vfx_draw_key_callback, or none)
GUEST_CODE(vfx_draw_key_callback) f32 CallDrawKey(engine::GuestCode code, EmitterSet* pEmitterSet, const DrawKeyArgs& args);

void SortDrawEntries(DrawEntry* pBegin, DrawEntry* pEnd);

struct CoreDrawList {
    DrawEntryVector* pEntries = nullptr;
    DrawEntryVector* pEntriesCopy = nullptr;   // +0x08: the same vector
    Heap* pHeap = nullptr;                     // +0x10
};
static_assert(sizeof(CoreDrawList) == 0x18);

struct GroupRange {
    s32 begin = 0;
    s32 end = 0;
    u32 count = 0;
};
static_assert(sizeof(GroupRange) == 0x0c);

struct GroupEsets {
    EmitterSet** ppEmitterSets = nullptr;
    u8 reserved08[0x10] = {};
};
static_assert(sizeof(GroupEsets) == 0x18);

class CurveFunctionSource;   // vfx_Curve.h

// What a core's calc jobs add up
struct CoreCalcResult {
    CurveFunctionSource* pCurveFunctions = nullptr;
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
    s32 count = 0;
    s32 capacity = 0;
    u8 ready = 0;
    u8 isFreeNeeded = 0;
    u8 reserved12[6] = {};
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
struct EmitterOwner;
struct EmitterSetOwner;
struct EmitterSetInitInfo;
struct EmitterSetEventInfo;
struct EmitterEventInfo;
struct ModuleCreateInfo;
struct RendererCreateInfo;

struct EmitterSetDestroyInfo;
class DrawModule;
class DrawModuleResource;
struct DrawModuleCreateInfo;
struct EmitterDestroyInfo;
struct ModuleDestroyInfo;
struct RenderInfo;
struct ModuleInitInfo;
struct ModuleStartInfo;
struct RendererInitInfo;
struct RendererStartInfo;
struct AttributeBindInfo;

// The engine's callback object (its vtable is the game's gsys one, 0x370 bytes). A system keeps one list of objects
// for each event (System::RegisterCallbackObjects): an object is in the list when its Uses* answers true, and the
// lists are ordered by GetPriority. The slot of each event is the engine's; vfx_test_callback_layout checks them
class CallbackObject {
public:
    virtual ~CallbackObject() = default;   // +0x00, +0x08
    virtual s32 GetPriority() const { return 0; }   // +0x10: smaller first
    virtual bool OnEmitterSetInit(EmitterSet*, const EmitterSetOwner&, EmitterSetInitInfo&) { return true; }  // +0x18: EsetInit
    virtual bool OnEmitterSetValuesInit(EmitterSet*, const EmitterSetOwner&, EmitterSetEventInfo&) { return true; }  // +0x20: EsetValuesInit
    virtual bool OnEmitterSetEmittersInit(EmitterSet*, const EmitterSetOwner&, EmitterSetEventInfo&) { return true; }  // +0x28: EsetEmittersInit
    virtual void OnEmitterSetInitEnd(EmitterSet*, const EmitterSetOwner&, EmitterSetEventInfo&) {}  // +0x30: EsetInitEnd
    virtual void OnEmitterSetDestroy(EmitterSet*, const EmitterSetDestroyInfo&) {}  // +0x38: EsetDestroy
    virtual bool OnEmitterInit(Emitter*, const EmitterOwner&, EmitterEventInfo&) { return true; }  // +0x40: EmitterInit
    virtual bool OnEmitterModulesInit(Emitter*, const EmitterOwner&, EmitterEventInfo&) { return true; }  // +0x48: EmitterModulesInit
    virtual bool OnEmitterStart(Emitter*, const EmitterOwner&, EmitterEventInfo&) { return true; }  // +0x50: EmitterStart
    virtual void OnEmitterAttributeBind(Emitter*, const EmitterOwner&, EmitterEventInfo&) {}  // +0x58: EmitterAttributeBind
    virtual void OnEmitterDestroy(Emitter*, const EmitterDestroyInfo&) {}  // +0x60: EmitterDestroy
    virtual bool OnModuleCreate(Module*, ModuleResource*, ModuleCreateInfo&) { return true; }  // +0x68: ModuleCreate
    virtual bool OnModuleInit(Module*, ModuleResource*, ModuleInitInfo&) { return true; }  // +0x70: ModuleInit
    virtual bool OnModuleStart(Module*, ModuleResource*, ModuleStartInfo&) { return true; }  // +0x78: ModuleStart
    virtual void OnModuleAttributeBind(Module*, ModuleResource*, AttributeBindInfo&) {}  // +0x80: ModuleAttributeBind
    virtual void OnModuleDestroy(Module*, const ModuleDestroyInfo&) {}  // +0x88: ModuleDestroy
    virtual bool OnRendererCreate(Renderer*, RendererResource*, RendererCreateInfo&) { return true; }  // +0x90: RendererCreate
    virtual bool OnRendererInit(Renderer*, RendererResource*, RendererInitInfo&) { return true; }  // +0x98: RendererInit
    virtual bool OnRendererStart(Renderer*, RendererResource*, RendererStartInfo&) { return true; }  // +0xa0: RendererStart
    virtual void OnRendererAttributeBind(Renderer*, RendererResource*, AttributeBindInfo&) {}  // +0xa8: RendererAttributeBind
    virtual void OnRendererDestroy(Renderer*, const ModuleDestroyInfo&) {}  // +0xb0: RendererDestroy
    virtual bool OnDrawModuleCreate(DrawModule*, DrawModuleResource*, DrawModuleCreateInfo&) { return true; }  // +0xb8: f_80c32140
    virtual void OnDrawModuleDestroy(DrawModule*, const ModuleDestroyInfo&) {}  // +0xc0: DrawModuleDestroy (f_81251d80)
    virtual bool OnParticleInit(ParticleAccessor&, ParticleInitInfo&) { return true; }   // false: the particle dies  // +0xc8: ParticleInit
    virtual void OnParticleKill(ParticleAccessor&, ParticleKillInfo&) {}  // +0xd0: ParticleKill
    virtual EmitterState OnEmitterSetState(f32 step, EmitterSet*, StateCallbackInfo&) { return EmitterState(0); }  // +0xd8: EsetState
    virtual EmitterState OnEmitterState(f32 step, Emitter*, StateCallbackInfo&) { return EmitterState(0); }  // +0xe0: EmitterState
    virtual void OnEvent27(void*, void*, void*) {}  // +0xe8: Event27
    virtual void OnEmitterGpuWrite(Emitter*, EmitterGpuWriteInfo&) {}  // +0xf0: EmitterGpuWrite
    virtual bool CheckEmitterSetDraw(EmitterSet*, EmitterSetInfo&) { return true; }  // +0xf8: EsetCheck
    virtual bool CheckEmitterDraw(Emitter*, EmitterInfo&) { return true; }  // +0x100: EmitterCheck
    virtual void OnRendererPrepare(Renderer*, RenderInfo&) {}  // +0x108: RendererPrepare
    virtual bool CheckRendererDraw(Renderer*, RenderInfo&) { return true; }  // +0x110: RendererCheck
    virtual bool CheckRendererCommand(nn::gfx::CommandBuffer*, Renderer*, RenderInfo&) { return true; }  // +0x118: RendererCheckCmd
    virtual void OnProgramBind(nn::gfx::CommandBuffer*, Renderer*, void* pProgram, RenderInfo&) {}  // +0x120: ProgramBind
    virtual void OnProgramBindArgs(nn::gfx::CommandBuffer*, Renderer*, void* pProgram, CallbackDrawArgs&) {}  // +0x128: ProgramBind
    virtual void OnRendererBind(nn::gfx::CommandBuffer*, Renderer*, RenderInfo&) {}  // +0x130: RendererBind
    virtual void OnRendererBindArgs(nn::gfx::CommandBuffer*, Renderer*, s32 drawPass, u64 methodMask, CallbackDrawArgs&) {}  // +0x138: RendererBind
    virtual void OnPassBind(nn::gfx::CommandBuffer*, Renderer*, s32 drawPass, u64 passBit, CallbackDrawArgs&) {}  // +0x140: PassBind
    virtual void OnRendererPost(nn::gfx::CommandBuffer*, Renderer*, RenderInfo&) {}  // +0x148: RendererPost
    virtual bool CheckCompute(nn::gfx::CommandBuffer*, Emitter*, ComputeInfo&) { return true; }  // +0x150: ComputeCheck
    virtual void OnComputeProgram(nn::gfx::CommandBuffer*, Emitter*, const nn::gfx::Shader*, ComputeInfo&) {}  // +0x158: ComputeProgram
    virtual void OnComputeBind(nn::gfx::CommandBuffer*, Emitter*, ComputeInfo&) {}  // +0x160: ComputeBind
    virtual void OnComputePost(nn::gfx::CommandBuffer*, Emitter*, ComputeInfo&) {}  // +0x168: ComputePost
    virtual void OnEmitterSetCalcBegin(EmitterSet*, EmitterSetCalcInfo&) {}  // +0x170: EsetCalcBegin
    virtual void OnEmitterSetCalcEnd(EmitterSet*, EmitterSetCalcInfo&) {}  // +0x178: EsetCalcEnd
    virtual void OnEmitterCalcBegin(Emitter*, EmitterCalcInfo&) {}  // +0x180: EmitterCalcBegin
    virtual void OnEmitterCalcEnd(Emitter*, EmitterCalcInfo&) {}  // +0x188: EmitterCalcEnd
    virtual void OnEmitterSetDrawBegin(nn::gfx::CommandBuffer*, EmitterSet*, EmitterSetInfo&) {}  // +0x190: EsetBegin
    virtual void OnEmitterSetDrawEnd(nn::gfx::CommandBuffer*, EmitterSet*, EmitterSetInfo&) {}  // +0x198: EsetEnd
    virtual void OnEmitterDrawBegin(nn::gfx::CommandBuffer*, Emitter*, EmitterInfo&) {}  // +0x1a0: EmitterBegin
    virtual void OnEmitterDrawEnd(nn::gfx::CommandBuffer*, Emitter*, EmitterInfo&) {}  // +0x1a8: EmitterEnd
    virtual void OnEvent49(void*, void*, void*) {}  // +0x1b0: Event49
    virtual void OnEvent50(void*, void*, void*) {}  // +0x1b8: Event50
    virtual void OnComputeBegin(nn::gfx::CommandBuffer*, Emitter*, ComputeInfo&) {}  // +0x1c0: ComputeBegin
    virtual void OnComputeEnd(nn::gfx::CommandBuffer*, Emitter*, ComputeInfo&) {}  // +0x1c8: ComputeEnd
    virtual bool UsesPassBind() const { return false; }  // +0x1d0
    virtual bool UsesEmitterSetInit() const { return false; }  // +0x1d8
    virtual bool UsesEmitterSetValuesInit() const { return false; }  // +0x1e0
    virtual bool UsesEmitterSetEmittersInit() const { return false; }  // +0x1e8
    virtual bool UsesEmitterSetInitEnd() const { return false; }  // +0x1f0
    virtual bool UsesEmitterSetDestroy() const { return false; }  // +0x1f8
    virtual bool UsesEmitterInit() const { return false; }  // +0x200
    virtual bool UsesEmitterModulesInit() const { return false; }  // +0x208
    virtual bool UsesEmitterStart() const { return false; }  // +0x210
    virtual bool UsesEmitterAttributeBind() const { return false; }  // +0x218
    virtual bool UsesEmitterDestroy() const { return false; }  // +0x220
    virtual bool UsesModuleCreate() const { return false; }  // +0x228
    virtual bool UsesModuleInit() const { return false; }  // +0x230
    virtual bool UsesModuleStart() const { return false; }  // +0x238
    virtual bool UsesModuleAttributeBind() const { return false; }  // +0x240
    virtual bool UsesModuleDestroy() const { return false; }  // +0x248
    virtual bool UsesRendererCreate() const { return false; }  // +0x250
    virtual bool UsesRendererInit() const { return false; }  // +0x258
    virtual bool UsesRendererStart() const { return false; }  // +0x260
    virtual bool UsesRendererAttributeBind() const { return false; }  // +0x268
    virtual bool UsesRendererDestroy() const { return false; }  // +0x270
    virtual bool UsesDrawModuleCreate() const { return false; }  // +0x278
    virtual bool UsesDrawModuleDestroy() const { return false; }  // +0x280
    virtual bool UsesParticleInit() const { return false; }  // +0x288
    virtual bool UsesParticleKill() const { return false; }  // +0x290
    virtual bool UsesEmitterSetState() const { return false; }  // +0x298
    virtual bool UsesEmitterState() const { return false; }  // +0x2a0
    virtual bool UsesEvent27() const { return false; }  // +0x2a8
    virtual bool UsesEmitterGpuWrite() const { return false; }  // +0x2b0
    virtual bool UsesEmitterSetDrawCheck() const { return false; }  // +0x2b8
    virtual bool UsesEmitterDrawCheck() const { return false; }  // +0x2c0
    virtual bool UsesRendererPrepare() const { return false; }  // +0x2c8
    virtual bool UsesRendererDrawCheck() const { return false; }  // +0x2d0
    virtual bool UsesRendererCommandCheck() const { return false; }  // +0x2d8
    virtual bool UsesProgramBind() const { return false; }  // +0x2e0
    virtual bool UsesRendererBind() const { return false; }  // +0x2e8
    virtual bool UsesRendererPost() const { return false; }  // +0x2f0
    virtual bool UsesComputeCheck() const { return false; }  // +0x2f8
    virtual bool UsesComputeProgram() const { return false; }  // +0x300
    virtual bool UsesComputeBind() const { return false; }  // +0x308
    virtual bool UsesComputePost() const { return false; }  // +0x310
    virtual bool UsesEmitterSetCalcBegin() const { return false; }  // +0x318
    virtual bool UsesEmitterSetCalcEnd() const { return false; }  // +0x320
    virtual bool UsesEmitterCalcBegin() const { return false; }  // +0x328
    virtual bool UsesEmitterCalcEnd() const { return false; }  // +0x330
    virtual bool UsesEmitterSetDrawBegin() const { return false; }  // +0x338
    virtual bool UsesEmitterSetDrawEnd() const { return false; }  // +0x340
    virtual bool UsesEmitterDrawBegin() const { return false; }  // +0x348
    virtual bool UsesEmitterDrawEnd() const { return false; }  // +0x350
    virtual bool UsesEvent49() const { return false; }  // +0x358
    virtual bool UsesEvent50() const { return false; }  // +0x360
    virtual bool UsesComputeBegin() const { return false; }  // +0x368
    virtual bool UsesComputeEnd() const { return false; }  // +0x370
};
static_assert(sizeof(CallbackObject) == 0x08);

// One event's callback objects (f_812b1720 and its siblings make one)
struct CallbackList {
    CallbackObject** ppItems = nullptr;
    s32 count = 0;
    s32 capacity = 0;
    u8 isSetUp = 0;
    u8 isFreeNeeded = 0;
    u8 reserved12[6] = {};

    bool IsPresent() const { return count != 0; }
    s32 size() const { return count > 0 ? count : 0; }
    bool empty() const { return count <= 0; }
    CallbackObject* const* begin() const { return ppItems; }
    CallbackObject* const* end() const { return ppItems + size(); }
};
static_assert(sizeof(CallbackList) == 0x18);
static_assert(NN_OFFSETOF(CallbackList, count) == 0x08);
static_assert(NN_OFFSETOF(CallbackList, isSetUp) == 0x10);

/// A draw pass's callback (the system's +0x80). No code of the game sets one (nor enables a pass's, +0x480)
struct PassDrawCallback {
    engine::GuestCode pFunction{};
    u64 passMask = 0;
};
GUEST_CODE() void CallPassDraw(engine::GuestCode code, nn::gfx::CommandBuffer* pCmd, PassDrawArgs& args);
static_assert(sizeof(PassDrawCallback) == 0x10);

// An attribute buffer's channels (f_812ef8c0)
using AttributeLayout = ResourceList<const struct AttributeChannelDesc*>;
static_assert(sizeof(AttributeLayout) == 0x10);

// The indices of a layout's channels, one for each id, larger ids first (f_812eed00: InitIndexSpan). count is the
// layout's, also when ids repeat
struct IndexSpan {
    u16* pIndices = nullptr;
    s32 count = 0;
    s32 capacity = 0;
    u8 isSetUp = 0;
    u8 isFreeNeeded = 0;
    u8 reserved12[6] = {};
};
static_assert(sizeof(IndexSpan) == 0x18);

class Resource;
struct EmitterOwner;
struct EmitterOwnerState;
struct EmitterSetOwnerState {
    const char* pName = nullptr;                           // +0x00
    const EmitterOwnerState* const* ppEmitterOwners = nullptr;  // +0x08
    s32 emitterCount = 0;                                  // +0x10
    s32 emitterStride = 0;                                 // +0x14
    AttributeLayout ownerLayout{};                         // +0x18: the set owner's channels
    AttributeLayout layout{};                              // +0x28: each set's
    mutable s32 referenceCount = 0;                        // +0x38
    u8 reserved3c[0x58 - 0x3c] = {};
    s32 ownerRecordSize = 0;                               // +0x58
    s32 recordSize = 0;                                    // +0x5c
    u8 ready = 0;                                          // +0x60
    u8 reserved61[7] = {};
};
static_assert(sizeof(EmitterSetOwnerState) == 0x68);
static_assert(NN_OFFSETOF(EmitterSetOwnerState, ready) == 0x60);




struct EmitterOwnerState {
    const char* pName = nullptr;
    AttributeLayout ownerLayout{};
    AttributeLayout emitterLayout{};
    AttributeLayout particleLayout{};
    ResourceList<const char*> moduleNames{};       // +0x38
    ResourceList<const char*> rendererNames{};
    const char* const* ppShaderNames = nullptr;    // +0x58: the compute shaders
    const u8* pShaderKeys = nullptr;               // u64s, shaderKeyStride bytes apart
    const u64* pShaderNameHashes = nullptr;
    s32 shaderCount = 0;
    s32 shaderKeyStride = 0;
    s32 ownerRecordSize = 0;                       // +0x78
    s32 emitterRecordSize = 0;
    s32 particleRecordSize = 0;
    s32 calcType = 0;                  // EmitterCalcType
    u8 ready = 0;
};
static_assert(NN_OFFSETOF(EmitterOwnerState, ready) == 0x88);

struct ParticleAttributeRef;
class Emitter;

// Whose animated values are updated
struct AttributeUpdateArgs {
    void* pOwner = nullptr;   // an Emitter or an EmitterSet
    s32 unk08 = -1;
    u32 reserved0c = 0;
};

enum class ChannelKind : u32;   // vfx_Channel.h

// A channel's type: the engine's own code, the one in the files' descriptors (AttributeChannelDesc) and the one its
// finders compare against. Each engine finder is fixed to one type: an emitter's particle finders f_812f0b30..f_812f0e30
// (its vtable +0x88 Float, +0x90 Float2, +0x98 Float3, +0xa0 Float4, +0xa8 Matrix, +0xb0 Int, +0xb8 Bool) and its
// value finders f_812f0510..f_812f0a50 ask for 0, 1, 2, 3, 5, 6, 7. Scoped, so a number cannot stand in for a type.
// (A ChannelValue's ValueType numbers the same types differently: Matrix 4, Int 5, Bool 6.)
enum class AttributeType : s32 {
    Float = 0,
    Float2 = 1,
    Float3 = 2,
    Float4 = 3,
    Matrix34 = 4,   // 48 bytes in the engine's size table; no finder asks for it
    Matrix = 5,
    Int = 6,
    Bool = 7,
};

// One channel's description in the effect file
struct AttributeChannelDesc {
    u64 id = 0;
    u32 flags = 0;   // 2 bits, 5 bits: the value's type, 20 bits: its place in the record, 5 bits
    u32 value = 0;

    s32 GetKind() const { return static_cast<s32>(flags & 3); }
    AttributeType GetType() const { return static_cast<AttributeType>(flags >> 2 & 0x1f); }
    u32 GetOffset() const { return flags >> 7 & 0xfffff; }
    u8 GetUnk27() const { return static_cast<u8>(flags >> 27); }
    ChannelKind GetChannelKind() const { return ChannelKind(value & 0x3ff); }
    bool IsConstant() const { return (value >> 10 & 1) != 0; }
    u16 GetArgument() const { return static_cast<u16>(value >> 13); }   // a constant's number, or a curve's input
};
static_assert(sizeof(AttributeChannelDesc) == 0x10);

// How a channel's value is computed (vfx_Curve.h)
struct ChannelAnimation {
    const void* pState = nullptr;      // of the curve
    s32 kind = 0;
    u32 reserved0c = 0;
};

// Where a channel's value is, and how it is computed
struct ChannelValue {
    void* pValue = nullptr;
    s32 type = 0;
    u32 reserved0c = 0;
    ChannelAnimation animation{};
};

static_assert(NN_OFFSETOF(ChannelValue, animation) == 0x10);
static_assert(NN_OFFSETOF(ChannelValue, animation) + NN_OFFSETOF(ChannelAnimation, kind) == 0x18);

struct AttributeChannel {
    u64 id = 0;
    ChannelValue value{};
    const AttributeChannelDesc* pDesc = nullptr;
};
static_assert(sizeof(AttributeChannel) == 0x30);

class Emitter;

// The bytes a value of this attribute type takes in a record (vfx_Channel.cpp)
u32 CalcRecordSize(AttributeType type);

// What an attribute buffer is set up for (vfx_attr_buffer_init)
struct AttributeBufferInitInfo {
    ValueSource* pOwner = nullptr;   // an emitter owner, an emitter or a set
    CurveFunctionSource* pCurveFunctions = nullptr;
    u64 unk10 = 0;
    const Resource* pResource = nullptr;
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
    u8 reserved2c[4] = {};
    u8* pStateMemory = nullptr;   // of the channels' states
    u64 stateMemorySize = 0;
    const ChannelValue* const* ppAnimatedValues = nullptr;   // +0x40: the ones that change every frame
    s32 animatedValueCount = 0;
    s32 animatedValueCapacity = 0;
    u8 isAnimatedValueListReady = 0;
    u8 unk51 = 0;
    u8 reserved52[6] = {};
    AttributeChannel* pChannels = nullptr;   // +0x58: larger ids first
    s32 channelCapacity = 0;
    s32 allocatedChannelCount = 0;
    u8 isChannelTableReady = 0;
    u8 unk69 = 0;
    u8 reserved6a[6] = {};
    s32 channelCount = 0;
    u8 isChannelTableChanging = 0;
    u8 reserved75[3] = {};
    void* pChannelMemory = nullptr;
    u64 channelMemorySize = 0;
    u8 isValid = 0;       // f_812f0100
    u8 reserved89[7] = {};

    bool IsValid() const { return (isValid & 1u) != 0; }
    void ClearDirtyRange() {
        dirtyBegin = recordCount - 1;
        dirtyEnd = 0;
    }
    /// f_812f5340 (vfx_Curve.cpp, for the curves the game's effect files use): brings the animated values to their
    /// owner's time
    void UpdateAnimations(const AttributeUpdateArgs& args);

    bool IsEmpty() const { return channelCount == 0; }   // f_812f0110
    /// vfx_Channel.cpp (f_812ef8c0): its table of channels
    bool InitChannels(Allocator& allocator, const AttributeLayout& layout, std::string_view name);
    /// vfx_Channel.cpp (f_812efb80): its records, with the channels' first values
    bool InitRecords(Allocator& allocator, u8* pBuffer, u64 bufferSize, const AttributeLayout& layout,
                     s64 recordStride, const AttributeBufferInitInfo& info, s32 count, std::string_view name);
    /// vfx_Channel.cpp: forgets its memory (f_812f0060), or gives it back to where it came from (f_812eff80)
    void Reset();
    void Finalize(Heap& allocator);
    /// Where a channel of this type is (unchanged when there is none). kind: at least this one
    void FindChannel(ParticleAttributeRef* pOut, u64 id, AttributeType type, s32 kind);
    /// A value that all of them share (vfx_channel_table_find)
    FindResult FindValue(const void** ppOut, u64 id, AttributeType type, s32 kind = 1) const;
    FindResult FindWritableValue(void** ppOut, u64 id, AttributeType type, s32 kind = 1);
    FindResult FindFloat(const f32** ppOut, u64 id) const;
    FindResult FindParticleAttribute(ParticleAttributeRef* pOut, u64 id, AttributeType type);
    /// The channel itself (f_814640c0)
    FindResult FindChannelEntry(const AttributeChannel** ppOut, u64 id, AttributeType type, s32 kind = 1) const;

private:
    static const AttributeChannel& GetChannel(const ChannelValue& value) {
        return *reinterpret_cast<const AttributeChannel*>(reinterpret_cast<const u8*>(&value) -
                                                          NN_OFFSETOF(AttributeChannel, value));
    }
    void LocateValues();
    void InitAnimations(LinearAllocator& allocator, const AttributeBufferInitInfo& info);
    void CopyConstants();
    bool InitAnimatedValues(LinearAllocator& allocator);
    void InitAnimatedBytes();
};
static_assert(NN_OFFSETOF(ParticleAttributeBuffer, isValid) == 0x88);
static_assert(NN_OFFSETOF(ParticleAttributeBuffer, pStateMemory) == 0x30);
static_assert(NN_OFFSETOF(ParticleAttributeBuffer, pChannelMemory) == 0x78);
static_assert(NN_OFFSETOF(ParticleAttributeBuffer, pChannels) == 0x58);
static_assert(NN_OFFSETOF(ParticleAttributeBuffer, channelCount) == 0x70);
static_assert(NN_OFFSETOF(ParticleAttributeBuffer, stride) == 0x10);
static_assert(NN_OFFSETOF(ParticleAttributeBuffer, dirtyBegin) == 0x20);
static_assert(sizeof(ParticleAttributeBuffer) == 0x90);

// The engine's set owner (f_81271230; f_81271340 sets it up, f_81271f80 releases it). Its values are
// found by the channel's own name, and with no parent to ask after it
struct EmitterSetOwner final : public ValueSource {
    FindResult FindFloat(const f32** ppOut, std::string_view name) override;
    FindResult FindFloat3(const nn::util::Float3** ppOut, std::string_view name) override;
    FindResult FindInt(const s32** ppOut, std::string_view name) override;
    FindResult FindBool(const u8** ppOut, std::string_view name) override;
    FindResult FindWritableFloat(f32** ppOut, std::string_view name) override;
    FindResult FindParticleFloat(ParticleAttributeRef* pOut, std::string_view name) override;
    FindResult FindParticleInt(ParticleAttributeRef* pOut, std::string_view name) override;

    ParticleAttributeBuffer* pValues = &attributes;   // +0x08
    ValueSource* pParent = nullptr;                    // +0x10: none
    const char* pName = nullptr;                       // +0x18
    u64 nameLength = 0;
    EmitterOwner** ppEmitterOwners = nullptr;          // +0x28
    s32 emitterOwnerCount = 0;
    s32 emitterOwnerCapacity = 0;
    u8 isEmitterOwnerListSetUp = 0;                    // +0x38
    u8 isEmitterOwnerListFreeNeeded = 0;
    u8 reserved3a[6] = {};
    const Resource* pResource = nullptr;               // +0x40
    const EmitterSetOwnerState* pState = nullptr;
    u8 isReady = 0;                                    // +0x50
    u8 isOccluderCulled = 0;                           // +0x51: an emitter ends, or its end is ignored
    u8 reserved52[6] = {};
    ParticleAttributeBuffer attributes;                // +0x58: the set's own values
    TemporaryBuffer buffer{};                          // +0xe8
    s64 bufferPoolOffset = 0;                          // +0x178
    u64 bufferPoolSize = 0;
    u8 isInPool = 0;                                   // +0x188
    u8 reserved189[7] = {};
    const u8* pIsBoundingDisabled = nullptr;           // +0x190: null when the file has none
    const f32* pBoundingRadius = nullptr;
    const nn::util::Float3* pBoundingOffset = nullptr;
    const f32* pSortingOffset = nullptr;
    u8* pValueMemory = nullptr;                        // +0x1b0
    u64 valueMemorySize = 0;
    AlignedSize memorySize{};          // +0x1c0: a set's, without its emitters' (f_8126ea70)
    AlignedSize gpuMemorySize{};       // +0x1d0: none (f_8126eb50)
    s32* pDrawOrder = nullptr;         // +0x1e0: the emitters a renderer draws, by index
    s32 drawOrderCount = 0;            // +0x1e8
    s32 drawOrderCapacity = 0;         // +0x1ec
    u8 drawOrderSetUp = 0;             // +0x1f0
    u8 drawOrderFreeNeeded = 0;        // +0x1f1
    u8 reserved1f2[6] = {};            // +0x1f2
    void* pEmitterOwnerMemory = nullptr;   // +0x1f8
    u64 emitterOwnerMemorySize = 0;        // +0x200
    IndexSpan recordIndices{};             // +0x208: of the sets' channels (EmitterSetOwnerState::layout)

    bool IsReady() const { return pState ? ((pState->ready & 1u) != 0) : false; }
};
static_assert(sizeof(EmitterSetOwner) == 0x220);
static_assert(NN_OFFSETOF(EmitterSetOwner, pName) == 0x18);
static_assert(NN_OFFSETOF(EmitterSetOwner, ppEmitterOwners) == 0x28);
static_assert(NN_OFFSETOF(EmitterSetOwner, pState) == 0x48);
static_assert(NN_OFFSETOF(EmitterSetOwner, attributes) == 0x58);
static_assert(NN_OFFSETOF(EmitterSetOwner, buffer) == 0xe8);
static_assert(NN_OFFSETOF(EmitterSetOwner, bufferPoolOffset) == 0x178);
static_assert(NN_OFFSETOF(EmitterSetOwner, pIsBoundingDisabled) == 0x190);
static_assert(NN_OFFSETOF(EmitterSetOwner, pValueMemory) == 0x1b0);
static_assert(NN_OFFSETOF(EmitterSetOwner, memorySize) == 0x1c0);
static_assert(NN_OFFSETOF(EmitterSetOwner, pDrawOrder) == 0x1e0);
static_assert(NN_OFFSETOF(EmitterSetOwner, pEmitterOwnerMemory) == 0x1f8);
static_assert(NN_OFFSETOF(EmitterSetOwner, recordIndices) == 0x208);

// The slots of one compute program's binds
struct ComputeVariation {
    const nn::gfx::Shader* pShader = nullptr;
    s8 viewSlot = -1;
    u8 reserved09[3] = {};
    s8 unk0cSlot = -1;
    u8 reserved0d[3] = {};
    s32 unk10 = 9;
    s8 unk14Slot = -1;
    u8 reserved15[3] = {};
    s32 unk18 = 9;
    s8 unk1cSlot = -1;
    u8 reserved1d[3] = {};
    s32 unk20 = 9;
    s8 unk24Slot = -1;
    u8 reserved25[3] = {};
    s32 unk28 = 9;
    s8 unk2cSlot = -1;
    u8 reserved2d[3] = {};
    s32 unk30 = 9;
    s8 unk34Slot = -1;
    u8 reserved35[3] = {};
    s32 unk38 = 9;
    s8 textureCSlot = -1;
    s8 unk3dSlots[0x1a] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
                           -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    u8 reserved57 = 0;
};
static_assert(NN_OFFSETOF(ComputeVariation, viewSlot) == 0x08);
static_assert(NN_OFFSETOF(ComputeVariation, textureCSlot) == 0x3c);
static_assert(sizeof(ComputeVariation) == 0x58);

struct ModuleFactory;
struct EmitterOwnerInitInfo;
struct FloatChannelRef;
struct IntChannelRef;
struct MaxParticleArgs;

struct EmitterOwner final : public ValueSource {
    FindResult FindFloat(const f32** ppOut, std::string_view name) override;
    FindResult FindFloat3(const nn::util::Float3** ppOut, std::string_view name) override;
    FindResult FindInt(const s32** ppOut, std::string_view name) override;
    FindResult FindBool(const u8** ppOut, std::string_view name) override;
    FindResult FindWritableFloat(f32** ppOut, std::string_view name) override;
    FindResult FindParticleFloat(ParticleAttributeRef* pOut, std::string_view name) override;
    FindResult FindParticleInt(ParticleAttributeRef* pOut, std::string_view name) override;
    // A channel's range and animation among its own values (the engine's vtable +0x210 / +0x238)
    FindResult FindFloatChannel(FloatChannelRef* pOut, std::string_view name);
    FindResult FindIntChannel(IntChannelRef* pOut, std::string_view name);
    FindResult FindFloat2(const nn::util::Float2** ppOut, std::string_view name);   // the engine's vtable +0x20

    u8 reserved08[0x10] = {};
    u8 isSetUp = 0;                    // +0x18
    u8 isEndless = 1;                  // its emission modules are all one-time: it does not start again after its duration
                                       // (the constructor f_81267790 sets it; each emission module ands its IsOneTimeEnabled)
    u8 isEndlessIgnored = 0;
    u8 isFinishedByStop = 0;
    u8 reserved1c[4] = {};
    const char* pName = nullptr;       // +0x20
    u64 nameLength = 0;
    const EmitterOwnerState* pState = nullptr;
    const EmitterSetOwner* pSetOwner = nullptr;
    BufferSlots computeSetOwnerSlots{};   // +0x40: the compute shader's buffers
    BufferSlots computeSetSlots{};
    BufferSlots computeRingSlots{};
    BufferSlots computeEmitterSlots{};
    BufferSlots computeBlockSlots{};
    BufferSlots computeBuffer288Slots{};
    s32 computeGroupSize = 1;
    s32 particleLifespan = 0;          // f_8126a170: the longest a particle lives (?)
    s32 particleCapacity = 0;          // f_8126a180
    s32 listEntryCount = 0;            // f_8126a190
    const nn::gfx::Shader* const* ppComputeShaders = nullptr;   // by variation
    u32 computeShaderCount = 0;
    s32 computeShaderCapacity = 0;
    u8 isComputeShaderCountKept = 0;
    u8 unk91 = 0;
    u8 reserved92[6] = {};
    ModuleResource* const* ppModuleResources = nullptr;
    s32 moduleResourceCount = 0;
    s32 moduleResourceCapacity = 0;
    u8 isModuleResourceCountKept = 0;
    u8 unka9 = 0;
    u8 reservedaa[6] = {};
    RendererResource* const* ppRendererResources = nullptr;
    s32 rendererResourceCount = 0;
    s32 rendererResourceCapacity = 0;
    u8 isRendererResourceCountKept = 0;
    u8 unkc1 = 0;
    u8 reservedc2[6] = {};
    TemporaryBuffer buffer{};
    s64 bufferPoolOffset = 0;          // +0x158: the buffer's place in the memory pool
    u64 bufferPoolSize = 0;
    u8 isInPool = 0;
    u8 reserved169[7] = {};
    u8* pValueMemory = nullptr;        // +0x170
    u64 valueMemorySize = 0;
    s8 computeVariationIndices[8] = {};                         // by ComputeInfo::program; -1: none
    const ComputeVariation* pComputeVariations = nullptr;
    s32 computeVariationCount = 0;
    s32 computeVariationCapacity = 0;
    u8 isComputeVariationCountKept = 0;
    u8 unk199 = 0;
    u8 reserved19a[6] = {};
    u64 viewBlockAlignment = 0x100;
    ParticleAttributeBuffer attributes;                         // +0x1a8: the owner's own values
    AlignedSize memorySize{};                                   // +0x238: an emitter's
    AlignedSize gpuMemorySize{};
    u16* pIndices258 = nullptr;                                 // +0x258: of the emitter's channels (?)
    s32 count258 = 0;
    s32 capacity258 = 0;
    u8 isCount258Kept = 0;
    u8 unk269 = 0;
    u8 reserved26a[6] = {};
    u16* pIndices270 = nullptr;                                 // and the particles'
    s32 count270 = 0;
    s32 capacity270 = 0;
    u8 isCount270Kept = 0;
    u8 unk281 = 0;
    u8 reserved282[6] = {};
    // The emitter's parameters the owner has found already (null: look for it)
    const s32* pFollowType = nullptr;                           // +0x288
    const s32* pTimeBasedStartFrame = nullptr;
    const s32* pTimeBasedDuration = nullptr;
    const s32* pDistanceBasedStartFrame = nullptr;
    const s32* pDistanceBasedDuration = nullptr;
    const u8* pIsRandomWidthUpdateEnabled = nullptr;
    const u8* pIsInfiniteLifespan = nullptr;                    // +0x2b8
    const f32* pLifespanRandom = nullptr;
    const f32* pTime = nullptr;
    const f32* pRandomMomentum = nullptr;
    const f32* pAirResistance = nullptr;
    u8 reserved2e0[8] = {};
    const nn::util::Float3* pTransformScale = nullptr;          // +0x2e8
    const nn::util::Float3* pTransformRotation = nullptr;
    const nn::util::Float3* pTransformRandomRotation = nullptr;
    const nn::util::Float3* pTransformPosition = nullptr;
    const nn::util::Float3* pTransformRandomPosition = nullptr;
    u8 reserved310[0x320 - 0x310] = {};
    // The particle channels' ids (vfx_emitter_channel_hashes)
    u64 lifespanId = 0;                                         // +0x320
    u64 birthTimeId = 0;
    u64 positionId = 0;
    u64 directionId = 0;
    u64 deltaId = 0;
    u64 randomValueIds[4] = {};
    u64 emitterMatrixRowIds[3] = {};
    u64 randomMomentumId = 0;

    /// f_81267bc0 (vfx_EmitterOwner.cpp): its values, modules, renderers and compute shader. False: no effect.
    bool Init(const EmitterOwnerState& state, const EmitterOwnerInitInfo& info, std::string_view name);
    /// f_81269920 (vfx_EmitterOwner.cpp): gives back its modules, renderers and GPU buffer
    void Finalize(const struct EmitterOwnerFinalizeInfo& info);
    s32 CalcLifespan() const;                                           // f_812686a0
    s32 CalcParticleCapacity(s32 lifespan) const;                       // f_812687a0
    s32 CountListEntries() const;                                       // f_81269860
    AlignedSize CalcMemorySize() const;                                 // f_8125b300: an emitter's
    AlignedSize CalcGpuMemorySize(const nn::gfx::Device* pDevice, s32 bufferCount) const;   // f_8125b7c0
    bool FindValues();                                                  // f_81268e20
    bool CalcChannelIds();                                              // vfx_emitter_channel_hashes
    u64 CalcChannelId(std::string_view name) const;
    s32 CalcEmitterParticleCount() const;

private:
    bool InitComputeShader(const EmitterOwnerInitInfo& info, LinearAllocator& allocator);
    bool InitValues(const EmitterOwnerInitInfo& info, LinearAllocator& allocator, std::string_view name);
    bool CreateModules(const EmitterOwnerInitInfo& info, LinearAllocator& allocator, s32 count, std::string_view name);
    bool CreateRenderers(const EmitterOwnerInitInfo& info, LinearAllocator& allocator, s32 count, std::string_view name);
    bool CopyIndices(const EmitterOwnerInitInfo& info, LinearAllocator& allocator);
    void CopyFirstValues();
    void FindComputeBuffers();

public:

    bool IsReady() const { return pState ? ((pState->ready & 1u) != 0) : false; }
    // Binds the owner's compute program for info.program, the view's block and the system's texture C
    // (vfx_ComputeProgram.cpp). False: the emitter can't run, and nothing more is bound or dispatched.
    /// The program, the view's block and the noise texture. null: no program, or no room for the block
    const nn::gfx::Shader* BindComputeState(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, ComputeInfo& info) const;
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
static_assert(NN_OFFSETOF(EmitterOwner, ppModuleResources) == 0x98);
static_assert(NN_OFFSETOF(EmitterOwner, pSetOwner) == 0x38);
static_assert(NN_OFFSETOF(EmitterOwner, bufferPoolOffset) == 0x158);
static_assert(NN_OFFSETOF(EmitterOwner, attributes) == 0x1a8);
static_assert(NN_OFFSETOF(EmitterOwner, pIndices258) == 0x258);
static_assert(NN_OFFSETOF(EmitterOwner, ppRendererResources) == 0xb0);
static_assert(NN_OFFSETOF(EmitterOwner, gpuMemorySize) == 0x248);
static_assert(NN_OFFSETOF(EmitterOwner, pFollowType) == 0x288);
static_assert(NN_OFFSETOF(EmitterOwner, pTransformScale) == 0x2e8);
static_assert(NN_OFFSETOF(EmitterOwner, randomMomentumId) == 0x380);

// How an emitter's particles are computed (Emitter +0x20)
enum EmitterCalcType : s32 {
    EmitterCalcType_Cpu = 1,       // by the CPU (its buffer +0x288 is per draw pass)
    EmitterCalcType_Compute = 2,   // by a compute dispatch (Emitter::DispatchCompute)
    EmitterCalcType_Gpu = 3,       // in the draw's shaders
};

// A particle's birth / life slot (Emitter +0x970 points at one per particle record)
struct ParticleLifeSlot {
    f32 birthTime = 0.0f;
    s32 lifespan = 0;
};
static_assert(sizeof(ParticleLifeSlot) == 0x8);

// A particle's CPU slot (Emitter +0x988 points at one per particle record); the attribute sources 3..9 read its
// vectors and values
struct ParticleCpuSlot {
    nn::util::Float3 position{};
    nn::util::Float3 velocity{};
    f32 random0 = 0.0f;
    f32 random1 = 0.0f;
    f32 random2 = 0.0f;
    f32 random3 = 0.0f;
    nn::util::Float3 lastDelta{};
};
static_assert(NN_OFFSETOF(ParticleCpuSlot, random0) == 0x18);
static_assert(NN_OFFSETOF(ParticleCpuSlot, lastDelta) == 0x28);
static_assert(sizeof(ParticleCpuSlot) == 0x34);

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

struct EmitterInitInfo;
struct EmitterGpuMemory;

class Emitter : public ValueSource {
public:
    Emitter() = default;
    explicit Emitter(const EmitterOwner* pOwner);

    FindResult FindFloat(const f32** ppOut, std::string_view name) override;
    FindResult FindFloat3(const nn::util::Float3** ppOut, std::string_view name) override;
    FindResult FindInt(const s32** ppOut, std::string_view name) override;
    FindResult FindBool(const u8** ppOut, std::string_view name) override;
    FindResult FindWritableFloat(f32** ppOut, std::string_view name) override;
    FindResult FindParticleFloat(ParticleAttributeRef* pOut, std::string_view name) override;
    FindResult FindParticleInt(ParticleAttributeRef* pOut, std::string_view name) override;
    // A particle value by its channel's id (vtable +0xd0)
    /// The channel with this id among its values, then its owner's (f_81265670, f_812657b0, f_81265990, f_81263ff0)
    FindResult FindChannel(const AttributeChannel** ppOut, u64 id, AttributeType type) const;
    FindResult FindParticleInt(ParticleAttributeRef* pOut, u64 id);   // f_81263ff0
    FindResult FindFloat2(const nn::util::Float2** ppOut, std::string_view name);   // vtable +0x20
    // A writable Float2 (vtable +0x1a8, f_812646a0) and Float4 (vtable +0x1b8, f_81264840): the particle values', then
    // the emitter values'; no owner's
    FindResult FindWritableFloat2(nn::util::Float2** ppOut, std::string_view name);
    FindResult FindWritableFloat4(nn::util::Float4** ppOut, std::string_view name);
    // A particle value of this type (vtable +0xa0, f_81263970: type 5): the particle values', the emitter values',
    // then its owner's
    FindResult FindParticleValue(ParticleAttributeRef* pOut, std::string_view name, AttributeType type);
    // One record's Float4 among the particle values (vtable +0x180, vfx_particle_set_vec4): marked dirty when it changes
    void SetParticleFloat4(const ParticleAttributeRef& attr, s32 index, const nn::util::Float4& value);
    // One record's value among the particle values (vtable +0x130, f_81264370; +0x158, f_812644e0). The engine aborts
    // for an attribute of another buffer
    f32 GetParticleFloat(const ParticleAttributeRef& attr, s32 index) const;
    s32 GetParticleInt(const ParticleAttributeRef& attr, s32 index) const;
    u64 CalcChannelId(std::string_view name) const;
    void FindParticleFloat3(ParticleAttributeRef* pOut, u64 id) { m_AttributeBuffer.FindChannel(pOut, id, AttributeType::Float3, 1); }

    EmitterCalcType GetCalcType() const { return m_CalcType; }
    bool IsCpuEmitter() const { return m_CalcType == EmitterCalcType_Cpu; }
    bool IsComputeEmitter() const { return m_CalcType == EmitterCalcType_Compute; }
    /// A value of one of its renderers (vfx_renderer_find_float). Its own values first, then its owner's
    // A value of one of its renderers: "<the renderer's class>/<name>" in its own, its emitter and its owner's values
    // (the renderer's vtable +0x18 / +0x40 / +0x48)
    FindResult FindRendererValue(const void** ppOut, const RendererData& renderer, std::string_view name,
                                 AttributeType type) const;
    FindResult FindRendererFloat(const f32** ppOut, const RendererData& renderer, std::string_view name) const;
    FindResult FindRendererInt(const s32** ppOut, const RendererData& renderer, std::string_view name) const;
    FindResult FindRendererBool(const u8** ppOut, const RendererData& renderer, std::string_view name) const;
    void SetComputeMask(u64 mask) { m_ComputeMask = mask; }   // f_8055a200
    u64 GetMethodMask() const { return m_MethodMask; }
    s32 GetLiveCount() const { return m_LiveCount; }
    s32 GetParticleCapacity() const { return m_ComputeParticleCount; }   // the particle record count (the ring's size)
    s32 GetParticleHead() const { return m_ParticleHead; }
    ParticleAttributeRef GetSortValueAttribute() const { return m_SortValueAttribute; }   // f_805e9f50
    ParticleAttributeRef GetLifespanAttribute() const { return m_LifespanAttribute; }     // f_805eabc0
    ParticleAttributeRef GetPositionAttribute() const { return m_PositionAttribute; }     // f_8003d220
    void SetShapeType(s32 type) { m_ShapeType = type; }   // f_81262890
    void SetShapeMeshId(u64 id) { m_ShapeMeshId = id; }   // f_812628a0
    void Destroy(const struct EmitterDestroyInfo& info);   // f_8125e860
    s32 GetShapeType() const { return m_ShapeType; }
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
        rotate.x = nn::util::math::fma(m_RotateRandom.x, m_pRotateRandomRange->x, m_pRotate->x);
        rotate.y = nn::util::math::fma(m_RotateRandom.y, m_pRotateRandomRange->y, m_pRotate->y);
        rotate.z = nn::util::math::fma(m_RotateRandom.z, m_pRotateRandomRange->z, m_pRotate->z);
        return rotate;
    }

    // The emitter's translation (vfx_emitter_translation): as the rotation
    nn::util::Float3 CalcTranslate() const {
        nn::util::Float3 translate;
        translate.x = nn::util::math::fma(m_TranslateRandom.x, m_pTranslateRandomRange->x, m_pTranslate->x);
        translate.y = nn::util::math::fma(m_TranslateRandom.y, m_pTranslateRandomRange->y, m_pTranslate->y);
        translate.z = nn::util::math::fma(m_TranslateRandom.z, m_pTranslateRandomRange->z, m_pTranslate->z);
        return translate;
    }

    ParticleAttributeRef GetDirectionAttribute() const { return m_DirectionAttribute; }   // f_805ec900
    ParticleAttributeRef GetDeltaAttribute() const { return m_DeltaAttribute; }           // f_812605d0
    ParticleAttributeRef GetRandomMomentumAttribute() const { return m_RandomMomentumAttribute; }
    bool IsFadingIn() const { return m_IsFadingIn != 0; }   // f_81262850
    bool IsStopping() const { return m_IsStopping != 0; }   // f_81260450
    bool IsEmissionStopped() const { return m_IsEmissionStopped != 0; }   // f_81262860
    ParticleAttributeRef GetSlot18Attribute() const { return m_Slot18Attribute; }         // f_805e9f90
    ParticleAttributeRef GetSlot1cAttribute() const { return m_Slot1cAttribute; }         // f_805ea930
    ParticleAttributeRef GetSlot20Attribute() const { return m_Slot20Attribute; }         // f_805e9f70
    ParticleAttributeRef GetSlot24Attribute() const { return m_Slot24Attribute; }         // f_812627b0

    // The attribute rows of the emitter matrix a particle keeps (rows 0 / 1 / 2 of a row-major 4x3 matrix;
    // f_812627d0 / f_812627f0 / f_81262810)
    ParticleAttributeRef GetEmitterMatrixRow0Attribute() const { return m_EmitterMatrixRow0Attribute; }
    ParticleAttributeRef GetEmitterMatrixRow1Attribute() const { return m_EmitterMatrixRow1Attribute; }
    ParticleAttributeRef GetEmitterMatrixRow2Attribute() const { return m_EmitterMatrixRow2Attribute; }

    const nn::util::Float3*& ScaleRef() { return m_pScale; }
    const nn::util::Float3*& RotateRef() { return m_pRotate; }
    const nn::util::Float3*& RotateRandomRangeRef() { return m_pRotateRandomRange; }

    void Draw(nn::gfx::CommandBuffer* pCmd, EmitterInfo& emi);
    /// The same for an emitter the engine made
    void DispatchCompute(nn::gfx::CommandBuffer& command, ComputeInfo& info);   // vfx_compute_2x1

    /// The emitter's scale, rotation and translation, without its set's matrix
    nn::util::MatrixColumnMajor4x3f CalcLocalMatrix() const;
    nn::util::MatrixColumnMajor4x3f CalcLocalUnitMatrix() const;   // without the scale
    /// f_812620e0: a particle's emitter matrix by the emitter's follow type: the kept set matrix times the local one
    /// now, or the rows the particle kept (PosOnly: at the emitter's position now)
    nn::util::MatrixColumnMajor4x3f CalcParticleEmitterMatrix(const ParticleAccessor& particle) const;
    /// f_81262490: the same with its axes made unit length (all four lanes of each; a zero axis stays zero)
    nn::util::MatrixColumnMajor4x3f CalcParticleEmitterRotation(const ParticleAccessor& particle) const;
    /// The first particle record from start on (around the ring) whose particle is dead; -1: all live
    s32 FindDeadRecord(s32 start) const;
    /// Emits a batch of particles. False when the records ran out.
    bool EmitParticles(s32 count, const EmitInfo& info);

    /// vfx_emitter_init (vfx_EmitterInit.cpp): its memory, modules, renderers and first values. False: out of memory, or
    /// a module or a callback ended it.
    bool Init(const EmitterOwner& owner, const EmitterInitInfo& info, std::string_view name);
    /// One frame: emits, moves and kills particles, lists the live ones
    void Calc(f32 step, EmitterCalcInfo& info);
    /// The emitter's part of its set's frame
    void CalcInSet(f32 step, EmitterSet* pEmitterSet, const EmitterSetCalcInfo& setInfo, EmitterCalcInfo& info);
    /// Moves the particles of an emitter the CPU computes, and lists them
    void CalcCpuParticles(f32 step, EmitterCalcInfo& info);
    /// Copies what changed, and the emitter's block, to the GPU's buffers
    void WriteGpuData(EmitterGpuWriteInfo& info);
    /// The same for an emitter the engine made (vfx_particle_stream_write)
    void WriteEngineGpuData(const EmitterGpuWriteInfo& info);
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
    bool IsSetUp() const { return (m_IsInitialized & 1) != 0; }
    bool IsFinished() const { return (m_IsFinished & 1u) != 0; }
    f32 GetTime() const { return m_Time; }
    f32 GetFadeValue() const { return m_FadeValue; }   // f_805ea900
    f32 GetFadeScale() const { return m_FadeScale; }   // f_805e9fb0
    f32 GetTimeSinceCopy() const { return m_TimeSinceCopy; }   // f_81262090
    void SetRandom(Random* pRandom) { m_pRandom = pRandom; }   // vfx_emitter_set_random
    f32 GetLastEmitTime() const { return m_LastEmitTime; }
    const nn::util::MatrixColumnMajor4x3f& GetSetMatrix() const { return m_SetMatrix; }
    // Last frame's
    const nn::util::MatrixColumnMajor4x3f& GetPreviousSetMatrix() const { return m_PreviousSetMatrix; }
    const nn::util::MatrixColumnMajor4x3f& GetPreviousLocalMatrix() const { return m_LocalMatrix; }

private:
    bool InitListEntries(LinearAllocator& allocator);
    bool InitEmitterAttributes(const EmitterInitInfo& info, LinearAllocator& allocator, std::string_view name);
    bool CreateModules(const EmitterInitInfo& info, LinearAllocator& allocator);
    bool CreateRenderers(const EmitterInitInfo& info, LinearAllocator& allocator);
    void FindTransform();
    void CollectEvents();
    void ListModulesByEvent();
    void ListRenderersByEvent();
    bool InitModules(const EmitterInitInfo& info);
    void InitEndTime();
    void InitTransformRandom();
    void InitParticleCapacity();
    bool AllocateGpuMemory(const EmitterInitInfo& info, EmitterGpuMemory* pOut);
    bool InitParticles(const EmitterInitInfo& info, LinearAllocator& allocator, EmitterGpuMemory& gpu,
                       std::string_view name);
    bool StartModules(const EmitterInitInfo& info, EmitterGpuMemory& gpu);
    bool InitGpuBuffers(LinearAllocator& allocator, EmitterGpuMemory& gpu, const EmitterInitInfo& info);
    void BindAttributes();
    void BindModuleAttributes(const EmitterInitInfo& info);
    void ListEntries();
    void CopyFirstEmitterValues(s32 bufferCount);

    bool HasModuleEvent(ModuleEvent event) const { return (m_ModuleEventMask >> event & 1) != 0; }
    bool HasRendererEvent(ModuleEvent event) const { return (m_RendererEventMask >> event & 1) != 0; }
    bool IsLifeSlotAlive(s32 record) const;
    void CopyEmitterValues(s32 copy);
    void CopyParticles(s32 copy, s32 bufferCount);
    void WriteBlock(const EmitterGpuWriteInfo& info);
    void WriteBuffers(const EmitterGpuWriteInfo& info);
    void BeginCopyInterval();
    void UpdateState(f32 step, EmitterSet* pEmitterSet, const EmitterSetCalcInfo& setInfo);
    void KillFinishedParticles(const EmitterCalcInfo& info);
    void NotifyKill(ParticleAccessor& particle, ParticleKillInfo& info);
    /// Destroy's kill events: of a CPU emitter's live particles, which then say dead (no m_IsParticlesKilled)
    void NotifyDestroyedParticles(const EmitterDestroyInfo& info);
    bool IsEndReached() const;
    bool CheckFinish(const EmitterCalcInfo& info);
    void KillNewParticle(ParticleAccessor& particle, const ParticleInitInfo& init);

    ParticleAttributeBuffer* m_pParticleAttributes = nullptr;       // +0x08
    ParticleAttributeBuffer* m_pEmitterValueAttributes = nullptr;   // +0x10
    const EmitterOwner* m_pInitOwner = nullptr;                     // +0x18: what Init was given
    EmitterCalcType m_CalcType{};
    u8 m_IsInitialized = 0;
    u8 m_IsFinished = 0;
    u8 m_IsStopping = 0;             // +0x26: emits no more
    u8 m_IsParticlesKilled = 0;
    u64 m_MethodMask = 0;
    const EmitterOwnerState* m_pOwnerState = nullptr;
    Module* const* m_ppModules = nullptr;
    s32 m_ModuleCount = 0;
    s32 m_ModuleCapacity = 0;
    u8 m_IsModuleCountKept = 0;
    u8 m_Unk049 = 0;
    u8 m_Reserved04a[6] = {};
    Renderer* const* m_ppRenderers = nullptr;
    s32 m_RendererCount = 0;
    s32 m_RendererCapacity = 0;
    u8 m_IsRendererCountKept = 0;
    u8 m_Unk061 = 0;
    u8 m_Reserved062[6] = {};
    Random* m_pRandom = nullptr;     // +0x68
    u8 m_Reserved070[0x78 - 0x70] = {};
    s32 m_OwnerParticleCount = 0;    // +0x78: as the owner says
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
    u64 m_ModuleEventMask = 0;       // +0xb0: the events (ModuleEvent) any module has
    u64 m_RendererEventMask = 0;     // and any renderer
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
    s32 m_ParticleUserDataCount = 0;
    s32 m_ParticleUserDataCapacity = 0;
    u8 m_IsParticleUserDataCountKept = 0;
    u8 m_Unk101 = 0;
    u8 m_Reserved102[6] = {};
    f32* m_pTimeChannel = nullptr;   // +0x108
    s32 m_CopyDirtyBegin[3] = {};   // +0x110: by GPU buffer: the particle records it does not have yet: first
    s32 m_CopyDirtyEnd[3] = {};     // and last
    ParticleAttributeBuffer m_EmitterAttributes{};   // the emitter's own values
    EmitterBuffer m_EmitterBuffer{};
    ParticleAttributeBuffer m_AttributeBuffer{};   // handed to the renderers (RenderInfo::pEmitterField1f8)
    EmitterBuffer m_Buffer288{};
    LiveListEntry* m_pLiveList = nullptr;   // +0x2c8
    s32 m_LiveListCapacity = 0;
    s32 m_LiveListMemoryCount = 0;
    u8 m_IsLiveListCountKept = 0;
    u8 m_Unk2d9 = 0;
    u8 m_Reserved2da[6] = {};
    EmitterBuffer m_ParticleBuffer{};
    u8 m_Reserved320[0x4f0 - 0x320] = {};
    EmitterBlock m_EmitterBlock4f0{};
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
    ModuleList m_Unk3Modules{};            // +0x5d8
    ModuleList m_CalcModules{};            // +0x5f0
    ModuleList m_PostCalcModules{};
    ModuleList m_Unk7Modules{};            // +0x620
    ModuleList m_ParticlePreCalcModules{};
    ModuleList m_ParticleCalcModules{};
    ModuleList m_ComputeModules{};
    ModuleList m_StateModules{};           // +0x680
    ModuleList m_Unk3Renderers{};          // +0x698
    ModuleList m_CalcRenderers{};
    ModuleList m_PostCalcRenderers{};
    ModuleList m_Unk7Renderers{};          // +0x6e0
    ModuleList m_ParticleCalcRenderers{};
    ModuleList m_ComputeRenderers{};
    const u8* m_pIsRandomWidthUpdateEnabled = nullptr;   // +0x728: new transform factors for each batch
    const u8* m_pIsInfiniteLifespan = nullptr;
    const s32* m_pFollowType = nullptr;            // +0x738 (EmitterFollowType)
    ParticleAttributeRef m_LifespanAttribute{};    // +0x740
    ParticleAttributeRef m_SortValueAttribute{};   // the birth time (particle sort kinds 1 / 3 order by it)
    ParticleAttributeRef m_PositionAttribute{};    // the particle position (vfx_particle_world_pos)
    ParticleAttributeRef m_DirectionAttribute{};   // +0x788: the emission direction, then the velocity (?)
    ParticleAttributeRef m_DeltaAttribute{};       // +0x7a0: the particle's last move
    ParticleAttributeRef m_Slot18Attribute{};      // +0x7b8
    ParticleAttributeRef m_Slot1cAttribute{};
    ParticleAttributeRef m_Slot20Attribute{};
    ParticleAttributeRef m_Slot24Attribute{};
    ParticleAttributeRef m_EmitterMatrixRow0Attribute{};   // the emitter matrix a particle keeps (EmitterFollowType_None)
    ParticleAttributeRef m_EmitterMatrixRow1Attribute{};
    ParticleAttributeRef m_EmitterMatrixRow2Attribute{};
    ParticleAttributeRef m_RandomMomentumAttribute{};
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
    EmitterListEntry* m_pListEntries = nullptr;    // +0x950
    s32 m_ListEntryCount = 0;
    s32 m_ListEntryCapacity = 0;
    u8 m_IsListEntryCountKept = 0;
    u8 m_Unk961 = 0;
    u8 m_Reserved962[6] = {};
    u8 m_HasListEntries = 0;
    u8 m_Reserved969[7] = {};
    ParticleLifeSlot* m_pLifeSlots = nullptr;   // handed to the renderers (RenderInfo::pEmitterField970)
    s32 m_LifeSlotCount = 0;
    s32 m_LifeSlotCapacity = 0;
    u8 m_IsLifeSlotCountKept = 0;
    u8 m_Unk981 = 0;
    u8 m_Reserved982[6] = {};
    ParticleCpuSlot* m_pCpuSlots = nullptr;     // handed to the renderers (RenderInfo::pEmitterField988)
    s32 m_CpuSlotCount = 0;
    s32 m_CpuSlotCapacity = 0;
    u8 m_IsCpuSlotCountKept = 0;
    u8 m_Unk999 = 0;
    u8 m_Reserved99a[6] = {};
    TemporaryBuffer m_OwnGpuBuffer{};              // +0x9a0: when it is not given GPU memory
    u8 m_Reserveda30[0xa48 - 0xa30] = {};
    u8* m_pEmitterValueMemory = nullptr;           // +0xa48
    s64 m_EmitterValueMemorySize = 0;
    u8* m_pParticleMemory = nullptr;               // the records of an emitter the CPU computes
    s64 m_ParticleMemorySize = 0;
    u8* m_pHeapMemory = nullptr;                   // +0xa68: from the set heap
    s64 m_HeapMemorySize = 0;
    u8 m_IsHeapMemoryOwned = 0;                    // +0xa78: 1: Destroy frees it
    u8 m_Reserveda79[7] = {};
    nn::util::MatrixColumnMajor4x3f m_LocalMatrix{};   // +0xa80: kept for the next frame
    nn::util::MatrixColumnMajor4x3f m_SetMatrix{};    // +0xac0: the set's matrix the emitter keeps (f_812620c0)
    nn::util::MatrixColumnMajor4x3f m_PreviousSetMatrix{};
    s32 m_ShapeType = 0;   // +0xb40
    u32 m_Reservedb44 = 0;
    u64 m_ShapeMeshId = 0;   // +0xb48: the mesh shape's mesh

    friend struct SystemLayoutAssert;
};

static_assert(sizeof(Emitter) == 0xb50);

struct EmitterSetCalcInfo;
struct SetGpuWriteInfo;
struct EmitterInitInfo;
struct InitContext;

// One emitter's part of its set's memory, and when it starts (EmitterSet +0x3f8)
struct EmitterSlot {
    u8* pMemory = nullptr;             // the emitter object, then its memory
    u64 memorySize = 0;
    s64 gpuOffset = 0;                 // in the GPU memory pool
    u64 gpuSize = 0;
    u8 hasGpuMemory = 0;
    u8 reserved21[7] = {};
    s32 startDelay = 0;                // in frames
    u32 reserved2c = 0;
};
static_assert(sizeof(EmitterSlot) == 0x30);
static_assert(NN_OFFSETOF(EmitterSlot, gpuOffset) == 0x10);
static_assert(NN_OFFSETOF(EmitterSlot, hasGpuMemory) == 0x20);
static_assert(NN_OFFSETOF(EmitterSlot, startDelay) == 0x28);

class EmitterSet : public ValueSource {
public:
    EmitterSet();

    FindResult FindFloat(const f32** ppOut, std::string_view name) override;
    FindResult FindFloat3(const nn::util::Float3** ppOut, std::string_view name) override;
    FindResult FindInt(const s32** ppOut, std::string_view name) override;
    FindResult FindBool(const u8** ppOut, std::string_view name) override;
    FindResult FindWritableFloat(f32** ppOut, std::string_view name) override;
    FindResult FindParticleFloat(ParticleAttributeRef* pOut, std::string_view name) override;
    FindResult FindParticleInt(ParticleAttributeRef* pOut, std::string_view name) override;

    bool IsAlive() const { return m_Alive == 1u; }
    bool IsInitPending() const { return m_IsInitPending != 0; }   // +0x19
    bool IsFinished() const { return (m_IsFinished & 1u) != 0; }
    s32 GetNumber() const { return m_Number; }
    void SetIndex(s32 index) { m_Index = index; }
    s32 GetGroupIndex() const { return m_GroupIndex; }
    bool IsFading() const { return m_IsFading != 0; }
    void SetRecreated() { m_Value0b8 = 1; }
    bool IsOwnerGated() const { return (m_OwnerGated & 1u) != 0; }
    bool IsOccluderCullEnabled() const { return m_OccluderCull == 1u; }
    bool IsViewCullEnabled() const { return m_ViewCull == 1u; }
    u8 GetOccluderCull() const { return m_OccluderCull; }
    u8 GetFadingValue() const { return m_IsFading; }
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
    const char* GetName() const { return m_pOwner != nullptr ? m_pOwner->pName : nullptr; }
    Emitter**& EmittersRef() { return m_ppEmitters; }
    s32 GetEmitterCount() const { return m_EmitterCount; }
    const f32 (*GetWorldMatrix() const)[4] { return m_World; }
    const f32* GetScale() const { return m_Scale; }
    const u8* GetCullState() const { return m_pCullState; }
    // The game's data for the set (gsys::VfxSetUserData; the cull state's bytes are its)
    void* GetUserData() const { return const_cast<u8*>(m_pCullState); }
    void SetUserData(void* pData) { m_pCullState = static_cast<const u8*>(pData); }   // f_81271150
    u64 GetValue360() const { return m_Value360; }
    void SetValue368(u64 value) { m_Value368 = value; }   // f_80041520
    f32 GetTime() const { return m_Time; }
    /// f_80041530: a bit of the method mask
    void SetMethodBit(s32 bit, bool isOn) {
        const u64 mask = u64{1} << (bit & 63);
        m_MethodMask = isOn ? (m_MethodMask | mask) : (m_MethodMask & ~mask);
    }
    f32 GetEmissionRateScale() const { return m_EmissionRateScale; }
    f32 GetEmissionIntervalScale() const { return m_EmissionIntervalScale; }
    f32 GetLifeScale() const { return m_LifeScale; }
    u32 GetRandomSeed() const { return m_RandomSeed; }                         // f_812711e0
    f32 GetOutwardSpeedScale() const { return m_OutwardSpeedScale; }           // f_81271010
    f32 GetDirectionalSpeedScale() const { return m_DirectionalSpeedScale; }   // f_81271020
    /// Sets the set's matrix, and from it the axes' lengths and the matrix with unit axes
    GUEST_REPLACE(vfx_eset_set_matrix) void SetMatrix(const nn::util::MatrixColumnMajor4x3f& matrix);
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
    GUEST_REPLACE(vfx_eset_fade) void Fade(bool isForced);
    /// Kills every emitter's particles
    void KillAllParticles(const EmitterCalcInfo& info);
    /// Writes its emitters' GPU data, and lists the emitters to draw
    void WriteGpuData(s32 copy, const SetGpuWriteInfo& info);
    /// The same for a set the engine made (f_81270c20)
    void WriteEngineGpuData(s32 copy, const SetGpuWriteInfo& info);
    /// vfx_eset_create (vfx_EmitterSetCreate.cpp): its memory, its emitters' objects and its first values. Init comes
    /// later, on a calculation thread. False: no room.
    bool Create(const EmitterSetOwner& owner, s32 number, const struct EmitterSetCreateInfo& info);
    GUEST_REPLACE(vfx_eset_destroy) void Destroy(const struct EmitterSetDestroyInfo& info);   // f_81270220
    /// vfx_eset_init (vfx_EmitterSetInit.cpp): its values' buffers, its emitters. False: the set ends.
    bool Init(EmitterSetCalcInfo& info);
    /// f_8126ff40: its emitters that start later
    void InitPendingEmitters(EmitterSetCalcInfo& info);

    /// Adds an emitter's frame to the set's counts and masks
    void AddCalcedEmitter(Emitter& emitter, const EmitterCalcInfo& info);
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
    nn::util::Float4 GetVector330() const { return m_Vector330; }   // f_812710b0: the magnets' target
    const nn::util::Float4& GetParticleScale() const { return m_ParticleScale; }
    const nn::util::Float4& GetAxisLengths() const { return m_AxisLengths; }
    const nn::util::Float4& GetVector2c0() const { return m_Vector2c0; }

private:
    bool CreateMemory(const EmitterSetOwner& owner, const EmitterSetCreateInfo& info, LinearAllocator& allocator);
    bool CreateLists(const EmitterSetOwner& owner, LinearAllocator& setAllocator, LinearAllocator& allocator);
    bool CreateGpuMemory(const EmitterSetOwner& owner, const EmitterSetCreateInfo& info);
    bool CreateEmitters(const EmitterSetOwner& owner);
    void ResetValues();
    bool InitValues(LinearAllocator& allocator, const struct EmitterSetInitInfo& init, std::string_view name);
    bool InitEmitterSlots(EmitterInitInfo& emitterInit, std::string_view name);
    void SetEmitterMemory(EmitterInitInfo& emitterInit, s32 index, u8* pGpuMemory) const;
    bool IsGpuWriteNeeded() const;
    void ListDrawnEmitters();
    EmitterGpuWriteInfo MakeGpuWriteInfo(s32 copy, const SetGpuWriteInfo& setInfo);
    bool FindBounds();
    bool IsFinishDeferred() const;
    bool AreAllEmittersFinished() const;

    ParticleAttributeBuffer* m_pValueAttributes = nullptr;   // +0x08
    const EmitterSetOwner* m_pValueOwner = nullptr;          // +0x10: the same owner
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
    s32 m_Number = 0;                   // +0x58: how many sets were made before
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
    u8 m_Value0b6 = 1;
    u8 m_Value0b7 = 0;
    u8 m_Value0b8 = 0;                  // 1: made again
    u8 m_Reserved0b9[0xc0 - 0xb9] = {};
    Emitter** m_ppAllEmitters = nullptr;
    s32 m_AllEmitterCount = 0;
    s32 m_AllEmitterCapacity = 0;
    u8 m_IsEmitterListReady = 0;        // +0xd0
    u8 m_IsEmitterListFreeNeeded = 0;
    u8 m_Reserved0d2[6] = {};
    Emitter** m_ppDrawOrder = nullptr;  // +0xd8: the emitters in the order they are drawn
    s32 m_DrawOrderSize = 0;
    s32 m_DrawOrderCapacity = 0;
    u8 m_IsDrawOrderReady = 0;
    u8 m_IsDrawOrderFreeNeeded = 0;
    u8 m_Reserved0ea[6] = {};
    Emitter** m_ppEmitters = nullptr;   // +0xf0: the emitters to draw
    s32 m_EmittersSize = 0;
    s32 m_EmittersCapacity = 0;
    u8 m_IsEmittersReady = 0;
    u8 m_IsEmittersFreeNeeded = 0;
    u8 m_Reserved102[6] = {};
    const f32* m_pCullRadius = nullptr;
    const f32* m_pCullCentre = nullptr;
    u8 m_Reserved118[0x148 - 0x118] = {};
    ParticleAttributeBuffer m_Attributes{};   // +0x148: the set's own values
    TemporaryBuffer m_Buffer{};
    u8 m_Reserved268[0x270 - 0x268] = {};
    f32 m_World[4][4] = {};
    nn::util::Float4 m_AxisLengths{};   // +0x2b0: the matrix's axes' lengths; w 0
    nn::util::Float4 m_Vector2c0{};
    nn::util::Float4 m_Vector2d0{};
    nn::util::Float4 m_Vector2e0{};
    nn::util::Float4 m_ParticleScale{};   // +0x2f0
    f32 m_Scale[3] = {};
    f32 m_ScaleW = 0.0f;
    nn::util::Float4 m_Vector310{};
    nn::util::Float4 m_Color{};         // +0x320
    nn::util::Float4 m_Vector330{};
    u64 m_RendererMaskA0 = 0;           // +0x340: its emitters'
    u64 m_RendererMaskA8 = 0;
    u64 m_Value350 = 0;
    u64 m_CalcGroupMask = 0;            // +0x358 (?)
    u64 m_Value360 = 0;
    u64 m_Value368 = 0;
    InitContext* m_pContext = nullptr;  // +0x370
    const EmitterSetOwner* m_pOwner = nullptr;
    const u8* m_pCullState = nullptr;
    s64 m_BufferPoolOffset = 0;         // +0x388: m_Buffer's place in the memory pool
    f32 m_Time = 0.0f;                  // +0x390
    f32 m_EmissionRateScale = 1.0f;
    f32 m_EmissionIntervalScale = 1.0f;
    f32 m_LifeScale = 1.0f;
    f32 m_OutwardSpeedScale = 1.0f;     // +0x3a0: of a new particle's velocity away from the emitter
    f32 m_DirectionalSpeedScale = 1.0f;
    f32 m_Value3a8 = 1.0f;
    f32 m_CatchUpTime = 0.0f;           // +0x3ac: to calculate before the next step
    f32 m_Duration = 0.0f;
    u32 m_RandomSeed = 0;               // +0x3b4
    u64 m_Value3b8 = 0;
    s32 m_CalcedEmitterCount = 0;       // +0x3c0: this frame's counts
    s32 m_CpuParticleCount = 0;
    s32 m_ComputeParticleCount = 0;
    s32 m_GpuParticleCount = 0;
    s32 m_EmitterCalcCount = 0;
    u8 m_Reserved3d4[4] = {};
    u8* m_pValueMemory = nullptr;       // +0x3d8
    u64 m_ValueMemorySize = 0;
    u8* m_pMemory = nullptr;            // +0x3e8: all its memory
    u64 m_MemorySize = 0;
    EmitterSlot* m_pEmitterSlots = nullptr;
    s32 m_EmitterSlotCount = 0;
    s32 m_EmitterSlotCapacity = 0;
    u8 m_IsEmitterSlotsReady = 0;
    u8 m_IsEmitterSlotsFreeNeeded = 0;
    u8 m_Reserved40a[6] = {};
    TemporaryBuffer m_EmitterGpuBuffer{};   // +0x410: the emitters' GPU memory
    s64 m_EmitterGpuPoolOffset = 0;     // +0x4a0: its place in the memory pool
    u8* m_pSetupMemory = nullptr;       // +0x4a8: for Init
    u64 m_SetupMemorySize = 0;
    u64 m_Value4b8 = 0;                 // for the setup only
    u64 m_UserData = 0;                 // the CreateEmitterSet caller's
    s32 m_Value4c8 = 0;
    u32 m_Reserved4cc = 0;
    u8 m_Reserved4d0[0x10] = {};

    friend struct SystemLayoutAssert;
};

// What the calc jobs get from the system's resource at +0x5b8 (RuntimeManager)
struct CalcResource {
    u8 reserved00[0x10] = {};
    CurveFunctionSource* pCurveFunctions = nullptr;   // +0x10 (f_81277290)
    ModuleFactory* pModuleFactory = nullptr;          // +0x18
};

struct SystemInfo;
struct TextureResource;

/// Where GPU memory comes from
/// GPU memory: places in a memory pool. The engine's interface (DefaultMemoryPoolHeap's vtable), the slots libs calls;
/// the others (+0x28 all frees done, +0x30 every deferred free now, +0x40..+0x50 and +0x60 its sizes) have no caller
class GpuHeap {
public:
    virtual ~GpuHeap() = default;                                       // +0x00, +0x08
    virtual s64 Allocate(u64 size, u64 alignment) { return -1; }        // +0x10: where in the pool; < 0: no room
    virtual void Free(s64) {}                                           // +0x18
    virtual void Swap() {}                                              // +0x20
    virtual void* GetMemoryPool() { return nullptr; }                   // +0x38
    virtual u32 GetMemoryPoolType() { return 0; }                       // +0x58
};


/// The game's code that finds a texture an effect file lacks, by its number (the context's +0x70: gsys sets vfx_texture_fallback_callback,
/// with f_812ac500), and that gives it back (+0x78: vfx_texture_release_callback, with f_812ac510)
GUEST_CODE(vfx_texture_fallback_callback) void CallTextureFallback(engine::GuestCode code, const TextureResource** ppOut, u64 textureId,
                                                u64 userData);
GUEST_CODE(vfx_texture_release_callback) void CallTextureRelease(engine::GuestCode code, u64 textureId, u64 userData);
/// The game's code that registers a sampler's descriptor (SystemInfo::values[0]: gsys' vfx_sampler_register_callback) and a texture view's
/// ([2]: vfx_texture_view_register_callback), each with its user data ([1], [3])
GUEST_CODE(vfx_sampler_register_callback) void CallSamplerRegister(engine::GuestCode code, nn::gfx::DescriptorSlot* pSlot,
                                                const nn::gfx::SamplerInfo* pInfo, u64 userData);
GUEST_CODE(vfx_texture_view_register_callback) void CallTextureViewRegister(engine::GuestCode code, nn::gfx::DescriptorSlot* pSlot,
                                                    const void* pView, u64 userData);
/// The game's code given each shader program before it is made (the system's +0x948: gsys_vfx_mgr_init sets vfx_shader_program_callback_nothing,
/// which returns at once, with f_8087ae40)
GUEST_CODE(vfx_shader_program_callback_nothing) void CallShaderProgramCallback(engine::GuestCode code, const nn::gfx::Device* pDevice,
                                                      nn::gfx::ResShaderProgram* pProgram);

/// What every system's effects share
struct InitContext {
    const nn::gfx::Device* pDevice = nullptr;
    Random random{};                                   // +0x08 (f_81277640)
    u64 unk28 = 0;                                     // f_81277630
    // The heaps as the engine sees them (the game reads them back: f_8087d9e0, f_80ba11b0). Libs allocates through
    // GetHostHeap / GetHostSetHeap, never through these
    Heap* pHeap = nullptr;                             // the files and what is made from them
    Heap* pSetHeap = nullptr;                          // the sets
    GpuHeap* pGpuHeap = nullptr;
    GpuHeap* pGpuHeap2 = nullptr;
    u8 reserved50[0x20] = {};
    engine::GuestCode pTextureFallback{};              // +0x70 (CallTextureFallback)
    engine::GuestCode pTextureRelease{};               // +0x78 (f_81277670): gives back what the fallback gave
    u8 ready = 0;
    u8 reserved81[7] = {};

    bool Init(const nn::gfx::Device* pDevice, Heap* pHeap, Heap* pSetHeap, const SystemInfo& info,
              std::string_view name);
    void Finalize();
    /// The heaps libs allocates from: its system's (a context is only ever its system's member, System +0x5c0)
    Heap* GetHostHeap() const;
    Heap* GetHostSetHeap() const;
};
static_assert(sizeof(InitContext) == 0x88);
static_assert(NN_OFFSETOF(InitContext, pGpuHeap) == 0x40);
static_assert(NN_OFFSETOF(InitContext, pTextureFallback) == 0x70);

struct EmitterDestroyInfo {
    InitContext* pContext = nullptr;   // +0x00
    System* pSystem = nullptr;         // +0x08
    EmitterSet* pEmitterSet = nullptr; // +0x10
    u64 userData = 0;                     // +0x18
};
static_assert(sizeof(EmitterDestroyInfo) == 0x20);

/// What an emitter's modules and renderers are finalized with (Emitter::Destroy builds it)
struct ModuleDestroyInfo {
    InitContext* pContext = nullptr;   // +0x00
    System* pSystem = nullptr;         // +0x08
    EmitterSet* pEmitterSet = nullptr; // +0x10
    Emitter* pEmitter = nullptr;       // +0x18
    u64 userData = 0;                  // +0x20
};
static_assert(sizeof(ModuleDestroyInfo) == 0x28);

struct EmitterSetHandle {
    /// The set (vfx_handle_eset)
    GUEST_REPLACE(vfx_handle_eset) EmitterSet* GetEmitterSet() const;
    /// Whether the set is still the one the handle was made for, alive and not finished (vfx_handle_is_alive)
    GUEST_REPLACE(vfx_handle_is_alive) bool IsAlive() const;

    EmitterSet* pSet = nullptr;   // +0x00
    s32 number = -1;              // +0x08
    s32 groupIndex = -1;          // +0x0c
    s32 resourceId = -1;          // +0x10
    u32 reserved14 = 0;           // +0x14
};
static_assert(sizeof(EmitterSetHandle) == 0x18);

struct EmitterSetDestroyInfo {
    InitContext* pContext = nullptr;   // +0x00
    System* pSystem = nullptr;         // +0x08
    u64 userData = 0;                     // +0x10
};
static_assert(sizeof(EmitterSetDestroyInfo) == 0x18);

struct SystemInfo {
    u8 reserved00[0x10] = {};
    // +0x10..+0x48: Initialize copies them to the System's +0x960. [0] the sampler register (game code), [1] its user
    // data, [2] the texture view register, [3] its user data (System::EntryResource). gsys' (f_8087b940): vfx_sampler_register_callback,
    // 0, vfx_texture_view_register_callback, 0, f_836d3530, 0, f_836d34f0, 0
    u64 values[8] = {};
    u64 gpuHeapSize = 0;                // +0x50
    u64 gpuHeap2Size = 0;               // +0x58
    u64 sortBufferSize = 0;             // +0x60: each worker's sort storage (f_812baf30)
    u64 sortBufferAlignment = 0;        // +0x68 (f_812baf40)
    u64 temporaryBufferSize = 0;        // +0x70: each worker's ring buffer, one copy
    s32 bufferCount = 2;                // +0x78
    s32 groupCount = 0;                 // +0x7c
    s32 coreCount = 1;                  // +0x80
    s32 coreCountA = 1;                 // +0x84
    s32 coreCountB = 1;                 // +0x88
    s32 maxEmitterSetCount = 0;         // +0x8c (f_8087bec0)
    s32 maxResourceCount = 0;           // +0x90 (f_812baed0)
    s32 internalResourceCount = 0;      // +0x94 (f_812baf50)
    s32 ringBufferPoolProperty = 0;     // +0x98: the ring buffers' memory pools' flags (f_812baf60)
    s32 ringBufferGpuAccess = 0;        // +0x9c: the ring buffers' use (f_812baf70)
    u8 reservedA0[0xc4 - 0xa0] = {};
    u8 ringBuffersForBothCores = 0;     // +0xc4: a ring buffer for each core of A and of B, else max(A, B) (f_812baf80)
    u8 sortStoragesForBothCores = 0;    // +0xc5: a sort storage for each core of A and of B, else max(cores, R)
    u8 reservedC6[2] = {};              // (Initialize copies 0xc6 bytes)
};
static_assert(sizeof(SystemInfo) == 0xc8);
static_assert(NN_OFFSETOF(SystemInfo, values) == 0x10);
static_assert(NN_OFFSETOF(SystemInfo, ringBuffersForBothCores) == 0xc4);
static_assert(NN_OFFSETOF(SystemInfo, temporaryBufferSize) == 0x70);
static_assert(NN_OFFSETOF(SystemInfo, ringBufferPoolProperty) == 0x98);

/// The System's copy of its SystemInfo (+0x4f0)
struct SystemGpuInfo : SystemInfo {};
static_assert(sizeof(SystemGpuInfo) == 0xc8);

// What RuntimeManager::Initialize (f_80f6bcb0) is given; a null one is made (f_81277300, f_81277310)
struct RuntimeManagerInfo {
    ModuleFactory* pModuleFactory = nullptr;          // +0x00
    CurveFunctionSource* pCurveFunctions = nullptr;   // +0x08
};
static_assert(sizeof(RuntimeManagerInfo) == 0x10);

class RuntimeManager {
public:
    bool Initialize(const RuntimeManagerInfo& info);
    /// f_812772a0: the factory from now on; a default one the manager made goes back to its heap
    void SetModuleFactory(ModuleFactory* pFactory);
    void Finalize();
    bool IsInitialized() const { return m_IsInitialized != 0; }
    CurveFunctionSource* GetCurveFunctions() const { return m_pCurveFunctions; }
    ModuleFactory* GetModuleFactory() const { return m_pModuleFactory; }
    Heap* GetHeap() { return m_DefaultHeap.ready != 0 ? &m_DefaultHeap : nullptr; }
    void SetMemory(u8* pMemory, u64 size) {
        m_pHeapMemory = pMemory;
        m_HeapMemorySize = size;
    }

private:
    // The heap the manager makes in its memory (ctor f_80f6bc20, Initialize f_814e5540): its allocator part is at
    // +0x28, where the engine's defaults are allocated from. It hands out the primary heap's memory.
    class DefaultHeap final : public Heap {
    public:
        StandardHeap primary;                         // +0x10: over the manager's memory
        void* pObject = nullptr;                      // +0x80: a 0x48-byte object made when the secondary heap has memory
        u8 reserved88[0x10] = {};                     // +0x88: {vtable, pointer} (users not known)
        StandardHeap secondary;                       // +0x98: never given memory by the manager
        u8 reserved108[0x10] = {};                    // +0x108: {vtable, pointer}
        u8 ready = 0;                                 // +0x118
        u8 reserved119[7] = {};

        void Free(void* pPtr) override { primary.Free(pPtr); }
        void* Allocate(u64 size, u64 alignment) override { return primary.Allocate(size, alignment); }
        u64 GetFreeSize() const override { return primary.GetAllocatableSize(); }
        s32 GetAllocationCount() const override { return primary.GetAllocationCount(); }
        u64 GetUsedSize() const override { return primary.GetUsedSize(); }
        u64 GetSize() const override { return primary.GetSize(); }
        bool IsFreeNeeded() override { return true; }
    };
    static_assert(sizeof(DefaultHeap) == 0x120);

    struct ResourceRegistry {
        u8 ready = 0;                                 // +0x00
        u8 reserved01[7] = {};
        Heap* pHeap = nullptr;                        // +0x08
        std::string_view initFunc{};                  // +0x10
        void* pEntry = nullptr;                       // +0x20
        u64 reserved28 = 0;
        Allocator* pAllocator = nullptr;              // +0x30
    };
    static_assert(sizeof(ResourceRegistry) == 0x38);

    RuntimeManagerInfo m_Info{};                      // +0x00
    CurveFunctionSource* m_pCurveFunctions = nullptr; // +0x10
    ModuleFactory* m_pModuleFactory = nullptr;        // +0x18
    DefaultHeap m_DefaultHeap{};                      // +0x20
    u8* m_pHeapMemory = nullptr;                      // +0x140
    u64 m_HeapMemorySize = 0;                         // +0x148
    u8 m_IsInitialized = 0;                           // +0x150
    u8 m_Reserved151[7] = {};
    ResourceRegistry m_Registry{};                    // +0x158; the gsys manager's factory follows at +0x190

    friend struct RuntimeManagerLayoutAssert;
};

struct RuntimeManagerLayoutAssert {
    static_assert(NN_OFFSETOF(RuntimeManager, m_pCurveFunctions) == 0x10);
    static_assert(NN_OFFSETOF(RuntimeManager, m_pModuleFactory) == 0x18);
    static_assert(NN_OFFSETOF(RuntimeManager, m_DefaultHeap) == 0x20);
    static_assert(NN_OFFSETOF(RuntimeManager, m_pHeapMemory) == 0x140);
    static_assert(NN_OFFSETOF(RuntimeManager, m_IsInitialized) == 0x150);
    static_assert(NN_OFFSETOF(RuntimeManager, m_Registry) == 0x158);
    static_assert(sizeof(RuntimeManager) == 0x190);
};

class System {
public:
    TextureBindCallback GetTextureBindCallbackA() const { return m_pTextureBindA; }
    TextureBindCallback GetTextureBindCallbackB() const { return m_pTextureBindB; }

    bool HasPassBindCallbacks() const { return m_PassBind.IsPresent(); }

    bool IsPassDrawEnabled(s32 pass) const {
        return (m_PassDrawEnabled[pass] & 1u) != 0;
    }

    /// A set's frame, when the group mask names its group (vfx_calc_job)
    GUEST_REPLACE(vfx_calc_job) void CalcEmitterSet(f32 step, EmitterSet* pEmitterSet, u64 groupMask, s32 core);
    /// What was asked of a set before it was drawn: it ends, or its emitters stop
    void ProcessPendingFinish(EmitterSet* pEmitterSet);
    void InvokeEmitterSetCalcBegin(EmitterSet* pEmitterSet, EmitterSetCalcInfo& info);
    void InvokeEmitterSetCalcEnd(EmitterSet* pEmitterSet, EmitterSetCalcInfo& info);
    EmitterState CheckEmitterSetState(f32 step, EmitterSet* pEmitterSet, StateCallbackInfo& info);
    EmitterState CheckEmitterState(f32 step, Emitter* pEmitter, StateCallbackInfo& info);
    void InvokeEmitterGpuWrite(Emitter* pEmitter, EmitterGpuWriteInfo& info);
    bool IsSetCopied(s32 index) const;
    void ClearSetCopied(s32 index);

    s32 GetBufferCount() const { return m_GpuInfo.bufferCount; }
    SystemGpuInfo& GpuInfoRef() { return m_GpuInfo; }
    nn::util::Float4 GetWind() const { return m_Wind; }         // vfx_system_wind_get
    void SetWind(const nn::util::Float4& wind) { m_Wind = wind; }
    f32 GetDuration() const { return m_Duration; }
    bool InvokeEmitterSetInit(EmitterSet* pEmitterSet, const EmitterSetOwner& owner, EmitterSetInitInfo& info);
    bool InvokeEmitterSetValuesInit(EmitterSet* pEmitterSet, const EmitterSetOwner& owner, EmitterSetEventInfo& info);
    bool InvokeEmitterSetEmittersInit(EmitterSet* pEmitterSet, const EmitterSetOwner& owner, EmitterSetEventInfo& info);
    void InvokeEmitterSetInitEnd(EmitterSet* pEmitterSet, const EmitterSetOwner& owner, EmitterSetEventInfo& info);
    bool InvokeEmitterInit(Emitter* pEmitter, const EmitterOwner& owner, EmitterEventInfo& info);
    bool InvokeEmitterModulesInit(Emitter* pEmitter, const EmitterOwner& owner, EmitterEventInfo& info);
    bool InvokeEmitterStart(Emitter* pEmitter, const EmitterOwner& owner, EmitterEventInfo& info);
    void InvokeEmitterAttributeBind(Emitter* pEmitter, const EmitterOwner& owner, EmitterEventInfo& info);
    bool InvokeModuleCreate(Module* pModule, ModuleResource* pResource, ModuleCreateInfo& info);
    bool InvokeModuleInit(Module* pModule, ModuleResource* pResource, ModuleInitInfo& info);
    bool InvokeModuleStart(Module* pModule, ModuleResource* pResource, ModuleStartInfo& info);
    void InvokeModuleAttributeBind(Module* pModule, ModuleResource* pResource, AttributeBindInfo& info);
    bool InvokeRendererCreate(Renderer* pRenderer, RendererResource* pResource, RendererCreateInfo& info);
    // f_812ac750, f_812ad3e0: the draw module's creation; false: no renderer
    bool HasDrawModuleCreateCallbacks() const { return m_DrawModuleCreate.count != 0; }
    // The destroy events of an emitter's parts (f_812ad0c0, f_812ad380, f_812ad480; the counts' tests f_812ac760 ...)
    bool HasEmitterSetDestroyCallbacks() const { return m_EsetDestroy.count != 0; }   // f_812ac650
    void InvokeEmitterSetDestroy(EmitterSet* pEmitterSet, const EmitterSetDestroyInfo& info);   // f_812acb40
    /// f_812ac490: a destroyed set's reference to its resource, given back two swaps later
    void ReleaseResourceLater(const Resource* pResource) { m_DeferredRefQueue.Push(pResource); }
    bool HasEmitterDestroyCallbacks() const { return m_EmitterDestroy.count != 0; }
    void InvokeEmitterDestroy(Emitter* pEmitter, const EmitterDestroyInfo& info);
    bool HasModuleDestroyCallbacks() const { return m_ModuleDestroy.count != 0; }
    void InvokeModuleDestroy(Module* pModule, const ModuleDestroyInfo& info);
    bool HasRendererDestroyCallbacks() const { return m_RendererDestroy.count != 0; }
    void InvokeRendererDestroy(Renderer* pRenderer, const ModuleDestroyInfo& info);
    bool HasDrawModuleDestroyCallbacks() const { return m_DrawModuleDestroy.count != 0; }
    void InvokeDrawModuleDestroy(DrawModule* pModule, const ModuleDestroyInfo& info);
    bool InvokeDrawModuleCreate(DrawModule* pModule, DrawModuleResource* pResource, DrawModuleCreateInfo& info);
    bool InvokeRendererInit(Renderer* pRenderer, RendererResource* pResource, RendererInitInfo& info);
    bool InvokeRendererStart(Renderer* pRenderer, RendererResource* pResource, RendererStartInfo& info);
    void InvokeRendererAttributeBind(Renderer* pRenderer, RendererResource* pResource, AttributeBindInfo& info);
    void InvokeEmitterCalcBegin(Emitter* pEmitter, EmitterCalcInfo& info);
    void InvokeEmitterCalcEnd(Emitter* pEmitter, EmitterCalcInfo& info);
    bool HasParticleInitCallbacks() const { return m_ParticleInit.IsPresent(); }
    bool HasParticleKillCallbacks() const { return m_ParticleKill.IsPresent(); }
    bool InvokeParticleInit(ParticleAccessor& particle, ParticleInitInfo& info);
    void InvokeParticleKill(ParticleAccessor& particle, ParticleKillInfo& info);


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
    engine::GuestCode GetParticleSortCallback() const { return m_pParticleSortCallback; }   // f_812ae180
    const void* GetWindCalcOverride() const { return m_pWindCalcOverride; }   // f_812ae190
    engine::GuestCode GetShaderProgramCallback() const { return m_pShaderProgramCallback; }   // f_812ae1a0
    TextureBindCallback& TextureBindCallbackARef() { return m_pTextureBindA; }
    TextureBindCallback& TextureBindCallbackBRef() { return m_pTextureBindB; }

    // Builds every event's list of the objects that use it, ordered by priority (f_8087a760). The lists' memory is the
    // context heap's
    bool RegisterCallbackObjects(CallbackObject* const* ppObjects, u64 count);
    CallbackList& PassBindCallbacksRef() { return m_PassBind; }
    CallbackList& EsetCheckCallbacksRef() { return m_EsetCheck; }
    CallbackList& EmitterCheckCallbacksRef() { return m_EmitterCheck; }
    CallbackList& RendererPrepareCallbacksRef() { return m_RendererPrepare; }
    CallbackList& RendererCheckCallbacksRef() { return m_RendererCheck; }
    CallbackList& RendererCheckCmdCallbacksRef() { return m_RendererCheckCmd; }
    CallbackList& ProgramBindCallbacksRef() { return m_ProgramBind; }
    CallbackList& ComputeProgramCallbacksRef() { return m_ComputeProgram; }
    CallbackList& ComputeBindCallbacksRef() { return m_ComputeBind; }
    CallbackList& ComputePostCallbacksRef() { return m_ComputePost; }
    bool HasComputeProgramCallbacks() const { return m_ComputeProgram.count != 0; }   // f_812ac830
    bool HasProgramBindCallbacks() const { return m_ProgramBind.count != 0; }   // f_812ac800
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
    GUEST_REPLACE(vfx_compute_pass) void DispatchCompute(nn::gfx::CommandBuffer* pCmd, s32 program, s32 copy, u64 methodMask, const ComputeView& view,
                         s32 core);




    /// Initialize over the heaps the game built (gsys' VfxSystem, engine objects): the context keeps them, libs
    /// allocates through their wrappers (GetHostHeap)
    GUEST_REPLACE(vfx_system_init) bool InitializeOverEngineHeaps(const nn::gfx::Device* pDevice, Heap* pGameHeap, Heap* pGameSetHeap,
                                   const CalcResource* pCalcResource, const SystemInfo& info, std::string_view name);
    /// The heaps libs allocates from: the wrappers of the game's heaps, or (set up over host heaps) the context's own
    Heap* GetHostHeap() const;
    Heap* GetHostSetHeap() const;
    /// The system a context belongs to
    static System& FromContext(const InitContext& context);
    bool Initialize(const nn::gfx::Device* pDevice, Heap* pHeap, Heap* pSetHeap, const CalcResource* pCalcResource,
                    const SystemInfo& info, std::string_view name);
    void Finalize();
    GUEST_REPLACE(vfx_system_swap) void Swap();
    /// f_80e64da0: every live set ends now
    void FinishAllEmitterSets();
    GUEST_REPLACE(vfx_write_group_gpu_data) void WriteGroupGpuData(s32 group, s32 copy);
    bool EntryResource(const void* pData, s32 id, u64 userData, std::string_view name = "");
    GUEST_REPLACE(vfx_system_clear_resource) void ClearResource(s32 id, u64 userData);
    GUEST_REPLACE(vfx_system_eset_create_id) EmitterSetHandle CreateEmitterSet(s32 resourceId, s32 emitterSetId, s32 groupIndex, u64 userData);
    /// ptcl_eset_create_id: without user data (0)
    GUEST_REPLACE(ptcl_eset_create_id) EmitterSetHandle CreateEmitterSet(s32 resourceId, s32 emitterSetId, s32 groupIndex) {
        return CreateEmitterSet(resourceId, emitterSetId, groupIndex, 0);
    }
    GUEST_REPLACE(vfx_system_eset_recreate) EmitterSetHandle RecreateEmitterSet(EmitterSet* pSet, s32 resourceId, s32 emitterSetId);
    bool IsInitialized() const { return m_IsInitialized != 0; }
    InitContext& ContextRef() { return m_Context; }
    const InitContext& ContextRef() const { return m_Context; }

    static CallbackDrawArgs BuildCallbackDrawArgs(const RenderInfo& info);

private:
    u8 m_Reserved0000[8] = {};
    u64* m_pCopiedSetBits = nullptr;    // +0x08: one bit per set: the GPU copied its data since its last frame (?)
    u64* m_pCalcedSetBits = nullptr;
    s32 m_SetBitWordCount = 0;          // +0x18: the two bit fields' words (a bit for each set of the pool)
    u8 m_Reserved001c[4] = {};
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
    ComputeGroup* m_pComputeGroups = nullptr;   // +0x4c0: one per core
    s32 m_ComputeGroupCount = 0;
    s32 m_ComputeGroupCapacity = 0;
    u8 m_IsComputeGroupsReady = 0;
    u8 m_IsComputeGroupsFreeNeeded = 0;
    u8 m_Reserved04d2[0x4d8 - 0x4d2] = {};
    s32* m_pComputeCounts = nullptr;            // +0x4d8: one per core
    s32 m_ComputeCountCount = 0;
    s32 m_ComputeCountCapacity = 0;
    u8 m_IsComputeCountsReady = 0;
    u8 m_IsComputeCountsFreeNeeded = 0;
    u8 m_Reserved04ea[0x4f0 - 0x4ea] = {};
    SystemGpuInfo m_GpuInfo{};          // +0x4f0 (f_812ac540): the SystemInfo
    const CalcResource* m_pCalcResource = nullptr;
    struct EmitterSetPool {
        Heap* pHeap = nullptr;          // +0x00
        u8 ready = 0;                   // +0x08
        u8 reserved09[3] = {};
        s32 nextCursor = 0;             // +0x0c
        EmitterSet* pSets = nullptr;    // +0x10
        s32 count = 0;                  // +0x18
        s32 capacity = 0;               // +0x1c
        u8 arrayReady = 0;              // +0x20
        u8 isFreeNeeded = 0;            // +0x21
        u8 reserved22[6] = {};
    };
    static_assert(sizeof(EmitterSetPool) == 0x28);

    struct ResourceTable {
        Resource* pResources = nullptr; // +0x00
        s32 count = 0;                  // +0x08
        s32 capacity = 0;               // +0x0c
        u8 arrayReady = 0;              // +0x10
        u8 isFreeNeeded = 0;            // +0x11
        u8 reserved12[6] = {};
        s32* pSlotMap = nullptr;        // +0x18
        s32 mapCount = 0;               // +0x20
        s32 mapCapacity = 0;            // +0x24
        u8 mapReady = 0;                // +0x28
        u8 mapFreeNeeded = 0;           // +0x29
        u8 reserved2a[6] = {};
        s32 internalCount = 0;          // +0x30
        u8 ready = 0;                   // +0x34
        u8 reserved35[3] = {};
    };
    static_assert(sizeof(ResourceTable) == 0x38);

    struct DeferredReferenceCountQueue {
        struct EntryArray {
            u64* pEntries = nullptr;    // +0x00
            s32 count = 0;              // +0x08
            s32 capacity = 0;           // +0x0c
            u8 ready = 0;               // +0x10
            u8 isFreeNeeded = 0;        // +0x11
            u8 reserved12[6] = {};
        };
        static_assert(sizeof(EntryArray) == 0x18);

        EntryArray* pQueues = nullptr;  // +0x00
        s32 queueCount = 0;             // +0x08
        s32 queueCapacity = 0;          // +0x0c
        u8 queuesReady = 0;             // +0x10
        u8 queuesFreeNeeded = 0;        // +0x11
        u8 reserved12[6] = {};
        s32* pCounts = nullptr;         // +0x18
        s32 count = 0;                  // +0x20
        s32 capacity = 0;               // +0x24
        u8 countsReady = 0;             // +0x28
        u8 countsFreeNeeded = 0;        // +0x29
        u8 reserved2a[6] = {};
        nn::os::MutexType mutex{};      // +0x30
        u8 writeIndex = 0;              // +0x50
        u8 readIndex = 0;               // +0x51
        u8 ready = 0;                   // +0x52
        u8 reserved53[5] = {};

        void Push(const Resource* pResource);   // f_812baa20
        void Swap();
    };
    static_assert(sizeof(DeferredReferenceCountQueue) == 0x58);

    InitContext m_Context{};                 // +0x5c0
    EmitterSetPool m_EmitterSetPool{};       // +0x648
    ResourceTable m_ResourceTable{};         // +0x670
    DeferredReferenceCountQueue m_DeferredRefQueue{}; // +0x6a8
    f32 m_Duration = 3000000.0f;           // f_812ae2e0: the emitters' and sets' duration (the constructor's, f_80f6beb0)
    u8 m_IsInitialized = 0;
    u8 m_Reserved0705[3] = {};
    s32 m_BufferSlot = 0;
    u8 m_Reserved070c[0x710 - 0x70c] = {};
    // DEVIATION(vfx-system-engine-heaps)
    EngineHeap* m_pEngineHeaps = nullptr;              // +0x710 (ours: not the engine's): the game's heap and set heap as libs sees them
    CoreRingBuffer* m_pCoreRingBuffers = nullptr;      // +0x718: one per worker (R, see Initialize)
    s32 m_CoreRingBufferCount = 0;
    u8 m_Reserved0724[0x730 - 0x724] = {};
    CorePoolMemory* m_pCorePoolMemories = nullptr;     // +0x730: the ring buffers' pools' memory
    s32 m_CorePoolMemoryCount = 0;
    u8 m_Reserved073c[0x748 - 0x73c] = {};
    CoreCursorTable* m_pCoreCursors = nullptr;         // +0x748: one per ring buffer
    s32 m_CoreCursorCount = 0;
    u8 m_Reserved0754[0x760 - 0x754] = {};
    CoreSortRunStorage* m_pCoreSortRunStorage = nullptr;   // +0x760: one per worker (S)
    s32 m_CoreSortRunStorageCount = 0;
    u8 m_Reserved076c[0x778 - 0x76c] = {};
    nn::gfx::TextureObject m_CurlNoiseTexture{};       // +0x778: 32x32x32 RGBA8, in the second GPU heap
    nn::gfx::TextureViewObject m_CurlNoiseTextureView{}; // +0x850
    s64 m_CurlNoiseOffset = 0;          // +0x898: in the second GPU heap
    u64 m_CurlNoiseStorageSize = 0;     // +0x8a0: the curl-noise 3D texture's storage, added to the second GPU heap
    nn::gfx::DescriptorSlot m_TextureC{};
    nn::gfx::DescriptorSlot m_SamplerAB{};
    nn::gfx::DescriptorSlot m_SamplerC{};
    nn::gfx::SamplerInfo m_SamplerInfoA{};   // +0x8c0: wrap mode 2, linear
    nn::gfx::SamplerInfo m_SamplerInfoB{};   // +0x8e0: wrap mode 1, linear
    nn::gfx::DescriptorSlot* m_pCoreTexturesA = nullptr;
    u8 m_Reserved0908[0x918 - 0x908] = {};
    nn::gfx::DescriptorSlot* m_pCoreTexturesB = nullptr;
    u8 m_Reserved0920[0x930 - 0x920] = {};
    engine::GuestCode m_pDrawKeyFunction{};        // (CallDrawKey)
    engine::GuestCode m_pParticleSortCallback{};   // (CallParticleSort)
    // +0x940: Wind's override of its particle calc (WindModule::OnStart reads it, through f_812ae190; calc calls it in
    // place of the default when it is set). The engine has a getter but no setter, and no code stores to it: the game
    // sets +0x930 and +0x938 (f_812ae160, f_812ae170, from vfx_step_write) and leaves this null: the game's System
    // ctor (f_80f6b850, from gsys_vfx_mgr_init) clears the first 0xeb0 bytes and its base ctor (f_80f6beb0) does not
    // store here.
    const void* m_pWindCalcOverride = nullptr;
    // +0x948 (f_812ae1a0): code given each shader program before it is made (CallShaderProgramCallback)
    engine::GuestCode m_pShaderProgramCallback{};
    TextureBindCallback m_pTextureBindA = nullptr;
    TextureBindCallback m_pTextureBindB = nullptr;
    u64 m_InfoValues[8] = {};           // +0x960: SystemInfo::values
    CallbackList m_PassBind{};
    CallbackList m_EsetInit{};          // +0x9b8
    CallbackList m_EsetValuesInit{};
    CallbackList m_EsetEmittersInit{};
    CallbackList m_EsetInitEnd{};
    CallbackList m_EsetDestroy{};       // +0xa18
    CallbackList m_EmitterInit{};       // +0xa30
    CallbackList m_EmitterModulesInit{};
    CallbackList m_EmitterStart{};
    CallbackList m_EmitterAttributeBind{};
    CallbackList m_EmitterDestroy{};    // +0xa90
    CallbackList m_ModuleCreate{};      // +0xaa8
    CallbackList m_ModuleInit{};
    CallbackList m_ModuleStart{};
    CallbackList m_ModuleAttributeBind{};
    CallbackList m_ModuleDestroy{};     // +0xb08
    CallbackList m_RendererCreate{};    // +0xb20
    CallbackList m_RendererInit{};
    CallbackList m_RendererStart{};
    CallbackList m_RendererAttributeBind{};
    CallbackList m_RendererDestroy{};   // +0xb80
    CallbackList m_DrawModuleCreate{};           // +0xb98
    CallbackList m_DrawModuleDestroy{};   // +0xbb0
    CallbackList m_ParticleInit{};
    CallbackList m_ParticleKill{};
    CallbackList m_EsetState{};
    CallbackList m_EmitterState{};
    CallbackList m_Event27{};           // +0xc28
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
    CallbackList m_Event49{};           // +0xe38
    CallbackList m_Event50{};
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
    static_assert(NN_OFFSETOF(Emitter, m_pHeapMemory) == 0xa68);
    static_assert(NN_OFFSETOF(Emitter, m_IsHeapMemoryOwned) == 0xa78);
    static_assert(NN_OFFSETOF(Emitter, m_OwnGpuBuffer) == 0x9a0);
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
    static_assert(NN_OFFSETOF(Emitter, m_ComputeModules) == 0x668);
    static_assert(NN_OFFSETOF(Emitter, m_ComputeRenderers) == 0x710);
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
    static_assert(NN_OFFSETOF(Emitter, m_ModuleEventMask) == 0xb0);
    static_assert(NN_OFFSETOF(Emitter, m_RendererEventMask) == 0xb8);
    static_assert(NN_OFFSETOF(Emitter, m_LastEmitTime) == 0xc4);
    static_assert(NN_OFFSETOF(Emitter, m_pParticleUserData) == 0xf0);
    static_assert(NN_OFFSETOF(Emitter, m_pIsRandomWidthUpdateEnabled) == 0x728);
    static_assert(NN_OFFSETOF(Emitter, m_LifespanAttribute) == 0x740);
    static_assert(NN_OFFSETOF(Emitter, m_DirectionAttribute) == 0x788);
    static_assert(NN_OFFSETOF(Emitter, m_RecordLifespan) == 0x878);
    static_assert(NN_OFFSETOF(Emitter, m_RecordSlot24) == 0x938);
    static_assert(NN_OFFSETOF(Emitter, m_SetMatrix) == 0xac0);
    static_assert(NN_OFFSETOF(Emitter, m_LocalMatrix) == 0xa80);
    static_assert(NN_OFFSETOF(Emitter, m_pListEntries) == 0x950);
    static_assert(NN_OFFSETOF(Emitter, m_OwnGpuBuffer) == 0x9a0);
    static_assert(NN_OFFSETOF(Emitter, m_pEmitterValueMemory) == 0xa48);
    static_assert(NN_OFFSETOF(Emitter, m_Slot18Attribute) == 0x7b8);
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
    static_assert(NN_OFFSETOF(EmitterSet, m_IsInitPending) == 0x19);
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
    static_assert(NN_OFFSETOF(EmitterSet, m_pEmitterSlots) == 0x3f8);
    static_assert(NN_OFFSETOF(EmitterSet, m_EmitterGpuBuffer) == 0x410);
    static_assert(NN_OFFSETOF(EmitterSet, m_pMemory) == 0x3e8);
    static_assert(NN_OFFSETOF(EmitterSet, m_Value350) == 0x350);
    static_assert(NN_OFFSETOF(EmitterSet, m_Value4c8) == 0x4c8);
    static_assert(NN_OFFSETOF(EmitterSet, m_UserData) == 0x4c0);
    static_assert(NN_OFFSETOF(Emitter, m_CopyDirtyBegin) == 0x110);
    static_assert(NN_OFFSETOF(Emitter, m_CopyRenderers) == 0x578);
    static_assert(NN_OFFSETOF(System, m_pCalcedSetBits) == 0x10);
    static_assert(NN_OFFSETOF(System, m_SetBitWordCount) == 0x18);
    static_assert(NN_OFFSETOF(System, m_GpuInfo) == 0x4f0);
    static_assert(NN_OFFSETOF(System, m_CurlNoiseStorageSize) == 0x8a0);
    static_assert(NN_OFFSETOF(System, m_pCorePoolMemories) == 0x730);
    static_assert(NN_OFFSETOF(System, m_CurlNoiseTexture) == 0x778);
    static_assert(NN_OFFSETOF(System, m_CurlNoiseTextureView) == 0x850);
    static_assert(NN_OFFSETOF(System, m_CurlNoiseOffset) == 0x898);
    static_assert(NN_OFFSETOF(System, m_SamplerInfoA) == 0x8c0);
    static_assert(NN_OFFSETOF(System, m_SamplerInfoB) == 0x8e0);
    static_assert(NN_OFFSETOF(System, m_pCoreTexturesA) == 0x900);
    static_assert(NN_OFFSETOF(System, m_IsInitialized) == 0x704);
    static_assert(NN_OFFSETOF(System, m_pCalcResource) == 0x5b8);
    static_assert(NN_OFFSETOF(System, m_Context) == 0x5c0);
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
    static_assert(NN_OFFSETOF(System, m_pWindCalcOverride) == 0x940);
    static_assert(NN_OFFSETOF(System, m_pShaderProgramCallback) == 0x948);
    static_assert(NN_OFFSETOF(System, m_pTextureBindA) == 0x950);
    static_assert(NN_OFFSETOF(System, m_pTextureBindB) == 0x958);
    static_assert(NN_OFFSETOF(System, m_PassBind) == 0x9a0);
    static_assert(NN_OFFSETOF(System, m_DrawModuleCreate) == 0xb98);
    static_assert(NN_OFFSETOF(System, m_Event27) == 0xc28);
    static_assert(NN_OFFSETOF(System, m_Event49) == 0xe38);
    static_assert(NN_OFFSETOF(System, m_ComputeEnd) == 0xe80);
    static_assert(NN_OFFSETOF(System, m_EsetCheck) == 0xc58);
    static_assert(NN_OFFSETOF(System, m_EsetInit) == 0x9b8);
    static_assert(NN_OFFSETOF(System, m_EmitterInit) == 0xa30);
    static_assert(NN_OFFSETOF(System, m_ModuleCreate) == 0xaa8);
    static_assert(NN_OFFSETOF(System, m_RendererCreate) == 0xb20);
    static_assert(NN_OFFSETOF(System, m_RendererCheckCmd) == 0xcb8);
    static_assert(NN_OFFSETOF(System, m_ProgramBind) == 0xcd0);
    static_assert(NN_OFFSETOF(System, m_RendererBind) == 0xce8);
    static_assert(NN_OFFSETOF(System, m_RendererPost) == 0xd00);
    static_assert(NN_OFFSETOF(System, m_ComputePost) == 0xd60);
    static_assert(NN_OFFSETOF(System, m_EsetBegin) == 0xdd8);
    static_assert(NN_OFFSETOF(System, m_EmitterEnd) == 0xe20);
    static_assert(NN_OFFSETOF(System, m_ComputeBegin) == 0xe68);
    static_assert(NN_OFFSETOF(System, m_ComputeEnd) == 0xe80);
    static_assert(sizeof(EmitterSet) == 0x4e0);
    static_assert(NN_OFFSETOF(System, m_EmitterSetPool) == 0x648);
    static_assert(NN_OFFSETOF(System, m_ResourceTable) == 0x670);
    static_assert(NN_OFFSETOF(System, m_DeferredRefQueue) == 0x6a8);
    static_assert(NN_OFFSETOF(System, m_DrawPass) == 0x2238);
    static_assert(NN_OFFSETOF(System, m_ViewParamFinishS0) == 0x22d0);
};

}  // namespace nn::vfx
