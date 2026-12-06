#pragma once

#include <cmath>
#include <string_view>

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/types.h"
#include "nn/vfx/vfx_EmitterBuffer.h"
#include "nn/vfx/vfx_LinearAllocator.h"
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

struct DrawEntryVector {
    DrawEntry* pBegin = nullptr;
    DrawEntry* pEnd = nullptr;
    DrawEntry* pCapacity = nullptr;
    u64 reserved18 = 0;
    Heap* pHeap = nullptr;

    /// (vfx_draw_list_add: its memory is the game's)
    DrawEntry& Add(const DrawEntry& entry);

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

using DrawKeyFunction = f32 (*)(EmitterSet* pEmitterSet, const DrawKeyArgs& args);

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
struct EmitterOwner;
struct EmitterSetOwner;
struct EmitterSetInitInfo;
struct EmitterSetEventInfo;
struct EmitterEventInfo;
struct ModuleCreateInfo;
struct RendererCreateInfo;

class CallbackObject {
public:
    virtual void OnEmitterSetCalcBegin(EmitterSet*, EmitterSetCalcInfo&) {}
    virtual void OnEmitterSetCalcEnd(EmitterSet*, EmitterSetCalcInfo&) {}
    virtual EmitterState OnEmitterSetState(f32 step, EmitterSet*, StateCallbackInfo&) { return EmitterState(0); }
    virtual EmitterState OnEmitterState(f32 step, Emitter*, StateCallbackInfo&) { return EmitterState(0); }
    virtual void OnEmitterGpuWrite(Emitter*, EmitterGpuWriteInfo&) {}
    // A set's setup; false: the set ends
    virtual bool OnEmitterSetInit(EmitterSet*, const EmitterSetOwner&, EmitterSetInitInfo&) { return true; }
    virtual bool OnEmitterSetValuesInit(EmitterSet*, const EmitterSetOwner&, EmitterSetEventInfo&) { return true; }
    virtual bool OnEmitterSetEmittersInit(EmitterSet*, const EmitterSetOwner&, EmitterSetEventInfo&) { return true; }
    virtual void OnEmitterSetInitEnd(EmitterSet*, const EmitterSetOwner&, EmitterSetEventInfo&) {}
    // An emitter's setup; false: the emitter ends
    virtual bool OnEmitterInit(Emitter*, const EmitterOwner&, EmitterEventInfo&) { return true; }
    virtual bool OnEmitterModulesInit(Emitter*, const EmitterOwner&, EmitterEventInfo&) { return true; }
    virtual bool OnEmitterStart(Emitter*, const EmitterOwner&, EmitterEventInfo&) { return true; }
    virtual void OnEmitterAttributeBind(Emitter*, const EmitterOwner&, EmitterEventInfo&) {}
    virtual bool OnModuleCreate(Module*, ModuleResource*, ModuleCreateInfo&) { return true; }
    virtual bool OnModuleInit(Module*, ModuleResource*, ModuleInitInfo&) { return true; }
    virtual bool OnModuleStart(Module*, ModuleResource*, ModuleStartInfo&) { return true; }
    virtual void OnModuleAttributeBind(Module*, ModuleResource*, AttributeBindInfo&) {}
    virtual bool OnRendererCreate(Renderer*, RendererModuleResource*, RendererCreateInfo&) { return true; }
    virtual bool OnRendererInit(Renderer*, RendererModuleResource*, RendererInitInfo&) { return true; }
    virtual bool OnRendererStart(Renderer*, RendererModuleResource*, RendererStartInfo&) { return true; }
    virtual void OnRendererAttributeBind(Renderer*, RendererModuleResource*, AttributeBindInfo&) {}
    virtual void OnEmitterCalcBegin(Emitter*, EmitterCalcInfo&) {}
    virtual void OnEmitterCalcEnd(Emitter*, EmitterCalcInfo&) {}
    virtual bool OnParticleInit(ParticleAccessor&, ParticleInitInfo&) { return true; }   // false: the particle dies
    virtual void OnParticleKill(ParticleAccessor&, ParticleKillInfo&) {}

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

// An attribute buffer's channels (f_812ef8c0)
using AttributeLayout = ResourceList<const struct AttributeChannelDesc*>;
static_assert(sizeof(AttributeLayout) == 0x10);

class Resource;
struct EmitterOwner;
struct EmitterOwnerState;
struct EmitterSetOwnerState {
    const char* pName = nullptr;                           // +0x00
    const EmitterOwnerState* const* ppEmitterOwners = nullptr;  // +0x08
    s32 emitterCount = 0;                                  // +0x10
    s32 emitterStride = 0;                                 // +0x14
    u8 reserved18[0x28 - 0x18] = {};
    AttributeLayout layout{};                              // +0x28
    u8 reserved38[0x5c - 0x38] = {};
    s32 recordSize = 0;                                    // +0x5c
    u8 ready = 0;                                          // +0x60
    u8 reserved61[7] = {};
};
static_assert(sizeof(EmitterSetOwnerState) == 0x68);
static_assert(NN_OFFSETOF(EmitterSetOwnerState, ready) == 0x60);

struct EmitterSetOwner {
    u8 reserved00[0x18] = {};
    const char* pName = nullptr;
    u64 nameLength = 0;
    EmitterOwner* const* ppEmitterOwners = nullptr;
    u8 reserved30[0x40 - 0x30] = {};
    const Resource* pResource = nullptr;   // +0x40
    const EmitterSetOwnerState* pState = nullptr;
    u8 reserved50 = 0;
    u8 isOccluderCulled = 0;           // +0x51
    u8 reserved52[0xe8 - 0x52] = {};
    TemporaryBuffer buffer{};
    u8 reserved178[0x1c0 - 0x178] = {};
    AlignedSize memorySize{};          // +0x1c0: a set's, without its emitters'
    u8 reserved1d0[0x1e0 - 0x1d0] = {};
    const s32* pDrawOrder = nullptr;   // +0x1e0: the emitters, by index
    s32 drawOrderCount = 0;            // +0x1e8
    s32 drawOrderCapacity = 0;         // +0x1ec
    u8 drawOrderSetUp = 0;             // +0x1f0
    u8 drawOrderFreeNeeded = 0;        // +0x1f1
    u8 reserved1f2[6] = {};            // +0x1f2
    void* pEmitterOwnerMemory = nullptr;   // +0x1f8
    u64 emitterOwnerMemorySize = 0;        // +0x200
    u8 reserved208[0x220 - 0x208] = {};    // +0x208

    bool IsReady() const { return pState ? ((pState->ready & 1u) != 0) : false; }
};
static_assert(sizeof(EmitterSetOwner) == 0x220);
static_assert(NN_OFFSETOF(EmitterSetOwner, memorySize) == 0x1c0);
static_assert(NN_OFFSETOF(EmitterSetOwner, pDrawOrder) == 0x1e0);
static_assert(NN_OFFSETOF(EmitterSetOwner, pState) == 0x48);
static_assert(NN_OFFSETOF(EmitterSetOwner, buffer) == 0xe8);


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

// One channel's description in the effect file
struct AttributeChannelDesc {
    u64 id = 0;
    u32 flags = 0;   // 2 bits, 5 bits: the value's type, 20 bits: its place in the record, 5 bits
    u32 value = 0;

    s32 GetKind() const { return static_cast<s32>(flags & 3); }
    s32 GetType() const { return static_cast<s32>(flags >> 2 & 0x1f); }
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

struct AttributeChannel {
    u64 id = 0;
    ChannelValue value{};
    const AttributeChannelDesc* pDesc = nullptr;
};
static_assert(sizeof(AttributeChannel) == 0x30);

enum AttributeType : s32 {
    AttributeType_Float = 0,
    AttributeType_Float2 = 1,
    AttributeType_Float3 = 2,
    AttributeType_Float4 = 3,
    AttributeType_Matrix = 5,
    AttributeType_Int = 6,
    AttributeType_Bool = 7,
};

class Emitter;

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
    bool InitChannels(LinearAllocator& allocator, const AttributeLayout& layout, std::string_view name);
    /// vfx_Channel.cpp (f_812efb80): its records, with the channels' first values
    bool InitRecords(LinearAllocator& allocator, u8* pBuffer, u64 bufferSize, const AttributeLayout& layout,
                     s64 recordStride, const AttributeBufferInitInfo& info, s32 count, std::string_view name);
    /// Where a channel of this type is (unchanged when there is none). kind: at least this one
    void FindChannel(ParticleAttributeRef* pOut, u64 id, AttributeType type, s32 kind);
    /// A value that all of them share (vfx_channel_table_find)
    FindResult FindValue(const void** ppOut, u64 id, AttributeType type, s32 kind = 1) const;
    FindResult FindWritableValue(void** ppOut, u64 id, AttributeType type, s32 kind = 1);
    FindResult FindFloat(const f32** ppOut, u64 id) const;
    FindResult FindParticleAttribute(ParticleAttributeRef* pOut, u64 id, AttributeType type);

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
struct MaxParticleArgs;

struct EmitterOwner : public ValueSource {
    FindResult FindFloat(const f32** ppOut, std::string_view name) override;
    FindResult FindFloat3(const nn::util::Float3** ppOut, std::string_view name) override;
    FindResult FindInt(const s32** ppOut, std::string_view name) override;
    FindResult FindBool(const u8** ppOut, std::string_view name) override;
    FindResult FindWritableFloat(f32** ppOut, std::string_view name) override;
    FindResult FindParticleFloat(ParticleAttributeRef* pOut, std::string_view name) override;
    FindResult FindParticleInt(ParticleAttributeRef* pOut, std::string_view name) override;

    u8 reserved08[0x10] = {};
    u8 isSetUp = 0;                    // +0x18
    u8 isEndless = 0;                  // it does not start again after its duration (?)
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
    RendererModuleResource* const* ppRendererResources = nullptr;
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
    const nn::gfx::Shader* BindComputeState(nn::gfx::CommandBuffer* pCmd, ComputeInfo& info) const;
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

    EmitterCalcType GetCalcType() const { return m_CalcType; }
    bool IsCpuEmitter() const { return m_CalcType == EmitterCalcType_Cpu; }
    bool IsComputeEmitter() const { return m_CalcType == EmitterCalcType_Compute; }
    /// A value of one of its renderers (vfx_renderer_find_float). Its own values first, then its owner's
    FindResult FindRendererFloat(const f32** ppOut, const RendererData& renderer, std::string_view name) const;
    u64 GetMethodMask() const { return m_MethodMask; }
    s32 GetLiveCount() const { return m_LiveCount; }
    s32 GetParticleCapacity() const { return m_ComputeParticleCount; }   // the particle record count (the ring's size)
    s32 GetParticleHead() const { return m_ParticleHead; }
    ParticleAttributeRef GetSortValueAttribute() const { return m_SortValueAttribute; }   // f_805e9f50
    ParticleAttributeRef GetLifespanAttribute() const { return m_LifespanAttribute; }     // f_805eabc0
    ParticleAttributeRef GetPositionAttribute() const { return m_PositionAttribute; }     // f_8003d220
    void SetShapeType(s32 type) { m_ShapeType = type; }   // f_81262890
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
        rotate.x = std::fma(m_RotateRandom.x, m_pRotateRandomRange->x, m_pRotate->x);
        rotate.y = std::fma(m_RotateRandom.y, m_pRotateRandomRange->y, m_pRotate->y);
        rotate.z = std::fma(m_RotateRandom.z, m_pRotateRandomRange->z, m_pRotate->z);
        return rotate;
    }

    // The emitter's translation (vfx_emitter_translation): as the rotation
    nn::util::Float3 CalcTranslate() const {
        nn::util::Float3 translate;
        translate.x = std::fma(m_TranslateRandom.x, m_pTranslateRandomRange->x, m_pTranslate->x);
        translate.y = std::fma(m_TranslateRandom.y, m_pTranslateRandomRange->y, m_pTranslate->y);
        translate.z = std::fma(m_TranslateRandom.z, m_pTranslateRandomRange->z, m_pTranslate->z);
        return translate;
    }

    ParticleAttributeRef GetDirectionAttribute() const { return m_DirectionAttribute; }   // f_805ec900
    ParticleAttributeRef GetRandomMomentumAttribute() const { return m_RandomMomentumAttribute; }
    bool IsFadingIn() const { return m_IsFadingIn != 0; }   // f_81262850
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
    void DispatchCompute(nn::gfx::CommandBuffer& command, ComputeInfo& info);

    /// The emitter's scale, rotation and translation, without its set's matrix
    nn::util::MatrixColumnMajor4x3f CalcLocalMatrix() const;
    nn::util::MatrixColumnMajor4x3f CalcLocalUnitMatrix() const;   // without the scale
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
    u8 m_Reserveda68[0xa80 - 0xa68] = {};
    nn::util::MatrixColumnMajor4x3f m_LocalMatrix{};   // +0xa80: kept for the next frame
    nn::util::MatrixColumnMajor4x3f m_SetMatrix{};    // +0xac0: the set's matrix the emitter keeps (f_812620c0)
    nn::util::MatrixColumnMajor4x3f m_PreviousSetMatrix{};
    s32 m_ShapeType = 0;   // +0xb40
    u8 m_Reservedb44[0xc] = {};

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
    u32 GetRandomSeed() const { return m_RandomSeed; }                         // f_812711e0
    f32 GetOutwardSpeedScale() const { return m_OutwardSpeedScale; }           // f_81271010
    f32 GetDirectionalSpeedScale() const { return m_DirectionalSpeedScale; }   // f_81271020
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
    /// The same for a set the engine made (f_81270c20)
    void WriteEngineGpuData(s32 copy, const SetGpuWriteInfo& info);
    /// vfx_eset_create (vfx_EmitterSetCreate.cpp): its memory, its emitters' objects and its first values. Init comes
    /// later, on a calculation thread. False: no room.
    bool Create(const EmitterSetOwner& owner, s32 number, const struct EmitterSetCreateInfo& info);
    /// vfx_eset_init (vfx_EmitterSetInit.cpp): its values' buffers, its emitters. False: the set ends.
    bool Init(EmitterSetCalcInfo& info);
    /// f_8126ff40: its emitters that start later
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
    u64 m_Value4c0 = 0;
    s32 m_Value4c8 = 0;
    u32 m_Reserved4cc = 0;

    friend struct SystemLayoutAssert;
};

// What the calc jobs get from the system's resource at +0x5b8
struct CalcResource {
    u8 reserved00[0x10] = {};
    CurveFunctionSource* pCurveFunctions = nullptr;   // f_81277290
};

struct SystemInfo;
struct TextureResource;

/// Where GPU memory comes from
class GpuHeap {
public:
    virtual s64 Allocate(u64 size, u64 alignment) { return -1; }   // returns where in the pool; < 0: no room
    virtual void* GetMemoryPool() { return nullptr; }
    virtual u32 GetMemoryPoolType() { return 0; }

protected:
    ~GpuHeap() = default;
};

class HeapBase {
public:
    virtual void Reserved0() {}

protected:
    ~HeapBase() = default;
};
class Heap : public HeapBase, public Allocator {
protected:
    ~Heap() = default;
};
static_assert(sizeof(Heap) == 0x10);

/// Finds a texture that the effect file does not have, by its number
using TextureFallbackFunction = void (*)(const TextureResource** ppOut, u64 textureId, u64 userData);

/// What every system's effects share
struct InitContext {
    const nn::gfx::Device* pDevice = nullptr;
    Random random{};                                   // +0x08 (f_81277640)
    u64 unk28 = 0;                                     // f_81277630
    Heap* pHeap = nullptr;                             // the files and what is made from them (f_8087d9e0)
    Heap* pSetHeap = nullptr;                          // the sets (f_80ba11b0)
    GpuHeap* pGpuHeap = nullptr;
    GpuHeap* pGpuHeap2 = nullptr;
    u8 reserved50[0x20] = {};
    TextureFallbackFunction pTextureFallback = nullptr;
    u8 reserved78[8] = {};
    u8 ready = 0;
    u8 reserved81[7] = {};

    bool Init(const nn::gfx::Device* pDevice, Heap* pHeap, Heap* pSetHeap, const SystemInfo& info,
              std::string_view name);
    void Finalize();
};
static_assert(sizeof(InitContext) == 0x88);
static_assert(NN_OFFSETOF(InitContext, pGpuHeap) == 0x40);
static_assert(NN_OFFSETOF(InitContext, pTextureFallback) == 0x70);

struct SystemGpuInfo {
    u8 reserved00[0x78] = {};
    s32 bufferCount = 0;                // the GPU buffers one after the other
    u32 reserved7c = 0;
};
static_assert(sizeof(SystemGpuInfo) == 0x80);

struct SystemInfo {
    u8 reserved00[0x50] = {};
    u64 gpuHeapSize = 0;                // +0x50
    u64 gpuHeap2Size = 0;               // +0x58
    u64 temporaryBufferSize = 0;        // +0x60
    u64 sortBufferSize = 0;             // +0x68
    u64 reserved70 = 0;                 // +0x70
    s32 bufferCount = 2;                // +0x78
    s32 groupCount = 0;                 // +0x7c
    s32 coreCount = 1;                  // +0x80
    s32 coreCountA = 1;                 // +0x84
    s32 coreCountB = 1;                 // +0x88
    u32 reserved8c = 0;                 // +0x8c
    s32 maxEmitterSetCount = 0;         // +0x90
    u8 reserved94[0xc8 - 0x94] = {};
};
static_assert(sizeof(SystemInfo) == 0xc8);

struct RuntimeManagerInfo {
    CurveFunctionSource* pCurveFunctions = nullptr;   // +0x00
    ModuleFactory* pModuleFactory = nullptr;          // +0x08
};
static_assert(sizeof(RuntimeManagerInfo) == 0x10);

class RuntimeManager {
public:
    bool Initialize(const RuntimeManagerInfo& info);
    void Finalize();
    bool IsInitialized() const { return m_IsInitialized != 0; }
    CurveFunctionSource* GetCurveFunctions() const { return m_pCurveFunctions; }
    ModuleFactory* GetModuleFactory() const { return m_pModuleFactory; }
    Heap* GetHeap() { return m_pHeap; }
    void SetMemory(u8* pMemory, u64 size) {
        m_pHeapMemory = pMemory;
        m_HeapMemorySize = size;
    }

private:
    struct DefaultHeapState {
        u8 reserved00[0x10] = {};
        LinearAllocator allocator{};                   // +0x10..+0x38
        u8 reserved38[0x80 - 0x38] = {};
        void* pDefaultHeapImpl = nullptr;             // +0x80
        u8 reserved88[0x90 - 0x88] = {};
        u8* pMemory = nullptr;                        // +0x90
        u8 reserved98[0x118 - 0x98] = {};
        u8 ready = 0;                                 // +0x118
        u8 reserved119[7] = {};
    };
    static_assert(sizeof(DefaultHeapState) == 0x120);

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
    ModuleFactory* m_pModuleFactory = nullptr;        // +0x10
    CurveFunctionSource* m_pCurveFunctions = nullptr; // +0x18
    DefaultHeapState m_DefaultHeap{};                 // +0x20
    u8* m_pHeapMemory = nullptr;                      // +0x140
    u64 m_HeapMemorySize = 0;                         // +0x148
    u8 m_IsInitialized = 0;                           // +0x150
    u8 m_Reserved151[7] = {};
    ResourceRegistry m_Registry{};                    // +0x158
    Heap* m_pHeap = nullptr;                          // +0x190

    friend struct RuntimeManagerLayoutAssert;
};

struct RuntimeManagerLayoutAssert {
    static_assert(NN_OFFSETOF(RuntimeManager, m_pModuleFactory) == 0x10);
    static_assert(NN_OFFSETOF(RuntimeManager, m_pCurveFunctions) == 0x18);
    static_assert(NN_OFFSETOF(RuntimeManager, m_DefaultHeap) == 0x20);
    static_assert(NN_OFFSETOF(RuntimeManager, m_pHeapMemory) == 0x140);
    static_assert(NN_OFFSETOF(RuntimeManager, m_IsInitialized) == 0x150);
    static_assert(NN_OFFSETOF(RuntimeManager, m_Registry) == 0x158);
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
    bool InvokeRendererCreate(Renderer* pRenderer, RendererModuleResource* pResource, RendererCreateInfo& info);
    bool InvokeRendererInit(Renderer* pRenderer, RendererModuleResource* pResource, RendererInitInfo& info);
    bool InvokeRendererStart(Renderer* pRenderer, RendererModuleResource* pResource, RendererStartInfo& info);
    void InvokeRendererAttributeBind(Renderer* pRenderer, RendererModuleResource* pResource, AttributeBindInfo& info);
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




    bool Initialize(const nn::gfx::Device* pDevice, Heap* pHeap, Heap* pSetHeap, const CalcResource* pCalcResource,
                    const SystemInfo& info, std::string_view name);
    void Finalize();
    bool IsInitialized() const { return m_IsInitialized != 0; }
    InitContext& ContextRef() { return m_Context; }
    const InitContext& ContextRef() const { return m_Context; }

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
    u8 m_Reserved04e0[0x4f0 - 0x4e0] = {};
    SystemGpuInfo m_GpuInfo{};          // +0x4f0 (f_812ac540)
    u8 m_Reserved0570[0x5b8 - 0x570] = {};
    const CalcResource* m_pCalcResource = nullptr;
    InitContext m_Context{};                 // +0x5c0
    u8 m_Reserved0648[0x700 - 0x648] = {};
    f32 m_Duration = 0.0f;                 // f_812ae2e0: the emitters' and sets' duration
    u8 m_IsInitialized = 0;
    u8 m_Reserved0705[3] = {};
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
    CallbackList m_EsetInit{};          // +0x9b8
    CallbackList m_EsetValuesInit{};
    CallbackList m_EsetEmittersInit{};
    CallbackList m_EsetInitEnd{};
    u8 m_Reserved0a18[0xa30 - 0xa18] = {};
    CallbackList m_EmitterInit{};       // +0xa30
    CallbackList m_EmitterModulesInit{};
    CallbackList m_EmitterStart{};
    CallbackList m_EmitterAttributeBind{};
    u8 m_Reserved0a90[0xaa8 - 0xa90] = {};
    CallbackList m_ModuleCreate{};      // +0xaa8
    CallbackList m_ModuleInit{};
    CallbackList m_ModuleStart{};
    CallbackList m_ModuleAttributeBind{};
    u8 m_Reserved0b08[0xb20 - 0xb08] = {};
    CallbackList m_RendererCreate{};    // +0xb20
    CallbackList m_RendererInit{};
    CallbackList m_RendererStart{};
    CallbackList m_RendererAttributeBind{};
    u8 m_Reserved0b80[0xbc8 - 0xb80] = {};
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
    static_assert(NN_OFFSETOF(EmitterSet, m_Value4c0) == 0x4c0);
    static_assert(NN_OFFSETOF(Emitter, m_CopyDirtyBegin) == 0x110);
    static_assert(NN_OFFSETOF(Emitter, m_CopyRenderers) == 0x578);
    static_assert(NN_OFFSETOF(System, m_pCalcedSetBits) == 0x10);
    static_assert(NN_OFFSETOF(System, m_GpuInfo) == 0x4f0);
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
    static_assert(NN_OFFSETOF(System, m_pTextureBindA) == 0x950);
    static_assert(NN_OFFSETOF(System, m_pTextureBindB) == 0x958);
    static_assert(NN_OFFSETOF(System, m_PassBind) == 0x9a0);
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
    static_assert(NN_OFFSETOF(System, m_DrawPass) == 0x2238);
    static_assert(NN_OFFSETOF(System, m_ViewParamFinishS0) == 0x22d0);
};

}  // namespace nn::vfx
