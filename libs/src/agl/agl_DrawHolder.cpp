#include "agl/agl_DrawHolder.h"

#include <new>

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

// The room sead takes from the heap for a command buffer (larger than NVN's)
constexpr u64 kCommandBufferRoom = 0xc0;

// The primary queue's pools: the counter buffers, which the host reads; the scratch memory, the GPU's
constexpr nn::gfx::NvnMemoryPoolFlags kHostPoolFlags =
    nn::gfx::NvnMemoryPoolFlags::CpuUncached | nn::gfx::NvnMemoryPoolFlags::GpuUncached;
constexpr nn::gfx::NvnMemoryPoolFlags kScratchPoolFlags =
    nn::gfx::NvnMemoryPoolFlags::CpuNoAccess | nn::gfx::NvnMemoryPoolFlags::GpuCached;
constexpr u64 kPage = 0x1000;
constexpr u32 kCounterSize = 0x20;   // a frame's counter buffer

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

    pQueue = new (engine::heap_alloc(sizeof(nn::gfx::Queue), pHeap, 8)) nn::gfx::Queue();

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

    for (nn::gfx::Event& event : events) event = nn::gfx::Event();

    ringCount = arg.ringCount;
    if (ringCount == 1) waitIndex = recordIndex;

    // the primary command buffer, and each frame's counter buffer in a pool
    pImmediateCommands = AllocStorage<NvnCommandBufferObject>(pHeap, kCommandBufferRoom);
    nn::gfx::CommandBuffer(pImmediateCommands).InitializeNative();
    pCounterPool = MakePool(gfx, pDevice, kHostPoolFlags, nn::util::AlignUp<u64>(kCounterSize * ringCount, kPage), pHeap,
                            engine::PoolRole::Host, "sead_device_queue_pools counters");
    for (u32 i = 0; i < ringCount; ++i) {
        const u32 slot = i < RingCount ? i : 0;   // (the game's: past the ring's two, the first's again)
        NvnBufferBuilderObject bufferBuilder = {};
        gfx.BufferBuilderFill(&bufferBuilder, pDevice, pCounterPool, kCounterSize * i, kCounterSize);
        pCounterBuffers[slot] = AllocStorage<NvnBufferObject>(pHeap);
        gfx.BufferInitialize(pCounterBuffers[slot], &bufferBuilder);
        pCounterData[slot] = static_cast<u8*>(gfx.BufferMap(pCounterBuffers[slot]));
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
        pFences[slot] = new (engine::heap_alloc(sizeof(nn::gfx::Sync), pHeap, 8)) nn::gfx::Sync();
    }
    s_pFrameworkName = arg.pName;
}

namespace {

/// The primary queue's fields as its constructor leaves them (gfx_primary_queue_reset): no objects, a ring of one that waits
/// for nothing (the counter buffers and their data left as they were)
void ClearPrimaryQueue(PrimaryQueue& queue) {
    queue.pCounterPool = nullptr;
    for (u8& byte : queue.reserved038) byte = 0;
    queue.pImmediateCommands = nullptr;
    for (u8& byte : queue.reserved048) byte = 0;
    ::new (&queue.lastCommands) nn::gfx::CommandListRef();
    queue.pQueue = nullptr;
    queue.pPrimaryTexturePool = nullptr;
    queue.pPrimarySamplerPool = nullptr;
    queue.pWindow = nullptr;
    queue.pScratchPool = nullptr;
    queue.scratchSize = 0;
    for (nn::gfx::Sync*& pFence : queue.pFences) pFence = nullptr;
    for (u8& byte : queue.reserved0c8) byte = 0;
    queue.submitPreviousGate = 0;
    queue.reserved0d1[0] = queue.reserved0d1[1] = queue.reserved0d1[2] = 0;
    for (u8& byte : queue.reserved0d8) byte = 0;
    for (nn::gfx::Event& event : queue.events) ::new (&event) nn::gfx::Event();
    for (u8& byte : queue.reserved100) byte = 0;
    queue.ringCount = 1;
    queue.recordIndex = 0;
    queue.waitIndex = ~0u;
}

}  // namespace

void ConstructGraphicsDevice(GraphicsDevice* pDevice, const GraphicsDeviceArg& arg) {
    constexpr s32 kSamplerCount = 0x1000;
    GraphicsDevice& device = *pDevice;
    // (gfx_device_base_construct: sead's disposer in the heap that holds the device)
    sead::ConstructDisposer(reinterpret_cast<sead::IDisposer*>(static_cast<GraphicsDeviceHead*>(pDevice)), nullptr, 0);
    device.drawLockCallback = {};
    device.pDrawLock = nullptr;
    device.pVtable = GetVtable(engine::pGraphicsDeviceVtable);
    ClearPrimaryQueue(device);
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

void SetupGraphicsDevice(GraphicsDevice* pDevice, sead::Heap* pHeap) {
    auto* const pLock = static_cast<DrawContextLock*>(engine::heap_alloc(sizeof(DrawContextLock), pHeap, 8));
    pLock->reserved00 = 0;
    nn::os::InitializeMutex(&pLock->mutex, true, 0);
    pDevice->pDrawLock = pLock;
    // (the device's virtual function +0x10 is called here with the heap: it does nothing)
    nn::os::LockMutex(&pDevice->pDrawLock->mutex);
    pDevice->CreateDescriptorPools(pHeap);
    nn::os::UnlockMutex(&pDevice->pDrawLock->mutex);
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
    flags = HolderFlag::OverlapSet;
    worker = static_cast<u8>(engine::WorkerIndex());
    Detach();
}

DrawHolder::~DrawHolder() {
    pVtable = GetVtable(engine::pHolderVtable);
    if (rasterMode != 0 || rasterBits != Raster_Off) {
        if (NN_UTIL_HAS_ANY(GetRenderManager().flags, ManagerFlag::ConservativeRaster)) {
            nn::gfx::CommandBuffer(pCommands).SetConservativeRasterEnable(false);
        }
        rasterMode = 0;
        rasterBits = Raster_Off;
    }
    if (NN_UTIL_HAS_ANY(flags, HolderFlag::Finish)) FinishHolder(this);
    if (NN_UTIL_HAS_ANY(flags, HolderFlag::Submit)) EndComputeList(*this);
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
    nn::os::LockMutex(&immediateMutex);
    holder.pCommands = GetGraphicsDevice().pImmediateCommands;
    lyr::LayerList& list = GetImmediateList();
    holder.SetList(&list);
    list.BeginImmediate({.kind = nn::gfx::CommandListKind::Immediate});
    holder.flags |= HolderFlag::Finish;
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

void DrawHolder::EndImmediate(u64*, u64*, bool) {
    lyr::CommandList& list = *pList;
    DrawHolder& listHolder = *list.pHolder;
    const HolderSavedFlag saved = listHolder.savedFlags;
    if (NN_UTIL_HAS_ANY(saved, HolderSavedFlag::Label | HolderSavedFlag::State)) {
        listHolder.savedFlags = saved & ~HolderSavedFlag::State;
        listHolder.stateFlags = nn::util::WithFlags(listHolder.stateFlags, HolderStateFlag::Saved, NN_UTIL_HAS_ANY(saved, HolderSavedFlag::Label));
    }

    const nn::gfx::CommandBuffer cmd(list.pHolder->pCommands);
    list.recorded = cmd.EndRecording();
    list.flags = list.flags | lyr::CommandListFlag::HasCommands;
    cmd.FinalizeNative();
    RenderManager& rm = GetRenderManager();
    __atomic_fetch_sub(&rm.openCommandBuffers, 1, __ATOMIC_ACQ_REL);
    list.flags = (list.flags & ~lyr::CommandListFlag::Recording) | lyr::CommandListFlag::Ended;
    if (NN_UTIL_HAS_ANY(flags, HolderFlag::Finish)) {
        flags &= ~HolderFlag::Finish;
        nn::os::UnlockMutex(&rm.immediateMutex);
    }
}

void RenderManager::SetConservativeRaster(DrawHolder& holder, u32 mode, u32 bits) const {
    if (!NN_UTIL_HAS_ANY(flags, ManagerFlag::ConservativeRaster)) return;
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
