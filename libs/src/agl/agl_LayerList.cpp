#include "agl/agl_LayerList.h"

#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_GraphicsSettings.h"
#include "agl/agl_SystemInit.h"
#include "agl/agl_TextureTexels.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/os/os_Mutex.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/util/util_BitUtil.h"
#include "nn/os/os_Tick.h"
#include "gsys/gsys_DynamicResolution.h"
#include "sead/sead_Heap.h"

#include <new>

namespace agl {
__attribute__((weak)) extern const unsigned char s_ListMemoryVirtuals[];   // (its GPU memory blocks' class)
}  // namespace agl

namespace agl::lyr {

__attribute__((weak)) extern const unsigned char s_ListRecorderVirtuals[];

namespace {

constexpr s32 kMaxLists = 0x40;

constexpr u32 kCounterTimestamp = 0x10;
constexpr u32 kCounterTimestampEnd = 0;
constexpr usize kVtableHeader = 0x10;   // (a vtable symbol's address to its first function)

u32 NextOf(u32& counter) { return __atomic_fetch_add(&counter, 1u, __ATOMIC_ACQ_REL); }

template <typename T>
T& At(T* pElements, u32 count, u32 index) { return pElements[index < count ? index : 0u]; }

template <typename T>
void SetFlag(T& flags, T flag, bool isSet) { flags = static_cast<T>(isSet ? flags | flag : flags & ~flag); }

void TakeReports(LayerList& list, gsys::GpuTimestampSet* pReports) {
    for (const u64*& pReport : list.pReports) pReport = nullptr;
    if (pReports == nullptr) return;
    gsys::GpuTimestampArray* const arrays[3] = {&pReports->top, &pReports->start, &pReports->end};
    for (s32 i = 0; i < 3; ++i) list.pReports[i] = &arrays[i]->TakeNext().gpuAddress;
}

void BeginCommands(LayerList& list, const ListRecorder::BeginInfo& info) {
    NvnCommandBufferObject* pCmd = list.pHolder->GetCommands();
    list.pHolder->pCommands = pCmd;
    nn::gfx::CommandBuffer cmd(pCmd);
    cmd.InitializeNative();
    __atomic_fetch_add(&GetRenderManager().openCommandBuffers, 1, __ATOMIC_ACQ_REL);
    using Kind = nn::gfx::CommandListKind;
    cmd.BeginRecording({
        .kind = info.pPassKey != nullptr ? Kind::Job : info.isHead ? Kind::Head : info.isCompute ? Kind::Compute : Kind::Layer,
        .pPassKey = info.pPassKey,
    });
}

void SetLabel(CommandList& list) {
    DrawHolder& holder = *list.pHolder;
    holder.labels[0] = list.pName;
    holder.savedFlags |= HolderSavedFlag::State;
    holder.stateFlags |= HolderStateFlag::Saved;
}

/// The holder's saved state flag back into its state
void RestoreState(DrawHolder& holder) {
    const HolderSavedFlag saved = holder.savedFlags;
    if (!NN_UTIL_HAS_ANY(saved, HolderSavedFlag::Label | HolderSavedFlag::State)) return;
    SetFlag(holder.savedFlags, HolderSavedFlag::State, false);
    SetFlag(holder.stateFlags, HolderStateFlag::Saved, NN_UTIL_HAS_ANY(saved, HolderSavedFlag::Label));
}

void EndCommands(CommandList& list) {
    nn::gfx::CommandBuffer cmd(list.pHolder->pCommands);
    list.recorded = cmd.EndRecording();
    list.flags = list.flags | CommandListFlag::HasCommands;
    cmd.FinalizeNative();
    __atomic_fetch_sub(&GetRenderManager().openCommandBuffers, 1, __ATOMIC_ACQ_REL);
}

constexpr s32 kHeapAlignment = 8;

/// count elements, each made as T(), from the heap (null: the thread's); null when it had no room
template <typename T>
T* NewArray(sead::Heap* pHeap, u64 count) {
    auto* pElements = static_cast<T*>(detail::AllocHeapMemory(pHeap, sizeof(T) * count, kHeapAlignment));
    if (pElements == nullptr) return nullptr;
    for (u64 i = 0; i < count; ++i) new (&pElements[i]) T();
    return pElements;
}

/// NewArray's lists ended, the last first, and given back (null: none)
void DeleteLists(LayerList*& pLists, u32 count) {
    if (pLists == nullptr) return;
    for (u32 i = count; i-- > 0;) pLists[i].~LayerList();
    sead::FreeOnHeap(pLists, nullptr);
    pLists = nullptr;
}

}  // namespace

void ListRecorder::Reset(bool turns) {
    if (turns && bankCount != 0) bank = static_cast<u8>((bank + 1) % bankCount);
    if (timestampListCount > 0) {
        for (u32 i = 0; i < lastListCount; ++i) {
            At(pTimestampLists, static_cast<u32>(timestampListCount), i).CopyRecorded(GetList(static_cast<s32>(i)));
        }
    }
    if (turns && bankCount != 0) {
        for (s32 i = 0; i < listsPerFrame; ++i) {
            LayerList& list = GetList(i);
            list.recorded.Reset();
            list.flags = list.flags & ~(CommandListFlag::HasCommands | CommandListFlag::Ended);
        }
    }
    lastListCount = static_cast<u16>(nextList);
    nextList = 0;
}

s32 ListRecorder::Begin(DrawHolder& holder, const BeginInfo& info) {
    const s32 index = static_cast<s32>(NextOf(nextList));
    LayerList& list = GetList(index);

    list.pName = info.pName;
    list.sortKey = info.sortKey;
    list.pLayer = nullptr;
    SetFlag(list.flags, CommandListFlag::Submitted, info.isCompute || info.isSubmitted);
    TakeReports(list, pReports);

    if (holder.pList != nullptr) holder.pList->pHolder = nullptr;
    list.pHolder = &holder;
    holder.pList = holder.pLastList = &list;
    holder.listIndex = -1;
    list.flags = list.flags & ~(CommandListFlag::HasCommands | CommandListFlag::Ended);
    BeginCommands(list, info);
    if (info.setsLabel) SetLabel(list);
    list.flags = list.flags | CommandListFlag::Recording;

    nn::gfx::CommandBuffer cmd(holder.pCommands);
    if (!NN_UTIL_HAS_ANY(options, Option::KeepRecordingMode)) {
        // (the queues 1 to 3: QueueSlotFlag::WithPrimaryQueue)
        const bool isComputeQueue = info.queue >= 1 && info.queue <= 3;
        holder.recordingMode = !info.isCompute ? DrawHolder::RecordingMode_All
                               : isComputeQueue ? DrawHolder::RecordingMode_Compute
                                                : DrawHolder::RecordingMode_2;
    }
    if (!NN_UTIL_HAS_ANY(options, Option::NoReports)) {
        if (list.pReports[0] != nullptr) cmd.ReportCounter(kCounterTimestamp, *list.pReports[0]);
        if (list.pReports[1] != nullptr) cmd.ReportCounter(kCounterTimestampEnd, *list.pReports[1]);
    }
    return index;
}

s32 ListRecorder::Begin(DrawHolder& holder, const sead::SafeString& name, const sead::SafeString&, s32 sortKey, u64 setsLabel,
                        GameListKind kind) {
    const bool isCompute = kind == GameListKind::ComputeQueue || kind == GameListKind::OtherQueue;
    return Begin(holder, {
                             .pName = name.cstr(),
                             .sortKey = sortKey,
                             .setsLabel = setsLabel != 0,
                             .isSubmitted = kind != GameListKind::Called,
                             .isCompute = isCompute,
                             .queue = kind == GameListKind::ComputeQueue ? 1u : kind == GameListKind::OtherQueue ? 4u : 0u,
                         });
}

LayerList& ListRecorder::End(DrawHolder& holder, s32 index) {
    LayerList& list = GetList(index);
    if (!NN_UTIL_HAS_ANY(options, Option::NoReports) && list.pReports[2] != nullptr) {
        nn::gfx::CommandBuffer(holder.pCommands).ReportCounter(kCounterTimestampEnd, *list.pReports[2]);
    }
    list.EndRecordedCommands();

    if (holder.pList != nullptr) holder.pList->pHolder = nullptr;
    holder.Detach();
    return list;
}

u32 CommandList::EndRecordedCommands() {
    RestoreState(*pHolder);
    EndCommands(*this);
    SetFlag(flags, Flag::Recording, false);
    flags = flags | Flag::Ended;
    return 0;
}

void CommandList::BeginImmediate(const nn::gfx::CommandListInfo& info) {
    flags = flags & ~(Flag::HasCommands | Flag::Ended);
    NvnCommandBufferObject* pCmd = pHolder->GetCommands();
    pHolder->pCommands = pCmd;
    nn::gfx::CommandBuffer cmd(pCmd);
    cmd.InitializeNative();
    __atomic_fetch_add(&GetRenderManager().openCommandBuffers, 1, __ATOMIC_ACQ_REL);
    cmd.BeginRecording(info);
    flags = flags | Flag::Recording;
}

OwnControlList::OwnControlList() {
    pVtable = engine::pOwnControlListVtable + kVtableHeader;
    pName = engine::pUntitledName;
}

LayerList::LayerList() {
    pVtable = engine::pLayerListVtable + kVtableHeader;
    pName = engine::pUntitledName;
    ticks[0] = static_cast<u64>(nn::os::GetSystemTick());
    ticks[1] = static_cast<u64>(nn::os::GetSystemTick());
}

void ListRecorder::Construct() {
    pVirtuals = s_ListRecorderVirtuals;
    nn::os::InitializeMutex(&mutex, true, 0);
    for (GPUMemBlockBase& memory : memories) memory.Construct(s_ListMemoryVirtuals, nullptr);
    for (void*& pReserved : pReserved0a8) pReserved = nullptr;
    nextList = 0;
    workerMemoryCount = 0;
    pWorkerMemories = nullptr;
    listCount = 0;
    pLists = nullptr;
    bankCount = 0;
    bank = 0;
    for (u8& byte : reserved0e2) byte = 0;
    lastListCount = 0;
    usesWorkerMemory = 1;
    options = Option::None;
    listsPerFrame = 0;
    reserved0ec[0] = reserved0ec[1] = 0;
    for (usize i = 4; i < sizeof(reserved0ec); ++i) reserved0ec[i] = 0;   // (two bytes before them left as they were)
    pReports = nullptr;
    timestampListCount = 0;
    pTimestampLists = nullptr;
}

void ListRecorder::Delete() {
    // (what only the console's memory for the lists would have needed freed is never there)
    DeleteLists(pLists, listCount);
    DeleteLists(pTimestampLists, static_cast<u32>(timestampListCount));
    if (pReports != nullptr) pReports->Delete();
    memories[1].Destruct();
    memories[0].Destruct();
    nn::os::FinalizeMutex(&mutex);
    engine::heap_delete(this, sizeof(ListRecorder));
}

void ListRecorder::Initialize(const RenderDLBufferArg& arg, sead::Heap* pHeap, sead::Heap* pTimestampHeap) {
    bankCount = static_cast<u8>(arg.copyCount);
    listsPerFrame = static_cast<u16>(arg.listCount);
    if (arg.listCount >= 1) {
        const u32 lists = static_cast<u32>(arg.listCount) * bankCount;
        if (bankCount != 0) {
            if (LayerList* pNew = NewArray<LayerList>(pHeap, lists)) {
                listCount = lists;
                pLists = pNew;
            }
        }
        if (pTimestampHeap != nullptr) {
            const s32 count = arg.listCount;
            if (count >= 1) {
                if (LayerList* pNew = NewArray<LayerList>(pTimestampHeap, static_cast<u32>(count))) {
                    timestampListCount = count;
                    pTimestampLists = pNew;
                }
            }
            auto* pSet = static_cast<gsys::GpuTimestampSet*>(
                detail::AllocHeapMemory(pTimestampHeap, sizeof(gsys::GpuTimestampSet), kHeapAlignment));
            pSet->Construct();
            pReports = pSet;
            pSet->Create(static_cast<s32>(lists), pTimestampHeap);
        }
    }

    // (with a debug heap, the game formats "Icon = DRAW" and the draw filter's text into a string on its stack that it
    // does not use; the filter's text is ended at its buffer's end first)
    if (detail::DrawFilter* pFilter = detail::s_pDrawFilter; pFilter != nullptr && s_pScratchHeap->pDebugHeap != nullptr) {
        pFilter->text.terminate();
        sead::FixedSafeString<0x400> icon;
        icon.format("%s%s", "Icon = DRAW", pFilter->text.cstr());
        icon.terminate();
    }
}

CopyList::CopyList() {
    pVtable = engine::pCopyListVtable + kVtableHeader;
    pName = engine::pUntitledName;
}

void LayerList::CopyRecorded(const LayerList& list) {
    constexpr Flag kCopied = Flag::HasCommands | Flag::Ended | Flag::Submitted;
    flags = (flags & ~kCopied) | (list.flags & kCopied);
    recorded = list.recorded;
    ticks[0] = list.ticks[0];
    ticks[1] = list.ticks[1];
    sortKey = list.sortKey;
    pLayer = list.pLayer;
    for (s32 i = 0; i < 3; ++i) pReports[i] = list.pReports[i];
}

void CallLayerLists(JobHolder& holder, const LayerList* const* ppLists, s32 count) {
    nn::gfx::NativeCommandList* lists[kMaxLists];
    s32 listCount = 0;
    for (s32 i = 0; i < count; ++i) {
        if (!NN_UTIL_HAS_ANY(ppLists[i]->flags, CommandListFlag::HasCommands)) continue;
        if (listCount == kMaxLists) {
            engine::Fatal("agl::lyr::CallLayerLists: more lists than the engine's array holds");
        }
        lists[listCount++] = ppLists[i]->recorded.Get();
    }
    if (listCount <= 0) return;
    NvnCommandBufferObject* pCmd = holder.commandBuffer.GetNativeCommandBuffer();
    // (the engine's other branch writes the call into the command memory itself: an inlined copy of the NVN function, for
    // the console's driver)
    nn::gfx::CommandBuffer(pCmd).CallCommands(listCount, lists);
}

}  // namespace agl::lyr
