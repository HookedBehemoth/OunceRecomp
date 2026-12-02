#pragma once

#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"
#include "nn/vfx/vfx_LinearAllocator.h"
#include "nn/vfx/vfx_Random.h"
#include "nn/vfx/vfx_Renderer.h"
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

/// What every system's effects share
struct InitContext {
    const nn::gfx::Device* pDevice = nullptr;
    Random random{};                                   // +0x08 (f_81277640)
    u64 unk28 = 0;                                     // f_81277630
    u8 reserved30[0x10] = {};
    GpuHeap* pGpuHeap = nullptr;
};
static_assert(NN_OFFSETOF(InitContext, pGpuHeap) == 0x40);

/// A set's setup: the first callback's arguments
struct EmitterSetInitInfo {
    InitContext* pContext = nullptr;
    u64 unk08 = 0;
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
    u64 unk08 = 0;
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
    u64 unk08 = 0;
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

/// What a module is made from
class ModuleResource {
public:
    virtual Module* CreateModule(ModuleCreateInfo&) { return nullptr; }

protected:
    ~ModuleResource() = default;
};

/// What a renderer is made from
class RendererModuleResource {
public:
    virtual Renderer* CreateRenderer(RendererCreateInfo&) { return nullptr; }
    virtual AlignedSize GetGpuMemorySize() { return {}; }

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

/// The engine's (f_812bcaa0): the alignment a buffer of this use needs
u64 GetGpuBufferAlignment(const nn::gfx::Device* pDevice, u32 usage);
/// f_812bca30: copyCount copies, each aligned
s64 CalcGpuBufferSize(const nn::gfx::Device* pDevice, s64 size, s32 copyCount, u32 usage);

}  // namespace nn::vfx
