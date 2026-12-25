#pragma once

#include <new>
#include <string_view>

#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"
#include "nn/vfx/vfx_LinearAllocator.h"
#include "nn/vfx/vfx_Random.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {

/// False: no room
template <typename T>
bool InitArray(ResourceArray<T>* pArray, Allocator& allocator, s32 count, u64 alignment) {
    T* pItems = nullptr;
    if (count != 0) {
        pItems = static_cast<T*>(allocator.Allocate(sizeof(T) * count, alignment));
        if (pItems == nullptr) return false;
        // (each item value-initialized, as std::uninitialized_value_construct_n walks them)
        T* pItem = pItems;
        for (s32 left = count; left > 0; ++pItem, --left) ::new (static_cast<void*>(pItem)) T();
    }
    pArray->pItems = pItems;
    pArray->count = count;
    pArray->capacity = count;
    pArray->isFreeNeeded = allocator.IsFreeNeeded();
    pArray->isSetUp = 1;
    return true;
}

/// What a set is made with
struct EmitterSetCreateInfo {
    InitContext* pContext = nullptr;
    CurveFunctionSource* pCurveFunctions = nullptr;
    const Resource* pResource = nullptr;               // the effect file
    System* pSystem = nullptr;
    u64* pCalcedSetBits = nullptr;
    u64 userData = 0;
    s32 groupIndex = 0;
    u32 reserved34 = 0;
    u64 emitterUserData = 0;   // the user data of its emitters' events
};
static_assert(sizeof(EmitterSetCreateInfo) == 0x40);

/// A set's setup: the first callback's arguments
struct EmitterSetInitInfo {
    InitContext* pContext = nullptr;
    CurveFunctionSource* pCurveFunctions = nullptr;
    const Resource* pResource = nullptr;
    System* pSystem = nullptr;
    u64* pCalcedSetBits = nullptr;
    u64 userData = 0;
    s32 groupIndex = 0;
    u32 reserved34 = 0;
    u64 emitterUserData = 0;   // the user data of its emitters' events
};
static_assert(sizeof(EmitterSetInitInfo) == 0x40);

/// And the later ones'
struct EmitterSetEventInfo {
    InitContext* pContext = nullptr;
    CurveFunctionSource* pCurveFunctions = nullptr;
    const Resource* pResource = nullptr;
    System* pSystem = nullptr;
    u64 userData = 0;
    s32 groupIndex = 0;
    u32 reserved2c = 0;
    u64 emitterUserData = 0;   // the user data of its emitters' events
};
static_assert(sizeof(EmitterSetEventInfo) == 0x38);

/// The emitter setup callbacks' arguments
struct EmitterEventInfo {
    InitContext* pContext = nullptr;
    CurveFunctionSource* pCurveFunctions = nullptr;
    const Resource* pResource = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    u64 userData = 0;
};
static_assert(sizeof(EmitterEventInfo) == 0x30);

/// What an emitter is set up with (Emitter::Init)
struct EmitterInitInfo {
    EmitterEventInfo event{};
    u8* pMemory = nullptr;                             // the CPU memory
    u64 memorySize = 0;
    u8* pGpuMemory = nullptr;                          // null: it makes a buffer of its own
    nn::gfx::GpuAddress gpuAddress{};
    u64 gpuMemorySize = 0;
    s64 gpuOffset = -1;                                // of pGpuMemory, in the memory pool
};
static_assert(NN_OFFSETOF(EmitterInitInfo, gpuAddress) == 0x48);
static_assert(sizeof(EmitterInitInfo) == 0x68);

struct ModuleCreateInfo {
    InitContext* pContext = nullptr;
    const Resource* pResource = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    u64 userData = 0;
    LinearAllocator* pAllocator = nullptr;
};
static_assert(sizeof(ModuleCreateInfo) == 0x38);

struct RendererCreateInfo {
    InitContext* pContext = nullptr;
    const Resource* pResource = nullptr;
    System* pSystem = nullptr;
    SystemGpuInfo* pGpuInfo = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    u64 userData = 0;
    LinearAllocator* pAllocator = nullptr;
};
static_assert(sizeof(RendererCreateInfo) == 0x40);

struct ModuleResourceInitInfo {
    InitContext* pContext = nullptr;
    SystemGpuInfo* pGpuInfo = nullptr;
    EmitterOwner* pOwner = nullptr;
    u8* pIsEndless = nullptr;
    u8* pIsEndlessIgnored = nullptr;
    u8* pIsFinishedByStop = nullptr;
    u64 userData = 0;
};
static_assert(sizeof(ModuleResourceInitInfo) == 0x38);

struct RendererResourceInitInfo {
    InitContext* pContext = nullptr;
    ModuleFactory* pFactory = nullptr;
    SystemGpuInfo* pGpuInfo = nullptr;
    EmitterOwner* pOwner = nullptr;
    u64 userData = 0;
};
static_assert(sizeof(RendererResourceInitInfo) == 0x28);

/// A kind of module
struct ModuleDesc {
    u8 reserved00[0x18] = {};
    u64 packedOrder = 0;                               // +0x18: from bit 33, 24 bits: the order (the rest unknown)

    u32 GetOrder() const { return static_cast<u32>(packedOrder >> 33 & 0xffffff); }
};

/// Makes the modules and renderers an effect file names
struct ModuleFactory {
    virtual bool IsModule(const char* pName) { return false; }
    virtual ModuleResource* CreateModule(InitContext*, const char* pName, EmitterOwner*, SystemGpuInfo*, std::string_view name) {
        return nullptr;
    }
    virtual bool IsRenderer(const char* pName) { return false; }
    virtual RendererResource* CreateRenderer(InitContext*, const char* pName, SystemGpuInfo*, std::string_view name) {
        return nullptr;
    }
    // A renderer's modules
    virtual bool IsDrawModule(const char* pName) { return false; }
    virtual DrawModuleResource* CreateDrawModule(InitContext*, const char* pName, SystemGpuInfo*, std::string_view name) {
        return nullptr;
    }

protected:
    ~ModuleFactory() = default;
};

/// What an emitter owner is set up with (EmitterOwner::Init)
struct EmitterOwnerInitInfo {
    InitContext* pContext = nullptr;
    ModuleFactory* pFactory = nullptr;
    CurveFunctionSource* pCurveFunctions = nullptr;
    SystemGpuInfo* pGpuInfo = nullptr;
    const Resource* pResource = nullptr;
    const EmitterSetOwner* pSetOwner = nullptr;
    u64 userData = 0;
    const IndexSpan* pIndices258 = nullptr;
    const IndexSpan* pIndices270 = nullptr;
    u8* pMemory = nullptr;
    u64 memorySize = 0;
};
static_assert(NN_OFFSETOF(EmitterOwnerInitInfo, pMemory) == 0x48);

// How the owners' buffers are used (nn::gfx::GpuAccess: constant buffers)
constexpr u32 OwnerBufferUsage = 0x10;

/// A compute shader by its key (f_812723c0), its group's size (f_812c5600), and a resource's
/// slot in it (f_812bd080; < 0: none)
const nn::gfx::Shader* FindComputeShader(const EmitterSetOwner& setOwner, u64 key);
s32 GetComputeGroupSize(const nn::gfx::Shader* pShader);
s8 FindComputeSlot(const nn::gfx::Shader* pShader, s32 kind, std::string_view name);
/// vfx_Channel.cpp: the hash of a channel's name, and what a layout's records take beside them (f_812ef780)
u64 CalcNameHash(std::string_view name);
/// vfx_EmitterOwner.cpp: the hash a set and its owner find a channel by, of its name alone
u64 CalcSetChannelId(std::string_view channel);
AlignedSize CalcRecordMemorySize(const AttributeLayout& layout, const IndexSpan& indices);
/// The memory of a layout's channel table, count records and their states (f_812ef120)
AlignedSize CalcAttributeMemorySize(const AttributeLayout& layout, const IndexSpan& indices, s64 recordSize, s32 count);
/// vfx_Channel.cpp: a layout's span (f_812eed00; false: no room), and giving it back
bool InitIndexSpan(IndexSpan* pSpan, Heap& allocator, const AttributeLayout& layout);
void FreeIndexSpan(IndexSpan* pSpan, Heap& allocator);

/// What module and renderer resources are given back with (f_81269920)
struct ModuleFinalizeInfo {
    InitContext* pContext = nullptr;
    u64 userData = 0;
};
struct RendererFinalizeInfo {
    InitContext* pContext = nullptr;
    EmitterOwner* pOwner = nullptr;
    u64 userData = 0;
};
/// What an emitter owner is given back with (f_81271f80)
struct EmitterOwnerFinalizeInfo {
    InitContext* pContext = nullptr;
    u64 reserved08 = 0;
    const EmitterSetOwner* pSetOwner = nullptr;
    u64 userData = 0;
};
/// A channel's largest whole number (f_812c6510)
s32 GetMaxInt(const AttributeChannelDesc& desc);

/// What a module is made from
class ModuleResource {
public:
    virtual Module* CreateModule(ModuleCreateInfo&) { return nullptr; }
    // f_812503b0: its record and owner, then its own setup (OnInit). false: no effect
    bool Init(const char* pData, ModuleResourceInitInfo& info);
    // f_81250400
    void Finalize(const ModuleFinalizeInfo& info);
    std::string_view GetName() const;                         // the record's name (f_81250420)
    const char* GetData() const { return m_pData; }           // f_812504d0
    EmitterOwner* GetOwner() const { return m_pOwner; }       // f_812504c0
    bool IsInitialized() const { return m_IsInitialized != 0; }
    // Its values: "<its name>/<name>" among its owner's (f_81250540 ...)
    FindResult FindFloat(const f32** ppOut, std::string_view name);
    FindResult FindFloat3(const nn::util::Float3** ppOut, std::string_view name);
    FindResult FindInt(const s32** ppOut, std::string_view name);
    FindResult FindBool(const u8** ppOut, std::string_view name);
    FindResult FindWritableFloat(f32** ppOut, std::string_view name);
    // A channel's range and animation, "<its name>/<name>" among its owner's (f_81251570, f_812519d0)
    FindResult FindFloatChannel(FloatChannelRef* pOut, std::string_view name);
    FindResult FindIntChannel(IntChannelRef* pOut, std::string_view name);
    // The id of its channel "<its name>/<name>" (the owner's channel id of that path)
    u64 CalcChannelId(std::string_view name) const;
    virtual const ModuleDesc* GetDesc() const { return nullptr; }
    virtual AlignedSize GetModuleSize() { return {}; }
    virtual s32 GetListEntryCount() { return 0; }
    // How many particle records an emitter needs: the modules that emit say how many, others change that
    virtual bool HasMaxParticleCount() const { return false; }
    virtual bool HasParticleCountChange() const { return false; }
    virtual bool IsRateIgnored() const { return false; }
    virtual s32 CalcMaxParticleCount(const MaxParticleArgs&) const { return 0; }
    virtual s32 ChangeMaxParticleCount(const MaxParticleArgs&, s32 count) const { return count; }

protected:
    virtual bool OnInit(const char* pData, ModuleResourceInitInfo&) { return true; }   // engine vtable +0x340
    virtual void OnFinalize(const ModuleFinalizeInfo&) {}                              // engine vtable +0x348
    ~ModuleResource() = default;

    const char* m_pData = nullptr;      // +0x08: its record (name at +0x20)
    EmitterOwner* m_pOwner = nullptr;   // +0x10
    u8 m_IsInitialized = 0;             // +0x18
};
static_assert(sizeof(ModuleResource) == 0x20);

struct ModuleInitInfo {
    InitContext* pContext = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    u64 userData = 0;
    u8* pIsFadingIn = nullptr;
    u8* pIsEmissionStopped = nullptr;
};
static_assert(sizeof(ModuleInitInfo) == 0x38);

struct RendererInitInfo {
    InitContext* pContext = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    u64 reserved20 = 0;
    u64 userData = 0;
};
static_assert(sizeof(RendererInitInfo) == 0x30);

struct ModuleStartInfo {
    InitContext* pContext = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    ParticleAttributeBuffer* pAttributes = nullptr;
    u64 userData = 0;
    bool isEmissionReplaced = false;                   // a module replaces the emitter's own rate (?)
};
static_assert(NN_OFFSETOF(ModuleStartInfo, isEmissionReplaced) == 0x30);

struct RendererStartInfo {
    InitContext* pContext = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    ParticleAttributeBuffer* pAttributes = nullptr;
    u64 userData = 0;
    LinearAllocator* pGpuAllocator = nullptr;
    u8* pGpuMemory = nullptr;
    nn::gfx::GpuAddress gpuAddress{};
    s64 gpuOffset = -1;
};
static_assert(sizeof(RendererStartInfo) == 0x58);

struct RendererSecondStartInfo {
    InitContext* pContext = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    ParticleAttributeBuffer* pAttributes = nullptr;
    Renderer* pRenderer = nullptr;
    u64 userData = 0;
};
static_assert(sizeof(RendererSecondStartInfo) == 0x38);

struct AttributeBindInfo {
    InitContext* pContext = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    ParticleAttributeBuffer* pAttributes = nullptr;
    u64 userData = 0;
};
static_assert(sizeof(AttributeBindInfo) == 0x30);

/// What modules and renderers list for the emitter's owner (?)
struct EmitterListEntry {
    u64 offset = 0;   // in the attribute buffer's record
    u64 size = 0;     // bytes
};

/// An emitter's GPU memory: part after part
struct EmitterGpuMemory {
    LinearAllocator allocator{};
    u8* pMapped = nullptr;
    nn::gfx::GpuAddress address{};

    nn::gfx::GpuAddress GetAddress(const void* pPart) const {
        nn::gfx::GpuAddress part = address;
        part.Offset(static_cast<const u8*>(pPart) - pMapped);
        return part;
    }
};

// How the emitters' buffers are used (nn::gfx::GpuAccess: constant and unordered access buffers)
constexpr u32 EmitterBufferUsage = 0x50;

/// f_812bcaa0: the alignment a buffer of this use needs
u64 GetGpuBufferAlignment(const nn::gfx::Device* pDevice, u32 usage);
/// f_812bca30: copyCount copies, each aligned
s64 CalcGpuBufferSize(const nn::gfx::Device* pDevice, s64 size, s32 copyCount, u32 usage);

}  // namespace nn::vfx
