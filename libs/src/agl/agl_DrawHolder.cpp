#include "agl/agl_DrawHolder.h"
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
#include "nn/gfx/gfx_ResourceBackend.h"

namespace agl {

namespace {

constexpr usize kVtableHeader = 0x10;   // (a vtable symbol's address to its first function)

void* GetVtable(void* pSymbol) { return static_cast<u8*>(pSymbol) + kVtableHeader; }

}  // namespace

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
    device.delegate.pMethod = engine::pGraphicsDeviceNoOp;
    device.delegate.methodAdjust = 0;
    device.pCallable = &device.delegate;
    device.isRecording = 0;
    device.unk2a9 = arg.unk11;
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    gfx.NvnDeviceSetWindowOriginMode(device.pNvnDevice, nn::gfx::WindowOriginMode::UpperLeft);
    s_GraphicsDepthMode = arg.depthMode;
    gfx.NvnDeviceSetDepthMode(device.pNvnDevice, arg.depthMode != 0 ? nn::gfx::DepthMode::NearIsZero : nn::gfx::DepthMode::NearIsMinusW);
}

GraphicsDevice& GetGraphicsDevice() { return *static_cast<GraphicsDevice*>(hr_pGraphicsDevice); }
RenderManager& GetRenderManager() { return *static_cast<RenderManager*>(hr_pRenderManager); }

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
    engine::NameImmediateList();
    list.BeginImmediate(nullptr);
    holder.flags187 |= DrawHolder::Flag187_Finish;
}

void RenderManager::InitializePool(void* pPool, const void* pBuilder) {
    nn::gfx::GetResourceBackend().MemoryPoolInitialize(pPool, pBuilder);
}

void RenderManager::InitializeBuffer(void* pBuffer, const void* pBuilder, s32 kind) {
    nn::gfx::GetResourceBackend().BufferInitialize(pBuffer, pBuilder);
    nn::os::AtomicRef<s32>(GetObjectCount(kind)).fetch_add(1, nn::os::MemoryOrder_Relaxed);
}

void RenderManager::FinalizeBuffer(void* pBuffer, s32 kind) {
    nn::gfx::GetResourceBackend().BufferFinalize(pBuffer);
    nn::os::AtomicRef<s32>(GetObjectCount(kind)).fetch_sub(1, nn::os::MemoryOrder_Relaxed);
}

void RenderManager::SetPrimitiveRestart(DrawHolder& holder, u32 restartIndex) const {
    nn::gfx::CommandBuffer(holder.pCommands).SetPrimitiveRestart(restartIndex != 0, restartIndex);
}

void DrawHolder::SetRecordingMode(u8 mode) {
    if (mode <= 2) nn::gfx::CommandBuffer(nvnCommands).SetRecordingMode(mode);
    recordingMode = mode;
}

void DrawHolder::EndImmediate(u64* pCommandUsed, u64* pControlUsed, bool waits) {
    constexpr u32 kPoolCpuCached = 1u << 2;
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
        list.flags |= lyr::CommandList::Flag_HasCommands;
    } else {
        list.flags &= ~lyr::CommandList::Flag_HasCommands;
    }
    cmd.FinalizeNative();
    RenderManager& rm = GetRenderManager();
    __atomic_fetch_sub(&rm.openCommandBuffers, 1, __ATOMIC_ACQ_REL);
    if (list.pCommandPool != nullptr && (nn::gfx::MemoryPool::GetFlags(list.pCommandPool) & kPoolCpuCached) != 0) {
        const u64 first = list.commandOffset & ~(kCacheLine - 1);
        const u64 end = (list.commandOffset + list.commandUsed + kCacheLine - 1) & ~(kCacheLine - 1);
        nn::gfx::MemoryPool::FlushMappedRange(list.pCommandPool, static_cast<s64>(first), end - first);
    }

    list.flags = static_cast<u8>((list.flags & ~lyr::CommandList::Flag_Recording) | lyr::CommandList::Flag_Ended);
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

}  // namespace agl
