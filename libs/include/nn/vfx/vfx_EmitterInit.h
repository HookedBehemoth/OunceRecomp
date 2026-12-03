#pragma once

#include <memory>
#include <string_view>

#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"
#include "nn/vfx/vfx_LinearAllocator.h"
#include "nn/vfx/vfx_Random.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {

/// Where GPU memory comes from
class GpuHeap {
public:
    virtual s64 Allocate(u64 size, u64 alignment) { return -1; }   // returns where in the pool; < 0: no room
    virtual void* GetMemoryPool() { return nullptr; }
    virtual u32 GetMemoryPoolType() { return 0; }

protected:
    ~GpuHeap() = default;
};

/// Where CPU memory comes from
class Allocator {
public:
    virtual void* Allocate(u64 size, u64 alignment) { return nullptr; }   // null: no room
    virtual bool IsFreeNeeded() { return false; }                         // (?)

protected:
    ~Allocator() = default;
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

/// False: no room
template <typename T>
bool InitArray(ResourceArray<T>* pArray, Allocator& allocator, s32 count, u64 alignment) {
    T* pItems = nullptr;
    if (count != 0) {
        pItems = static_cast<T*>(allocator.Allocate(sizeof(T) * count, alignment));
        if (pItems == nullptr) return false;
        std::uninitialized_value_construct_n(pItems, count);
    }
    pArray->pItems = pItems;
    pArray->count = count;
    pArray->capacity = count;
    pArray->isFreeNeeded = allocator.IsFreeNeeded();
    pArray->isSetUp = 1;
    return true;
}

struct TextureResource;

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
    u8 reserved48[0x28] = {};
    TextureFallbackFunction pTextureFallback = nullptr;
};
static_assert(NN_OFFSETOF(InitContext, pGpuHeap) == 0x40);
static_assert(NN_OFFSETOF(InitContext, pTextureFallback) == 0x70);

/// What a set is made with
struct EmitterSetCreateInfo {
    InitContext* pContext = nullptr;
    CurveFunctionSource* pCurveFunctions = nullptr;
    u64 unk10 = 0;                     // the effect file
    System* pSystem = nullptr;
    u64* pCalcedSetBits = nullptr;
    u64 unk28 = 0;
    s32 groupIndex = 0;
    u32 reserved34 = 0;
    u64 unk38 = 0;
};
static_assert(sizeof(EmitterSetCreateInfo) == 0x40);

/// A set's setup: the first callback's arguments
struct EmitterSetInitInfo {
    InitContext* pContext = nullptr;
    CurveFunctionSource* pCurveFunctions = nullptr;
    u64 unk10 = 0;
    System* pSystem = nullptr;
    u64* pCalcedSetBits = nullptr;
    u64 unk28 = 0;
    s32 groupIndex = 0;
    u32 reserved34 = 0;
    u64 unk38 = 0;
};
static_assert(sizeof(EmitterSetInitInfo) == 0x40);

/// And the later ones'
struct EmitterSetEventInfo {
    InitContext* pContext = nullptr;
    CurveFunctionSource* pCurveFunctions = nullptr;
    u64 unk10 = 0;
    System* pSystem = nullptr;
    u64 unk20 = 0;
    s32 groupIndex = 0;
    u32 reserved2c = 0;
    u64 unk30 = 0;
};
static_assert(sizeof(EmitterSetEventInfo) == 0x38);

/// The emitter setup callbacks' arguments
struct EmitterEventInfo {
    InitContext* pContext = nullptr;
    CurveFunctionSource* pCurveFunctions = nullptr;
    u64 unk10 = 0;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    u64 unk28 = 0;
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
    u64 unk08 = 0;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    u64 unk28 = 0;
    LinearAllocator* pAllocator = nullptr;
};
static_assert(sizeof(ModuleCreateInfo) == 0x38);

struct RendererCreateInfo {
    InitContext* pContext = nullptr;
    u64 unk08 = 0;
    System* pSystem = nullptr;
    SystemGpuInfo* pGpuInfo = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    u64 unk30 = 0;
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
    u64 unk30 = 0;
};
static_assert(sizeof(ModuleResourceInitInfo) == 0x38);

struct RendererResourceInitInfo {
    InitContext* pContext = nullptr;
    ModuleFactory* pFactory = nullptr;
    SystemGpuInfo* pGpuInfo = nullptr;
    EmitterOwner* pOwner = nullptr;
    u64 unk20 = 0;
};
static_assert(sizeof(RendererResourceInitInfo) == 0x28);

/// A kind of module
struct ModuleDesc {
    u8 reserved00[0x18] = {};
    u64 unk18 = 0;                                     // 33 bits, 24 bits: the order

    u32 GetOrder() const { return static_cast<u32>(unk18 >> 33 & 0xffffff); }
};

/// Makes the modules and renderers an effect file names
struct ModuleFactory {
    virtual bool IsModule(const char* pName) { return false; }
    virtual ModuleResource* CreateModule(InitContext*, const char* pName, EmitterOwner*, SystemGpuInfo*, std::string_view name) {
        return nullptr;
    }
    virtual bool IsRenderer(const char* pName) { return false; }
    virtual RendererModuleResource* CreateRenderer(InitContext*, const char* pName, SystemGpuInfo*, std::string_view name) {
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

struct IndexSpan {
    const u16* pIndices = nullptr;
    s32 count = 0;
    u32 reserved0c = 0;
};

/// What an emitter owner is set up with (EmitterOwner::Init)
struct EmitterOwnerInitInfo {
    InitContext* pContext = nullptr;
    ModuleFactory* pFactory = nullptr;
    CurveFunctionSource* pCurveFunctions = nullptr;
    SystemGpuInfo* pGpuInfo = nullptr;
    u64 unk20 = 0;
    const EmitterSetOwner* pSetOwner = nullptr;
    u64 unk30 = 0;
    const IndexSpan* pIndices258 = nullptr;
    const IndexSpan* pIndices270 = nullptr;
    u8* pMemory = nullptr;
    u64 memorySize = 0;
};
static_assert(NN_OFFSETOF(EmitterOwnerInitInfo, pMemory) == 0x48);

// How the owners' buffers are used (nn::gfx::GpuAccess: constant buffers)
constexpr u32 OwnerBufferUsage = 0x10;

/// The engine's, not ported: a compute shader by its key (f_812723c0), its group's size (f_812c5600), and a resource's
/// slot in it (f_812bd080; < 0: none)
const nn::gfx::Shader* FindComputeShader(const EmitterSetOwner& setOwner, u64 key);
s32 GetComputeGroupSize(const nn::gfx::Shader* pShader);
s8 FindComputeSlot(const nn::gfx::Shader* pShader, s32 kind, std::string_view name);
/// vfx_Channel.cpp: the hash of a channel's name, and what a layout's records take beside them (f_812ef780)
u64 CalcNameHash(std::string_view name);
AlignedSize CalcRecordMemorySize(const AttributeLayout& layout, const IndexSpan& indices);
/// A channel's largest whole number (f_812c6510)
s32 GetMaxInt(const AttributeChannelDesc& desc);

/// What a module is made from
class ModuleResource {
public:
    virtual Module* CreateModule(ModuleCreateInfo&) { return nullptr; }
    virtual bool Init(const char* pName, ModuleResourceInitInfo&) { return true; }   // false: no effect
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
    ~ModuleResource() = default;
};

/// What a renderer is made from
class RendererModuleResource {
public:
    virtual Renderer* CreateRenderer(RendererCreateInfo&) { return nullptr; }
    virtual AlignedSize GetGpuMemorySize() { return {}; }
    virtual bool Init(const char* pName, RendererResourceInitInfo&) { return true; }   // false: no effect
    virtual AlignedSize GetRendererSize() { return {}; }
    virtual s32 GetModuleCount() { return 0; }
    virtual s32 GetListEntryCount() { return 0; }

protected:
    ~RendererModuleResource() = default;
};

struct ModuleInitInfo {
    InitContext* pContext = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    u64 unk20 = 0;
    u8* pIsFadingIn = nullptr;
    u8* pIsEmissionStopped = nullptr;
};
static_assert(sizeof(ModuleInitInfo) == 0x38);

struct RendererInitInfo {
    InitContext* pContext = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    u64 unk20 = 0;
    u64 unk28 = 0;
};
static_assert(sizeof(RendererInitInfo) == 0x30);

struct ModuleStartInfo {
    InitContext* pContext = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    ParticleAttributeBuffer* pAttributes = nullptr;
    u64 unk28 = 0;
    bool isEmissionReplaced = false;                   // a module replaces the emitter's own rate (?)
};
static_assert(NN_OFFSETOF(ModuleStartInfo, isEmissionReplaced) == 0x30);

struct RendererStartInfo {
    InitContext* pContext = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    ParticleAttributeBuffer* pAttributes = nullptr;
    u64 unk28 = 0;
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
    u64 unk30 = 0;
};
static_assert(sizeof(RendererSecondStartInfo) == 0x38);

struct AttributeBindInfo {
    InitContext* pContext = nullptr;
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    ParticleAttributeBuffer* pAttributes = nullptr;
    u64 unk28 = 0;
};
static_assert(sizeof(AttributeBindInfo) == 0x30);

/// What modules and renderers list for the emitter's owner (?)
struct EmitterListEntry {
    u64 unk00 = 0;
    u64 unk08 = 0;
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
