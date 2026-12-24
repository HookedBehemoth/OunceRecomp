#include "agl/agl_DrawHolder.h"
#include "nn/util/util_BitUtil.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_ComputeList.h"
#include "agl/agl_GameLayer.h"
#include "agl/agl_LayerList.h"
#include "agl/agl_OcclusionDepth.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Mutex.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "agl/agl_WindowBlit.h"
#include "sead/sead_Heap.h"

namespace agl {

namespace {

constexpr usize kVtableHeader = 0x10;   // (a vtable symbol's address to its first function)

void* GetVtable(void* pSymbol) { return static_cast<u8*>(pSymbol) + kVtableHeader; }

// The rooms sead takes from the heap for NVN's objects (a queue's and a command buffer's larger than NVN's)
constexpr u64 kQueueRoom = 0x3000;
constexpr u64 kCommandBufferRoom = 0xc0;

// The primary queue's pools: the events' words and the command memory the host reads; the scratch memory the GPU's
constexpr nn::gfx::NvnMemoryPoolFlags kHostPoolFlags =
    nn::gfx::NvnMemoryPoolFlags::CpuUncached | nn::gfx::NvnMemoryPoolFlags::GpuUncached;
constexpr nn::gfx::NvnMemoryPoolFlags kScratchPoolFlags =
    nn::gfx::NvnMemoryPoolFlags::CpuNoAccess | nn::gfx::NvnMemoryPoolFlags::GpuCached;
constexpr u64 kPage = 0x1000;
constexpr u32 kEventWordsSize = 0x1000;
constexpr u32 kEventWordSize = 4;
constexpr u32 kCounterSize = 0x20;   // a frame's counter buffer at the command memory's end

static_assert(sizeof(BlitWindow) == 0xd0);

template <typename T>
T* AllocStorage(sead::Heap* pHeap, u64 room = sizeof(T)) {
    return static_cast<T*>(engine::heap_alloc(room, pHeap, 8));
}

// A pool of the flags over storage of the heap, its role the maker's
NvnMemoryPoolObject* MakePool(nn::gfx::ResourceBackend& gfx, NvnDeviceObject* pNvnDevice,
                              nn::gfx::NvnMemoryPoolFlags flags, u64 size,
                                 sead::Heap* pHeap, engine::PoolRole role, const char* pMaker) {
    auto* pPool = AllocStorage<NvnMemoryPoolObject>(pHeap);
    NvnMemoryPoolBuilderObject builder = {};
    gfx.MemoryPoolBuilderSetDefaults(&builder);
    gfx.MemoryPoolBuilderSetDevice(&builder, pNvnDevice);
    gfx.MemoryPoolBuilderSetFlags(&builder, flags);
    gfx.MemoryPoolBuilderSetStorage(&builder, engine::heap_new(size, pHeap, static_cast<s32>(kPage)), size);
    engine::BeginPoolRole(role, pMaker);
    gfx.MemoryPoolInitialize(pPool, &builder);
    engine::EndPoolRole();
    return pPool;
}

}  // namespace

void PrimaryQueue::Create(NvnDeviceObject* pDevice, NvnTexturePoolObject* pTexturePool,
                          NvnSamplerPoolObject* pSamplerPool, const PrimaryQueueArg& arg, sead::Heap* pHeap) {
    pPrimaryTexturePool = pTexturePool;
    pPrimarySamplerPool = pSamplerPool;
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    auto getInteger = [&](nn::gfx::DeviceInfo info) {
        s32 value = 0;
        gfx.NvnDeviceGetInteger(pDevice, static_cast<u32>(info), &value);
        return value;
    };

    // the queue
    NvnQueueBuilderObject queueBuilder = {};
    gfx.QueueBuilderSetDefaults(&queueBuilder);
    gfx.QueueBuilderSetFlags(&queueBuilder, nn::gfx::QueueFlags::NoFragmentInterlock | nn::gfx::QueueFlags::Flag3);
    gfx.QueueBuilderSetDevice(&queueBuilder, pDevice);
    constexpr s32 kDeviceDefault = -1;
    auto sizeOr = [&](s32 size, nn::gfx::DeviceInfo info) { return size != kDeviceDefault ? size : getInteger(info); };
    gfx.QueueBuilderSetComputeMemorySize(&queueBuilder, sizeOr(arg.computeMemorySize, nn::gfx::DeviceInfo::QueueComputeMemoryDefaultSize));
    gfx.QueueBuilderSetCommandMemorySize(&queueBuilder, sizeOr(arg.commandMemorySize, nn::gfx::DeviceInfo::QueueCommandMemoryDefaultSize));
    gfx.QueueBuilderSetControlMemorySize(&queueBuilder, sizeOr(arg.controlMemorySize, nn::gfx::DeviceInfo::QueueControlMemoryDefaultSize));
    const s64 queueMemorySize = gfx.QueueBuilderGetQueueMemorySize(&queueBuilder);
    auto* pQueueMemory = static_cast<u8*>(pHeap->TryAlloc(static_cast<usize>(queueMemorySize), static_cast<s32>(kPage)));
    gfx.QueueBuilderSetQueueMemory(&queueBuilder, pQueueMemory, queueMemorySize);
    auto* pNewQueue = AllocStorage<NvnQueueObject>(pHeap, kQueueRoom);
    pQueue = pNewQueue;
    gfx.QueueInitialize(pNewQueue, &queueBuilder);

    // the window's textures
    if (arg.windowWidth > 0.0f && arg.windowHeight > 0.0f) {
        auto* pNewWindow = static_cast<BlitWindow*>(engine::heap_alloc(sizeof(BlitWindow), pHeap, 8));
        pNewWindow->Construct();
        pWindow = pNewWindow;
        pNewWindow->pNativeWindow = arg.pNativeWindow;
        pWindow->SetTextureCount(arg.tripleBuffer);
        pWindow->SetPresentInterval(static_cast<u8>(arg.presentInterval));
        if (arg.pDisplay != nullptr && arg.pLayer != nullptr) {
            pWindow->AddFormat(arg.prefersRgba16f != 0 ? nn::gfx::NvnFormat::Rgba16f : nn::gfx::NvnFormat::Rgb10a2);
        }
        pWindow->width = arg.windowWidth;
        pWindow->height = arg.windowHeight;
        pWindow->InitBuffers(pHeap);
    }

    // the events, their words in a pool of their own
    NvnMemoryPoolObject* pEventWords = MakePool(gfx, pDevice, kHostPoolFlags, kEventWordsSize, pHeap,
                                                   engine::PoolRole::Host, "sead_device_queue_pools events");
    pEventPool = pEventWords;
    for (u32 i = 0; i < RingCount; ++i) {
        NvnEventBuilderObject eventBuilder = {};
        gfx.EventBuilderSetDefaults(&eventBuilder);
        gfx.EventBuilderSetStorage(&eventBuilder, pEventWords, static_cast<s64>(kEventWordSize * i));
        gfx.EventInitialize(&events[i], &eventBuilder);
    }

    ringCount = arg.ringCount;
    if (ringCount == 1) waitIndex = recordIndex;

    // the primary command buffer: the ring's commands, then each frame's counter buffer, in one pool
    if (arg.primaryCommandSize != 0) {
        static const u64 s_CommandPoolSize =
            nn::util::AlignUp(static_cast<u64>((arg.primaryCommandSize + kCounterSize) * ringCount), kPage);
        pImmediateCommands = AllocStorage<NvnCommandBufferObject>(pHeap, kCommandBufferRoom);
        nn::gfx::CommandBuffer cmd(pImmediateCommands);
        cmd.InitializeNative(pDevice);
        pPrimaryCommandPool = MakePool(gfx, pDevice, kHostPoolFlags, s_CommandPoolSize, pHeap, engine::PoolRole::Host,
                                       "sead_device_queue_pools commands");
        const s32 controlAlignment = getInteger(nn::gfx::DeviceInfo::CommandBufferControlAlignment);
        pPrimaryControlMemory = pHeap->TryAlloc(arg.primaryControlSize, controlAlignment);
        cmd.SetMemoryCallback(engine::addresses.pPrimaryMemoryCallback);
        cmd.SetMemoryCallbackData(pImmediateCommands);
        primaryCommandSize = arg.primaryCommandSize;
        primaryControlSize = arg.primaryControlSize;
        for (u32 i = 0; i < ringCount; ++i) {
            const u32 slot = i < RingCount ? i : 0;   // (the game's: past the ring's two, the first's again)
            NvnBufferBuilderObject bufferBuilder = {};
            gfx.BufferBuilderFill(&bufferBuilder, pDevice, pPrimaryCommandPool,
                                  ringCount * arg.primaryCommandSize + kCounterSize * i, kCounterSize);
            pCounterBuffers[slot] = AllocStorage<NvnBufferObject>(pHeap);
            gfx.BufferInitialize(pCounterBuffers[slot], &bufferBuilder);
            pCounterData[slot] = static_cast<u8*>(gfx.BufferMap(pCounterBuffers[slot]));
        }
    }

    // the shader scratch memory: the recommended factor times the argument's, to the alignment, the granularity, a page
    const u32 alignment = static_cast<u32>(getInteger(nn::gfx::DeviceInfo::ShaderScratchMemoryAlignment));
    const u32 granularity = static_cast<u32>(getInteger(nn::gfx::DeviceInfo::ShaderScratchMemoryGranularity));
    const u32 factor = static_cast<u32>(getInteger(nn::gfx::DeviceInfo::ShaderScratchMemoryScaleFactorRecommended));
    // (in a word: each multiple's round-up saturating at the word's largest multiple, then whole pages)
    scratchSize = nn::util::AlignUpSaturated<u32>(
        nn::util::AlignUpToMultipleSaturated<u32>(
            nn::util::AlignUpToMultipleSaturated<u32>(factor * arg.scratchMemoryScale, alignment), granularity),
        kPage);
    pScratchPool = MakePool(gfx, pDevice, kScratchPoolFlags, scratchSize, pHeap, engine::PoolRole::Shared,
                            "sead_device_queue_pools scratch");

    // the ring's fences
    for (u32 i = 0; i < ringCount; ++i) {
        const u32 slot = i < RingCount ? i : 0;   // (the game's, as the counter buffers)
        auto* pFence = AllocStorage<NvnSyncObject>(pHeap);
        pFences[slot] = pFence;
        gfx.NvnSyncInitialize(pFence, pDevice);
    }
    s_pFrameworkName = arg.pName;
}

void ConstructGraphicsDevice(GraphicsDevice* pDevice, const GraphicsDeviceArg& arg) {
    constexpr s32 kSamplerCount = 0x1000;
    GraphicsDevice& device = *pDevice;
    ConstructGraphicsDeviceBase(pDevice);
    device.pVtable = GetVtable(engine::pGraphicsDeviceVtable);
    ResetPrimaryQueue(pDevice);
    device.defaultSamplerId = 0;
    device.pDescriptorPool = nullptr;
    device.nextSamplerId = 0;
    device.nextTextureId = 0;
    device.pNvnDevice = arg.pNvnDevice;
    device.pGfxDevice = nullptr;
    device.textureCount = arg.textureCount;
    device.samplerCount = kSamplerCount;
    nn::os::InitializeMutex(&device.queueMutex, true, 0);
    nn::os::InitializeMutex(&device.texturePoolMutex, true, 0);
    nn::os::InitializeMutex(&device.samplerPoolMutex, true, 0);
    device.delegate.pVtable = GetVtable(engine::pGraphicsDelegateVtable);
    device.delegate.pObject = pDevice;
    device.delegate.pMethod = engine::addresses.pGraphicsDeviceNoOp;
    device.delegate.methodAdjust = 0;
    device.pCallable = &device.delegate;
    device.isRecording = 0;
    device.debugEnabled = arg.debugEnabled;
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    gfx.NvnDeviceSetWindowOriginMode(device.pNvnDevice, nn::gfx::WindowOriginMode::UpperLeft);
    s_GraphicsDepthMode = arg.depthMode;
    gfx.NvnDeviceSetDepthMode(device.pNvnDevice, arg.depthMode != 0 ? nn::gfx::DepthMode::NearIsZero : nn::gfx::DepthMode::NearIsMinusW);
}

GraphicsDevice& GetGraphicsDevice() { return *agl::s_pGraphicsDevice; }
RenderManager& GetRenderManager() { return *s_pRenderManager; }

DrawHolder::DrawHolder() {
    pVtable = GetVtable(engine::pHolderVtable);
    stateKind = 2;
    pGfxDevice = GetGraphicsDevice().pGfxDevice;
    pTargetsOwner = this;
    targetCapacity = MaxTargets;
    ppTargets = targets;
    for (const void*& label : labels) label = engine::pEmptyString;
    rasterBits = Raster_Off;
    flags187 = Flag187_OverlapSet;
    worker = static_cast<u8>(engine::WorkerIndex());
    Detach();
}

DrawHolder::~DrawHolder() {
    pVtable = GetVtable(engine::pHolderVtable);
    if (rasterMode != 0 || rasterBits != Raster_Off) {
        if ((GetRenderManager().flags & RenderManager::Flag_ConservativeRaster) != 0) {
            nn::gfx::CommandBuffer(pCommands).SetConservativeRasterEnable(false);
        }
        rasterMode = 0;
        rasterBits = Raster_Off;
    }
    if ((flags187 & Flag187_Finish) != 0) FinishHolder(this);
    if ((flags187 & Flag187_Submit) != 0) EndComputeList(*this);
    stateKind = 0;
    pVtable = GetVtable(engine::pHolderBaseVtable);
}

void DrawHolder::Detach() {
    pList = pLastList = nullptr;
    pCommands = GetGraphicsDevice().pImmediateCommands;
    listIndex = -1;
}

void DrawHolder::SetList(lyr::CommandList* pNewList) {
    if (pList != nullptr) pList->pHolder = nullptr;
    if (pNewList != nullptr) pNewList->pHolder = this;
    pList = pNewList;
}

lyr::LayerList& RenderManager::GetImmediateList() { return *reinterpret_cast<lyr::LayerList*>(reserved500); }

void RenderManager::BeginImmediate(DrawHolder& holder) {
    holder.SetList(nullptr);
    holder.pCommands = GetGraphicsDevice().pImmediateCommands;
    nn::os::LockMutex(&immediateMutex);
    lyr::LayerList& list = GetImmediateList();
    holder.SetList(&list);
    list.BeginImmediate({.kind = nn::gfx::CommandListKind::Immediate});
    holder.flags187 |= DrawHolder::Flag187_Finish;
}

void BeginImmediateList(DrawHolder& holder) { GetRenderManager().BeginImmediate(holder); }

void RenderManager::InitializePool(NvnMemoryPoolObject* pPool, const NvnMemoryPoolBuilderObject* pBuilder) {
    nn::gfx::GetResourceBackend().MemoryPoolInitialize(pPool, pBuilder);
}

void RenderManager::InitializeBuffer(NvnBufferObject* pBuffer, const NvnBufferBuilderObject* pBuilder, s32 kind) {
    nn::gfx::GetResourceBackend().BufferInitialize(pBuffer, pBuilder);
    nn::os::AtomicRef<s32>(GetObjectCount(kind)).fetch_add(1, nn::os::MemoryOrder_Relaxed);
}

void RenderManager::FinalizeBuffer(NvnBufferObject* pBuffer, s32 kind) {
    nn::gfx::GetResourceBackend().BufferFinalize(pBuffer);
    nn::os::AtomicRef<s32>(GetObjectCount(kind)).fetch_sub(1, nn::os::MemoryOrder_Relaxed);
}

void RenderManager::SetPrimitiveRestart(DrawHolder& holder, u32 restartIndex) const {
    nn::gfx::CommandBuffer(holder.pCommands).SetPrimitiveRestart(restartIndex != 0, restartIndex);
}

void DrawHolder::SetRecordingMode(u8 mode) {
    if (mode <= 2) nn::gfx::CommandBuffer(&nvnCommands).SetRecordingMode(mode);
    recordingMode = mode;
}

void DrawHolder::EndImmediate(u64* pCommandUsed, u64* pControlUsed, bool waits) {
    constexpr u64 kCacheLine = 0x40;

    lyr::CommandList& list = *pList;
    DrawHolder& listHolder = *list.pHolder;
    const u8 saved = listHolder.savedFlags;
    if ((saved & (SavedFlag_Label | SavedFlag_State)) != 0) {
        listHolder.savedFlags = static_cast<u8>(saved & ~SavedFlag_State);
        listHolder.stateFlags = static_cast<u8>((listHolder.stateFlags & ~StateFlag_Saved) | ((saved & SavedFlag_Label) << 1));
    }

    nn::gfx::CommandBuffer cmd(list.pHolder->pCommands);
    list.commandHandle = cmd.EndRecording();
    list.controlUsed = static_cast<u32>(cmd.GetControlMemoryUsed());
    const u64 commandUsed = cmd.GetCommandMemoryUsed();
    list.commandUsed = static_cast<u32>(commandUsed);
    if (commandUsed != 0 || list.controlUsed != 0) {
        list.flags = list.flags | lyr::CommandListFlag::HasCommands;
    } else {
        list.flags = list.flags & ~lyr::CommandListFlag::HasCommands;
    }
    cmd.FinalizeNative();
    RenderManager& rm = GetRenderManager();
    __atomic_fetch_sub(&rm.openCommandBuffers, 1, __ATOMIC_ACQ_REL);
    if (list.pCommandPool != nullptr &&
        NN_UTIL_HAS_ANY(nn::gfx::MemoryPool::GetFlags(list.pCommandPool->GetNvnMemoryPool()),
                       nn::gfx::NvnMemoryPoolFlags::CpuCached)) {
        const u64 first = nn::util::AlignDown(list.commandOffset, kCacheLine);
        const u64 end = nn::util::AlignUp(list.commandOffset + list.commandUsed, kCacheLine);
        nn::gfx::MemoryPool::FlushMappedRange(list.pCommandPool->GetNvnMemoryPool(), static_cast<s64>(first), end - first);
    }

    list.flags = (list.flags & ~lyr::CommandListFlag::Recording) | lyr::CommandListFlag::Ended;
    if (pCommandUsed != nullptr) *pCommandUsed = list.commandUsed;
    if (pControlUsed != nullptr) *pControlUsed = list.controlUsed;
    if (waits) engine::gfx_immediate_wait(&list);
    if ((flags187 & Flag187_Finish) != 0) {
        flags187 &= ~Flag187_Finish;
        rm.maxImmediateCommandUsed = nn::util::Max<u64>(rm.maxImmediateCommandUsed, rm.immediateCommandUsed);
        nn::os::UnlockMutex(&rm.immediateMutex);
    }
}

void RenderManager::SetConservativeRaster(DrawHolder& holder, u32 mode, u32 bits) const {
    if ((flags & Flag_ConservativeRaster) == 0) return;
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    if (mode == 0) {
        cmd.SetConservativeRasterEnable(false);
        return;
    }
    cmd.SetConservativeRasterEnable(true);
    cmd.SetConservativeRasterMode(mode, bits);
}

void GraphicsDevice::LockDrawContext() {
    if (drawLockCallback != engine::GuestCode{}) {
        CallDrawLockCallback(drawLockCallback, true);
        return;
    }
    nn::os::LockMutex(&pDrawLock->mutex);
}

void GraphicsDevice::UnlockDrawContext() {
    if (drawLockCallback != engine::GuestCode{}) {
        CallDrawLockCallback(drawLockCallback, false);
        return;
    }
    nn::os::UnlockMutex(&pDrawLock->mutex);
}

}  // namespace agl
