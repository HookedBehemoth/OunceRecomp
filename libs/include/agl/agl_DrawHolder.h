#pragma once

#include "agl/agl_DrawContext.h"
#include "agl/agl_DriverQueues.h"
#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/gfx/gfx_Queue.h"
#include "nn/gfx/gfx_SamplerState.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"

// The draw holder as the recording code uses it: the command list it records into, made on a thread's stack for a layer.
// JobHolder (agl_DrawContext.h) is the same object as the draw code uses it

namespace nn::gfx {
class Device;
}

namespace agl {

struct BlitWindow;
struct RenderManagerArg;
struct DrawHolder;
struct PrimaryQueueArg;

namespace lyr {
struct CommandList;
struct CopyList;
struct LayerList;
struct OwnControlList;
}

/// A sead delegate of the game's as it lies in an object: its class (the game's vtable), the object, the member function
struct DelegateOfGame {
    const void* pVtable = nullptr;
    void* pObject = nullptr;
    const void* pMethod = nullptr;
    s64 methodAdjust = 0;
};
static_assert(sizeof(DelegateOfGame) == 0x20);

/// The game's pools of texture and sampler descriptors, which hold nothing: the ids alone say which descriptor is meant
struct DescriptorPool;

/// The graphics device's fields the recording and submits read
/// The device's part from +0x30, an object of the game's own: its gate functions take it (frame_gate_primary,
/// f_83490800). The queue, the primary command buffer, the frame ring's counters, fences and events, the
/// pools and their locks. (The offsets in the comments are the device's: this one's are 0x30 less.)
struct PrimaryQueue {
    static constexpr u32 RingCount = 2;

    NvnMemoryPoolObject* pCounterPool = nullptr;   // +0x030: the counter buffers' (the engine's primary commands lay in it too)
    u8 reserved038[8] = {};
    NvnCommandBufferObject* pImmediateCommands = nullptr;   // +0x040: the NVN command buffer of a holder that records no list
    u8 reserved048[0x60 - 0x48] = {};
    nn::gfx::CommandListRef lastCommands;   // +0x060: the last recorded frame's
    nn::gfx::Queue* pQueue = nullptr;       // +0x068: the main queue
    u8 reserved070[0x80 - 0x70] = {};
    BlitWindow* pWindow = nullptr;          // +0x080: the window's textures (none when the argument's size is not positive)
    NvnBufferObject* pCounterBuffers[RingCount] = {};   // +0x088
    u8* pCounterData[RingCount] = {};       // +0x098
    NvnMemoryPoolObject* pScratchPool = nullptr;   // +0x0a8
    u32 scratchSize = 0;                    // +0x0b0
    u8 reserved0b4[4] = {};
    nn::gfx::Sync* pFences[RingCount] = {};   // +0x0b8: each frame's submission
    u8 reserved0c8[8] = {};
    u8 submitPreviousGate = 0;              // +0x0d0
    u8 reserved0d1[7] = {};
    u8 reserved0d8[8] = {};
    nn::gfx::Event events[RingCount] = {};   // +0x0e0: 1 once the CPU lets the frame's gate go
    u8 reserved100[0x160 - 0x100] = {};
    u32 ringCount = 0;                      // +0x160
    u32 recordIndex = 0;                    // +0x164
    u32 waitIndex = 0;                      // +0x168
    u32 reserved16c = 0;
    NvnDeviceObject* pNvnDevice = nullptr;   // +0x170
    nn::gfx::Device* pGfxDevice = nullptr;   // +0x178
    u8 reserved180[0x1c0 - 0x180] = {};
    nn::gfx::SamplerStorage defaultSampler;  // +0x1c0: the sampler registered first
    s32 defaultSamplerId = 0;               // +0x200
    u8 reserved204[4] = {};
    u8 reserved208[8] = {};
    s32 nextSamplerId = 0;                  // +0x210: from the reserved ones on
    s32 nextTextureId = 0;                  // +0x214
    s32 textureCount = 0;                   // +0x218: how many ids textures have
    s32 samplerCount = 0;                   // +0x21c: samplers
    nn::os::MutexType queueMutex;           // +0x220
    nn::os::MutexType texturePoolMutex;     // +0x240
    nn::os::MutexType samplerPoolMutex;     // +0x260
    DelegateOfGame delegate;                // +0x280: of the device, its method one that does nothing
    DelegateOfGame* pCallable = nullptr;    // +0x2a0: the delegate
    u8 isRecording = 0;                     // +0x2a8
    u8 debugEnabled = 0;                    // +0x2a9: GraphicsDeviceArg::debugEnabled
    u8 reserved2aa[6] = {};

    /// The queue, the window's textures when the argument's size is positive, the ring's two events, the primary
    /// command buffer and a 32-byte mapped counter buffer a frame, the shader scratch memory and the ring's fences, from
    /// the heap (sead_device_queue_pools)
    GUEST_REPLACE(sead_device_queue_pools) void Create(NvnDeviceObject* pDevice, const DescriptorPool* pTexturePool,
                                                        const DescriptorPool* pSamplerPool, const PrimaryQueueArg& arg,
                                                        sead::Heap* pHeap);
    GUEST_REPLACE(frame_gate_primary) void BeginPrimaryGate();                // frame_gate_primary
    GUEST_REPLACE(primary_signal) void SignalPrimaryEvent();              // f_83490800
    NvnBufferObject* GetRecordCounterBuffer() const { return pCounterBuffers[recordIndex < RingCount ? recordIndex : 0u]; }
    u8* GetWaitCounterData() const { return pCounterData[waitIndex < RingCount ? waitIndex : 0u]; }
    nn::gfx::Sync& GetRecordFence() const { return *pFences[recordIndex < RingCount ? recordIndex : 0u]; }
    const nn::gfx::Sync& GetWaitFence() const { return *pFences[waitIndex < RingCount ? waitIndex : 0u]; }
    nn::gfx::Event& GetRecordEvent() { return events[recordIndex]; }
};
static_assert(NN_OFFSETOF(PrimaryQueue, pCounterPool) == 0x30 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, pImmediateCommands) == 0x40 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, pQueue) == 0x68 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, pCounterBuffers) == 0x88 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, pCounterData) == 0x98 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, pScratchPool) == 0xa8 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, pFences) == 0xb8 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, submitPreviousGate) == 0xd0 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, pWindow) == 0x80 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, events) == 0xe0 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, ringCount) == 0x160 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, recordIndex) == 0x164 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, waitIndex) == 0x168 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, pNvnDevice) == 0x170 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, defaultSampler) == 0x1c0 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, nextSamplerId) == 0x210 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, samplerCount) == 0x21c - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, queueMutex) == 0x220 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, texturePoolMutex) == 0x240 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, samplerPoolMutex) == 0x260 - 0x30);
static_assert(NN_OFFSETOF(PrimaryQueue, isRecording) == 0x2a8 - 0x30);

/// What comes before the primary queue in the device
/// The draw context's lock (the device's +0x28, made by gfx_device_setup: 0x28 bytes, f_80d33660)
struct DrawContextLock {
    u32 reserved00 = 0;        // (cleared when made; no reader in the game)
    u8 reserved04[4] = {};
    nn::os::MutexType mutex;   // +0x08: recursive
};
static_assert(sizeof(DrawContextLock) == 0x28);

struct GraphicsDeviceHead {
    const void* pVtable = nullptr;
    u8 reserved008[0x20 - 0x08] = {};   // (sead's disposer: its heap and list node)
    engine::GuestCode drawLockCallback{};   // +0x20: called with true to lock the draw context, false to unlock (none:
                                            // the lock's mutex)
    DrawContextLock* pDrawLock = nullptr;   // +0x28
};
static_assert(sizeof(GraphicsDeviceHead) == 0x30);

struct GraphicsDevice : GraphicsDeviceHead, PrimaryQueue {
    /// The draw context locked: the callback with true when there is one, else the lock's mutex (sead's Graphics
    /// lockDrawContext)
    GUEST_REPLACE(gfx_device_lock_draw_context) void LockDrawContext();
    /// Unlocked: the callback with false, else the lock's mutex (unlockDrawContext)
    GUEST_REPLACE(gfx_device_unlock_draw_context) void UnlockDrawContext();
    /// The draw context's lock callback (lock: true, unlock: false)
    GUEST_CODE() static void CallDrawLockCallback(engine::GuestCode code, bool lock);
    /// The nn::gfx device, the texture and sampler pools in a memory pool of their own from the heap, and the default
    /// sampler, registered first (desc_pools_create, a virtual function of sead's graphics)
    GUEST_REPLACE(desc_pools_create) void CreateDescriptorPools(void* pHeap);
};
static_assert(sizeof(GraphicsDevice) == 0x30 + sizeof(PrimaryQueue));
static_assert(sizeof(GraphicsDevice) == 0x2b0);
/// The engine's graphics device (agl_DisplayFrameInit.cpp sets it)
__attribute__((weak)) extern GraphicsDevice* s_pGraphicsDevice;

/// The primary queue's making's argument (sead_framework_graphics_init's: sead_device_queue_pools)
struct PrimaryQueueArg {
    u8 reserved00[0x18] = {};      // (the queue's and the primary command buffer's memory sizes on the console)
    u32 scratchMemoryScale = 0;    // +0x18: the shader scratch memory, times the NVN device's recommended factor
    u32 ringCount = 0;             // +0x1c
    f32 windowWidth = 0.0f;        // +0x20
    f32 windowHeight = 0.0f;       // +0x24
    u8 reserved28[4] = {};
    u8 tripleBuffer = 0;           // +0x2c: bit 0: the window's textures 3, else 2
    u8 reserved2d[3] = {};
    u32 presentInterval = 0;       // +0x30
    u8 reserved34 = 0;
    u8 prefersRgba16f = 0;         // +0x35: the window's added format RGBA16F, else RGB10A2
    u8 reserved36[2] = {};
    void* pNativeWindow = nullptr; // +0x38
    const void* pDisplay = nullptr;      // +0x40: the vi display (a guess: the framework's +0x1a8); with the layer, a
                                         // format is added
    const void* pLayer = nullptr;        // +0x48: the vi layer the native window is of
    const char* pName = nullptr;         // +0x50: kept in s_pFrameworkName
};
static_assert(NN_OFFSETOF(PrimaryQueueArg, ringCount) == 0x1c);
static_assert(NN_OFFSETOF(PrimaryQueueArg, presentInterval) == 0x30);
static_assert(NN_OFFSETOF(PrimaryQueueArg, pNativeWindow) == 0x38);
static_assert(sizeof(PrimaryQueueArg) == 0x58);
/// The framework's name the primary queue's making keeps ("sead::GameFrameworkOunce")
__attribute__((weak)) extern const char* s_pFrameworkName;

/// The graphics device's making's argument (sead_framework_graphics_init's)
struct GraphicsDeviceArg {
    NvnDeviceObject* pNvnDevice = nullptr;   // +0x0
    s32 textureCount = 0;         // +0x8: the texture pool's descriptors
    u32 depthMode = 0;            // +0xc: sead::DepthMode's (0: -1 to 1, 1: 0 to 1)
    u8 debugCallback = 0;         // +0x10: NVN's debug callback installed without its debug layer
    u8 debugEnabled = 0;          // +0x11: the debug layer or the callback; kept at the device's +0x2a9
};
static_assert(NN_OFFSETOF(GraphicsDeviceArg, debugEnabled) == 0x11);

/// The device made in its memory: its class, the arg's NVN device and texture count, 0x1000 samplers, the pools'
/// locks, its delegate; the NVN device's window origin upper left and its depth mode the arg's (and the engine's)
GUEST_REPLACE(gfx_device_construct) void ConstructGraphicsDevice(GraphicsDevice* pDevice, const GraphicsDeviceArg& arg);
/// The made device's set-up with the heap: its draw context's lock and, under it, its descriptors' pools
/// (gfx_device_setup)
void SetupGraphicsDevice(GraphicsDevice* pDevice, sead::Heap* pHeap);

/// The render manager's fields the recording uses
/// A texture object of the manager's
struct TextureObject {
    NvnTextureObject nvnTexture = {};   // +0x00
    s32 references = 0;         // +0x80
    u16 useIndex = 0;           // +0x84: of its UseRecord
};
static_assert(NN_OFFSETOF(TextureObject, references) == 0x80);
static_assert(NN_OFFSETOF(TextureObject, useIndex) == 0x84);

/// A registered texture's reference of its object
struct TextureHandle {
    TextureObject* pObject = nullptr;
};

/// The manager's texture of a texture id
struct RegisteredTexture {
    static constexpr u32 Flag_ClearAtUse = 1u << 0;   // cleared the first time it is a target
    static constexpr u32 Flag_Used = 1u << 1;

    s32 references = 0;
    u32 flags = 0;                             // +0x04: Flag_*
    u32 lastFrame = 0;                         // +0x08: when it was registered
    u32 unk0c = 0;
    const char* pName = nullptr;               // +0x10
    TextureHandle* pHandle = nullptr;          // +0x18
    const NvnTextureObject* pNvnTexture = nullptr;   // +0x20
};
static_assert(NN_OFFSETOF(RegisteredTexture, pHandle) == 0x18);
static_assert(sizeof(RegisteredTexture) == 0x28);

/// A list of unused objects
template <typename T>
struct UnusedList {
    s32 count = 0;        // +0x00
    s32 capacity = 0;     // +0x04
    T** ppItems = nullptr;   // +0x08

    /// (dropped when the list is full)
    void Add(T* pItem) {
        if (count < capacity) ppItems[count++] = pItem;
    }
};

/// Whether the GPU has used a texture's memory since it was given out
struct UseRecord {
    u64 value = 0;
    u64 timestamp = 0;
    u8 unk10[0x10] = {};
};
static_assert(sizeof(UseRecord) == 0x20);

/// How a use is recorded
enum class UseReport : u8 {
    None = 0,
    ClearBuffer = 1,
    Value = 2,
    Counter0 = 3,
    Counter16 = 4,
};

/// How a texture is sampled
/// SamplerDesc::wrap (NVN's numbers)
enum class SamplerWrap : u8 {
    Clamp = 0,
    Repeat = 1,
    MirrorClamp = 2,
    MirrorClampToEdge = 3,
    MirrorClampToBorder = 4,
    ClampToBorder = 5,
    MirroredRepeat = 6,
    ClampToEdge = 7,
};
/// SamplerDesc::minFilter, magFilter
enum class SamplerFilter : u8 {
    Nearest = 0,
    Linear = 1,
};
/// SamplerDesc::mipFilter
enum class SamplerMipFilter : u8 {
    None = 0,
    Nearest = 1,
    Linear = 2,
};

struct SamplerDesc {
    f32 borderColor[4] = {};
    f32 minLod = 0.0f;         // +0x10
    f32 maxLod = 0.0f;         // +0x14
    f32 lodBias = 0.0f;        // +0x18
    u8 magFilter = 0;          // +0x1c
    u8 minFilter = 0;          // +0x1d
    u8 mipFilter = 0;          // +0x1e
    u8 wrap[3] = {};           // +0x1f
    u8 maxAnisotropy = 0;      // +0x22
    u8 compareFunc = 0;        // +0x23
    u8 reductionFilter = 0;    // +0x24
    u8 unk25 = 0;
    u16 flags = 0;             // +0x26: Flag_*

    static constexpr u16 Flag_Compare = 1u << 0;
    u16 GetHash() const;
    /// The description of a sampler; the flags only Flag_Compare (sampler_desc_from_nvn)
    GUEST_REPLACE(sampler_desc_from_nvn) void SetFromSampler(const nn::gfx::SamplerState* pSampler);
    bool IsSame(const SamplerDesc& other) const;
    /// A new sampler's: opaque black outside, linear, clamped to the edge, every level up to the fifteenth
    static SamplerDesc MakeDefault();
};
static_assert(NN_OFFSETOF(SamplerDesc, maxAnisotropy) == 0x22);
static_assert(sizeof(SamplerDesc) == 0x28);

struct RegisteredSampler {
    static constexpr u8 Flag_Made = 1u << 0;   // its sampler is, and it is in the sorted list

    SamplerDesc desc;
    nn::gfx::SamplerStorage sampler;   // +0x28
    const char* pName = nullptr;   // +0x68
    u32 lastFrame = 0;             // +0x70
    u16 hash = 0;                  // +0x74
    s16 references = 0;            // +0x76
    u8 flags = 0;                  // +0x78
    u8 unk79[7] = {};
};
static_assert(NN_OFFSETOF(RegisteredSampler, hash) == 0x74);
static_assert(sizeof(RegisteredSampler) == 0x80);

/// The manager's samplers
struct RegisteredSamplerArray {
    u32 count = 0;
    u8 reserved04[4] = {};
    RegisteredSampler* pItems = nullptr;   // +0x08

    /// That many samplers from the heap, each with a new sampler's description and none made (agl_rm_samplers_alloc):
    /// nothing for none or a full heap
    void Allocate(s32 newCount, sead::Heap* pHeap);
};
static_assert(sizeof(RegisteredSamplerArray) == 0x10);

/// The storage classes of a format: plain, compressible, linear
struct TextureStorageClasses {
    s16 plain = 0;
    s16 compressible = 0;
    s16 linear = 0;
};
static_assert(sizeof(TextureStorageClasses) == 6);

/// RenderManager::clearFlags
enum class ManagerClearFlag : u8 {
    None = 0,
    ShareSamplers = 1u << 0,   // equal samplers share an id
    AtUse = 1u << 5,           // textures are cleared at their first use
    Made = 0x61,               // (as the manager is made: bit 6 too, which nothing in the game reads)
};
NN_UTIL_ENUM_FLAGS(ManagerClearFlag)

/// RenderManager::useFlags: how the frame starts, and how textures are cleared at their first use
enum class ManagerUseFlag : u8 {
    None = 0,
    SlotTextures = 1u << 1,   // the frame starts with a texture bound at every slot
    SlotBlocks = 1u << 2,     // and a block at every block slot
    Conditional = 1u << 4,    // cleared only when the GPU finds the record not used
    EnableEach = 1u << 5,     // rendering goes on after each clear, else after the last
    ReportFirst = 1u << 6,    // the use is recorded before the clear, else after
    Made = 0x1e,              // (as the manager is made: bit 3 too, which nothing in the game reads)
};
NN_UTIL_ENUM_FLAGS(ManagerUseFlag)

/// RenderManager::memoryFlags
enum class ManagerMemoryFlag : u8 {
    None = 0,
    WholeBarrier = 1u << 2,            // the frame's first barrier (ManagerFlag::StartBarrier) takes bit 8 too
    CompressibleCpuCached = 1u << 5,   // the CPU's caches hold a compressible pool's memory, else the CPU does not see it
    Made = 1u << 3,                    // (as the manager is made; nothing in the game reads the bit)
};
NN_UTIL_ENUM_FLAGS(ManagerMemoryFlag)

/// RenderManager::optionFlags
enum class ManagerOptionFlag : u32 {
    None = 0,
    Made = 1u << 7,            // (as the manager is made; nothing in the game reads the bit)
    AdaptiveZcull = 1u << 10,  // depth textures get NVN's adaptive Zcull
};
NN_UTIL_ENUM_FLAGS(ManagerOptionFlag)

/// RenderManager::flags
enum class ManagerFlag : u8 {
    None = 0,
    StartBarrier = 1u << 1,         // the frame starts with a barrier
    ConservativeRaster = 1u << 4,
    Made = 0x1c,                    // (as the manager is made: bits 2 and 3 too, which nothing reads after the constructor)
};
NN_UTIL_ENUM_FLAGS(ManagerFlag)

struct RenderManager {
    static constexpr u8 BarrierFlags_Made = 1u << 3;     // (nothing in the game reads the bit)
    static constexpr u8 BarrierFlag_ReadBuilderFlags = 1u << 0;
    static constexpr u8 BarrierFlag_L2Cache = 1u << 1;   // a barrier on textures takes the L2 cache too

    const void* pVirtuals = nullptr;     // +0x000: the image's
    DelegateOfGame delegate;             // +0x008: of the manager, its method one that does nothing
    driver::DriverQueues driverQueues;   // +0x028: the queues the CPU submits to and may wait for
    lyr::OwnControlList* pOwnList = nullptr;   // +0x4b0: an untitled list with control memory of its own (its use not
                                               // found)
    void* pDevice = nullptr;      // +0x4b8: the nn::gfx::Device
    nn::os::MutexType programMutex;   // +0x4c0: for the shaders of programs made again
    nn::os::MutexType immediateMutex;   // +0x4e0: for the immediate command buffer
    u8 reserved500[0x970 - 0x500] = {};   // +0x500: the immediate list (GetImmediateList)
    nn::os::MutexType copyListMutex;    // +0x970: for the copy list
    lyr::CopyList* pCopyList = nullptr;    // +0x990: a second immediate list, which texel copies may take (none: they take
                                           // the immediate one)
    const UniformBlock* pSlotBlock = nullptr;      // +0x998: bound at every block slot when the frame starts (ManagerUseFlag::SlotBlocks)
    const UniformBlock* pDefaultBlock = nullptr;   // +0x9a0: the views' uniform block when they have none
    u32 storageClassCount = 0;    // +0x9a8
    u32 reserved9ac = 0;
    const TextureStorageClasses* pStorageClasses = nullptr;   // +0x9b0
    u32 storageClassListCapacity = 0;   // +0x9b8
    u8 reserved9bc[4] = {};
    s16* pStorageClassList = nullptr;   // +0x9c0: each storage class of pStorageClasses once
    s32 storageClassListCount = 0;      // +0x9c8
    u8 barrierFlags = 0;          // +0x9cc: BarrierFlag_*
    u8 reserved9cd[3] = {};
    nn::os::MutexType textureMutex;   // +0x9d0: for the lists of unused objects
    u32 textureCount = 0;         // +0x9f0: of the registered textures
    u8 reserved9f4[4] = {};
    RegisteredTexture* pTextures = nullptr;   // +0x9f8
    UnusedList<RegisteredTexture> releasedTextures[2];   // +0xa00
    u32 handleCount = 0;          // +0xa20: the textures' count over the arg's texturesPerHandle
    u8 reserveda24[4] = {};
    TextureHandle* pHandles = nullptr;   // +0xa28
    UnusedList<TextureHandle> unusedHandles;   // +0xa30
    u32 objectCount = 0;          // +0xa40: one for each handle
    u8 reserveda44[4] = {};
    TextureObject* pObjects = nullptr;   // +0xa48
    UnusedList<TextureObject> unusedObjects;   // +0xa50
    u8 releasedList = 0;          // +0xa60: the list releases go to; past the end: the first
    u8 otherReleasedList = 0;     // +0xa61
    u16 firstTextureId = 0;       // +0xa62
    u32 textureCursor = 0;        // +0xa64: where the next search for a free one begins
    s32 registeredCount = 0;      // +0xa68
    u8 reserveda6c[4] = {};
    sead::FixedSafeString<0x40> reserveda70;   // ("Default" when made; no reader in the game)
    char* pLogFilter = nullptr;   // +0xac0: the name texture_objects_log looks for in the textures' names (a buffer)
    s32 logFilterSize = 0;        // +0xac8: its buffer's size
    char logFilterText[0x100] = {};   // +0xacc: that buffer ("untitiled", as the engine has it)
    u8 reservedbcc[4] = {};
    s32 reservedbd0 = 0;          // (-1 when made; no reader in the game)
    u8 reservedbd4[4] = {};
    nn::os::MutexType samplerMutex;   // +0xbd8: for the samplers
    RegisteredSamplerArray samplers;   // +0xbf8
    UnusedList<RegisteredSampler> sortedSamplers;   // +0xc08: every one that was made, by hash
    u16 firstSamplerId = 0;       // +0xc18
    u16 samplerCursor = 0;        // +0xc1a: the last one taken
    s16 usedSamplerCount = 0;     // +0xc1c
    u8 reservedc1e[2] = {};
    nn::os::MutexType reservedc20;          // (made and destroyed; nothing in the game locks it)
    nn::os::MutexType deletedMutex;         // +0xc40: for the lists of deleted objects
    sead::ListImpl deletedObjects[2];       // +0xc60: what is destroyed when the frames have turned back to its list (f_805572e0)
    u32 peakDeletedCount = 0;               // +0xc90: the most of a turn
    ManagerClearFlag clearFlags = ManagerClearFlag::None;            // +0xc94
    ManagerMemoryFlag memoryFlags = ManagerMemoryFlag::None;         // +0xc95
    ManagerUseFlag useFlags = ManagerUseFlag::None;                  // +0xc96
    ManagerFlag flags = ManagerFlag::None;                           // +0xc97
    s32 reservedc98 = 0;          // (-1 when made; f_80672260 reads it for the pipelines' flags3b18 bit 9 only, which nothing in the game tests)
    UseReport useReport = UseReport::None;   // +0xc9c
    u8 deletedList = 0;           // +0xc9d: the list this frame's go to
    u8 otherDeletedList = 0;      // +0xc9e
    u8 reservedc9f = 0;
    GPUMemBlockBase useMemory;    // +0xca0: the uses' records, a UseRecord each
    NvnBufferObject useBuffer;    // +0xce0: over them
    u64 useAddress = 0;           // +0xd10: their GPU address
    ManagerOptionFlag optionFlags = ManagerOptionFlag::None;         // +0xd18
    s32 openCommandBuffers = 0;   // +0xd1c
    s32 textureObjectCount = 0;   // +0xd20
    s32 samplerObjectCount = 0;   // +0xd24
    s32 vertexBufferCount = 0;    // +0xd28
    s32 bufferObjectCount = 0;    // +0xd2c
    s32 copyBufferCount = 0;      // +0xd30: the buffers a texture is copied into, while they live
    s32 queryBufferCount = 0;     // +0xd34: the occlusion queries' report buffers
    s32 indexBufferCount = 0;     // +0xd38
    s32 reservedd3c[5] = {};      // (counts of other kinds; no reader in the game, nor of what follows)
    u64 reservedd50[3] = {};
    sead::FixedSafeString<0x80> reservedd68;

    /// The counts of the manager's objects by kind, from openCommandBuffers (ObjectKind_*)
    static constexpr s32 ObjectKind_VertexBuffer = 3;
    static constexpr s32 ObjectKind_Buffer = 4;
    static constexpr s32 ObjectKind_CopyBuffer = 5;
    static constexpr s32 ObjectKind_QueryBuffer = 6;
    static constexpr s32 ObjectKind_IndexBuffer = 7;
    s32& GetObjectCount(s32 kind) { return (&openCommandBuffers)[kind]; }
    /// Made in its memory: its queues without a queue, no object of any kind, its flags; it is the device's delegate's
    /// object and gives the device its draw lock callback, both functions that do nothing
    void Construct();
    /// nvnMemoryPoolInitialize of the builder (the manager counts no pool)
    /// The manager's objects (agl_driver_mgr_dl): an untitled list of its own, the slot and default blocks (16 vectors
    /// each, zero), the storage classes of each format and sample count and the list of the different ones, the samplers,
    /// the textures, their handles and objects from the device's next ids on, the immediate list's and the copy list's
    /// command memory, the uses' records and their buffer; then the driver's queues
    GUEST_REPLACE(agl_driver_mgr_dl) void Initialize(const RenderManagerArg& arg, sead::Heap* pHeap, sead::Heap* pTimestampHeap);
    GUEST_REPLACE(agl_rm_pool_initialize) void InitializePool(NvnMemoryPoolObject* pPool, const NvnMemoryPoolBuilderObject* pBuilder);
    /// nvnBufferInitialize of the builder, counted as an object of the kind
    GUEST_REPLACE(agl_rm_buffer_initialize) void InitializeBuffer(NvnBufferObject* pBuffer, const NvnBufferBuilderObject* pBuilder, s32 kind);
    /// nvnBufferFinalize, the buffer no longer counted as an object of the kind
    GUEST_REPLACE(agl_rm_buffer_finalize) void FinalizeBuffer(NvnBufferObject* pBuffer, s32 kind);

    /// The immediate list (+0x500), which one holder at a time records into
    lyr::LayerList& GetImmediateList();
    /// The holder records into the immediate list: it locks it until the holder's EndImmediate
    void BeginImmediate(DrawHolder& holder);

    /// The texture of an id (the first one's past the count)
    RegisteredTexture& GetTexture(s32 id) {
        const u32 index = static_cast<u32>(id) - firstTextureId;
        return pTextures[index < textureCount ? index : 0u];
    }
    GUEST_REPLACE(conservative_raster) void SetConservativeRaster(DrawHolder& holder, u32 mode, u32 bits) const;
    /// The holder's primitive restart: on with the index, off for index 0
    GUEST_REPLACE(agl_rm_primitive_restart) void SetPrimitiveRestart(DrawHolder& holder, u32 restartIndex) const;
};
static_assert(NN_OFFSETOF(RenderManager, driverQueues) == 0x28);
static_assert(NN_OFFSETOF(RenderManager, barrierFlags) == 0x9cc);
static_assert(NN_OFFSETOF(RenderManager, reserveda70) == 0xa70);
static_assert(NN_OFFSETOF(RenderManager, logFilterText) == 0xacc);
static_assert(NN_OFFSETOF(RenderManager, reservedc20) == 0xc20);
static_assert(NN_OFFSETOF(RenderManager, reservedc98) == 0xc98);
static_assert(NN_OFFSETOF(RenderManager, deletedList) == 0xc9d);
static_assert(NN_OFFSETOF(RenderManager, reservedd50) == 0xd50);
static_assert(sizeof(RenderManager) == 0xdf8);
static_assert(NN_OFFSETOF(RenderManager, copyBufferCount) == 0xd30);
static_assert(NN_OFFSETOF(RenderManager, vertexBufferCount) == 0xd28);
static_assert(NN_OFFSETOF(RenderManager, indexBufferCount) == 0xd38);
static_assert(NN_OFFSETOF(RenderManager, pDevice) == 0x4b8);
static_assert(NN_OFFSETOF(RenderManager, pLogFilter) == 0xac0);
static_assert(NN_OFFSETOF(RenderManager, programMutex) == 0x4c0);
static_assert(NN_OFFSETOF(RenderManager, pSlotBlock) == 0x998);
static_assert(NN_OFFSETOF(RenderManager, pDefaultBlock) == 0x9a0);
static_assert(NN_OFFSETOF(RenderManager, storageClassCount) == 0x9a8);
static_assert(NN_OFFSETOF(RenderManager, pStorageClasses) == 0x9b0);
static_assert(NN_OFFSETOF(RenderManager, textureCursor) == 0xa64);
static_assert(NN_OFFSETOF(RenderManager, optionFlags) == 0xd18);
static_assert(NN_OFFSETOF(RenderManager, textureMutex) == 0x9d0);
static_assert(NN_OFFSETOF(RenderManager, samplerMutex) == 0xbd8);
static_assert(NN_OFFSETOF(RenderManager, samplers) == 0xbf8);
static_assert(NN_OFFSETOF(RenderManager, sortedSamplers) == 0xc08);
static_assert(NN_OFFSETOF(RenderManager, firstSamplerId) == 0xc18);
static_assert(NN_OFFSETOF(RenderManager, samplerObjectCount) == 0xd24);
static_assert(NN_OFFSETOF(RenderManager, bufferObjectCount) == 0xd2c);
static_assert(NN_OFFSETOF(RenderManager, unusedHandles) == 0xa30);
static_assert(NN_OFFSETOF(RenderManager, unusedObjects) == 0xa50);
static_assert(NN_OFFSETOF(RenderManager, registeredCount) == 0xa68);
static_assert(NN_OFFSETOF(RenderManager, textureObjectCount) == 0xd20);
static_assert(NN_OFFSETOF(RenderManager, textureCount) == 0x9f0);
static_assert(NN_OFFSETOF(RenderManager, firstTextureId) == 0xa62);
static_assert(NN_OFFSETOF(RenderManager, clearFlags) == 0xc94);
static_assert(NN_OFFSETOF(RenderManager, samplerMutex) == 0xbd8);
static_assert(NN_OFFSETOF(RenderManager, firstSamplerId) == 0xc18);
static_assert(NN_OFFSETOF(RenderManager, usedSamplerCount) == 0xc1c);
static_assert(NN_OFFSETOF(RenderManager, immediateMutex) == 0x4e0);

/// agl's render manager (the graphics system's texture views are its too)
__attribute__((weak)) extern RenderManager* s_pRenderManager;
static_assert(NN_OFFSETOF(RenderManager, useReport) == 0xc9c);
static_assert(NN_OFFSETOF(RenderManager, pOwnList) == 0x4b0);
static_assert(NN_OFFSETOF(RenderManager, storageClassListCount) == 0x9c8);
static_assert(NN_OFFSETOF(RenderManager, pHandles) == 0xa28);
static_assert(NN_OFFSETOF(RenderManager, pObjects) == 0xa48);
static_assert(NN_OFFSETOF(RenderManager, useMemory) == 0xca0);
static_assert(NN_OFFSETOF(RenderManager, useBuffer) == 0xce0);
static_assert(NN_OFFSETOF(RenderManager, useAddress) == 0xd10);
static_assert(NN_OFFSETOF(RenderManager, flags) == 0xc97);
static_assert(NN_OFFSETOF(RenderManager, openCommandBuffers) == 0xd1c);
static_assert(NN_OFFSETOF(RenderManager, copyListMutex) == 0x970);
static_assert(NN_OFFSETOF(RenderManager, pCopyList) == 0x990);
GraphicsDevice& GetGraphicsDevice();
RenderManager& GetRenderManager();

/// DrawHolder::stateFlags
enum class HolderStateFlag : u8 {
    None = 0,
    Saved = 1u << 1,   // savedFlags has a flag
};
NN_UTIL_ENUM_FLAGS(HolderStateFlag)

/// DrawHolder::flags
enum class HolderFlag : u8 {
    None = 0,
    Finish = 1u << 0,       // it has the render manager's immediate list and its lock: both let go at its end
    Submit = 1u << 1,       // it records a compute list of its own: ended and submitted at its end
    OverlapSet = 1u << 2,   // the compute overlap mode on its commands is not the queues' (SetOverlap)
    WaitedJob = 1u << 3,    // its list was submitted from a job that the queues wait for
};
NN_UTIL_ENUM_FLAGS(HolderFlag)

struct DrawHolder {
    static constexpr u8 Raster_Off = 3;
    static constexpr u8 Job_WaitedA = 3;
    static constexpr u8 Job_WaitedB = 5;
    static constexpr s32 MaxTargets = 4;

    /// A holder on the stack that records nothing yet
    DrawHolder();
    ~DrawHolder();
    DrawHolder(const DrawHolder&) = delete;
    DrawHolder& operator=(const DrawHolder&) = delete;

    /// What the list records: any work; compute work (its barriers are the compute stage's alone); 2: the other queues'
    /// own lists, and texel copies (what the console's driver makes of it: unknown; the renderer has no such mode)
    static constexpr u8 RecordingMode_All = 0;
    static constexpr u8 RecordingMode_Compute = 1;
    static constexpr u8 RecordingMode_2 = 2;

    NvnCommandBufferObject* GetCommands() { return &nvnCommands; }
    /// Records no list any more: what comes goes to the device's own command buffer
    void Detach();
    /// Records into the list (none: no list), which it takes from the one it had
    void SetList(lyr::CommandList* pNewList);
    GUEST_REPLACE(cull_pass_mark) void SetRecordingMode(u8 mode);
    /// Ends the immediate list, and lets the render manager's go. The operands are the engine's, not used: where the
    /// memory the list took is written, and a wait; every caller gives none
    GUEST_REPLACE(gfx_immediate_end) void EndImmediate(u64* pCommandUsed, u64* pControlUsed, bool waits);

    void* pVtable = nullptr;              // +0x000
    u8 stateKind = 0;                     // +0x008: 2: live
    HolderStateFlag stateFlags = HolderStateFlag::None;   // +0x009
    u8 reserved00a[6] = {};
    void* pGfxDevice = nullptr;           // +0x010
    u8 reserved018[0xd8 - 0x18] = {};
    NvnCommandBufferObject* pCommands = nullptr;   // +0x0d8: the NVN command buffer recorded into
    u8 reserved0e0[0x108 - 0xe0] = {};
    DrawHolder* pTargetsOwner = nullptr;  // +0x108
    void* boundState = nullptr;           // +0x110
    s32 targetDepth = 0;                  // +0x118
    s32 targetCapacity = 0;               // +0x11c
    void** ppTargets = nullptr;           // +0x120
    void* targets[MaxTargets] = {};       // +0x128
    const void* labels[4] = {};           // +0x148
    HolderSavedFlag savedFlags = HolderSavedFlag::None;   // +0x168
    u8 reserved169[7] = {};
    lyr::CommandList* pList = nullptr;    // +0x170: the list recorded
    lyr::LayerList* pLastList = nullptr;  // +0x178
    s16 listIndex = 0;                    // +0x180: -1: none
    u8 jobKind = 0;                       // +0x182
    u8 recordingMode = 0;                 // +0x183: RecordingMode_*
    u8 rasterMode = 0;                    // +0x184: not 0: conservative raster was set
    u8 rasterBits = 0;                    // +0x185
    u8 worker = 0;                        // +0x186
    HolderFlag flags = HolderFlag::None;  // +0x187
    NvnCommandBufferObject nvnCommands = {};   // +0x188: the holder's own command buffer

    JobHolder& GetJobHolder() { return reinterpret_cast<JobHolder&>(*this); }
};
static_assert(NN_OFFSETOF(DrawHolder, pGfxDevice) == 0x10);
static_assert(NN_OFFSETOF(DrawHolder, pCommands) == 0xd8);
static_assert(NN_OFFSETOF(DrawHolder, pTargetsOwner) == 0x108);
static_assert(NN_OFFSETOF(DrawHolder, targetDepth) == 0x118);
static_assert(NN_OFFSETOF(DrawHolder, ppTargets) == 0x120);
static_assert(NN_OFFSETOF(DrawHolder, labels) == 0x148);
static_assert(NN_OFFSETOF(DrawHolder, savedFlags) == 0x168);
static_assert(NN_OFFSETOF(DrawHolder, pList) == 0x170);
static_assert(NN_OFFSETOF(DrawHolder, listIndex) == 0x180);
static_assert(NN_OFFSETOF(DrawHolder, rasterMode) == 0x184);
static_assert(NN_OFFSETOF(DrawHolder, flags) == 0x187);
static_assert(NN_OFFSETOF(DrawHolder, nvnCommands) == 0x188);

/// RenderManager::BeginImmediate as the game calls it
GUEST_REPLACE(gfx_immediate_begin) void BeginImmediateList(DrawHolder& holder);

}  // namespace agl
