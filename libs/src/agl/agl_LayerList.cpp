#include "agl/agl_LayerList.h"

#include <algorithm>

#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"

namespace agl::lyr {

namespace {

constexpr s32 kMaxLists = 0x40;

/// The word the engine sets in the NVN command buffer before it calls lists (meaning unknown; inlined NVN code)
void MarkCallsLists(void* pCmd) { static_cast<u8*>(pCmd)[0x10] = 1; }

constexpr u32 kMinCommandSize = 0x200;
constexpr u32 kCounterTimestamp = 0x10;
constexpr u32 kCounterTimestampEnd = 0;
constexpr u32 kPoolCpuCached = 1u << 2;
constexpr u64 kCacheLine = 0x40;
constexpr u32 kReportSize = 0x28;

struct RecordOptions {
    static constexpr u8 Flag_MemoryCallback = 1u << 5;

    u8 reserved0[8] = {};
    u8 flags = 0;   // +0x8
};

u32 NextOf(u32& counter) { return __atomic_fetch_add(&counter, 1u, __ATOMIC_ACQ_REL); }

template <typename T>
T& At(T* pElements, u32 count, u32 index) { return pElements[index < count ? index : 0u]; }

void SetFlag(u8& flags, u8 flag, bool isSet) { flags = static_cast<u8>(isSet ? flags | flag : flags & ~flag); }

/// The list's part of this frame's bank, from where the last list in it ended
void TakeMemory(LayerList& list, const ListMemory& memory, const ListMemory::CommandBank& commands, s32 commandUsed,
                const ListMemory::ControlBank& control, s32 controlUsed) {
    const bool hasMemory = memory.commandSize != 0;
    list.commandOffset = hasMemory ? commands.offset + static_cast<u64>(static_cast<s64>(commandUsed)) : 0;
    list.unk10 = hasMemory ? commands.unk08 : 0;
    list.pCommandPool = hasMemory ? commands.pPool : nullptr;
    list.unk20 = hasMemory ? commands.unk18 : 0;
    const u32 left = memory.commandSize - static_cast<u32>(commandUsed);
    list.commandSize = list.pCommandPool != nullptr ? std::min(left, ListMemory::MaxCommandSize) : 0u;
    list.commandUsed = 0;
    SetFlag(list.flags, LayerList::Flag_Ended, false);
    SetFlag(list.flags, LayerList::Flag_HasCommands, list.controlUsed != 0);
    if (control.pMemory != nullptr && memory.controlSize != static_cast<u32>(controlUsed)) {
        list.flags |= LayerList::Flag_HasControlMemory;
        list.pControlMemory = control.pMemory + controlUsed;
        list.controlSize = memory.controlSize - static_cast<u32>(controlUsed);
        list.controlUsed = 0;
    }
}

void TakeReports(LayerList& list, ListReports* pReports) {
    for (s32 i = 0; i < 3; ++i) {
        list.pReports[i] = nullptr;
        if (pReports == nullptr) continue;
        ListReports::Ring& ring = pReports->rings[i];
        list.pReports[i] = reinterpret_cast<const u64*>(ring.pReports + (NextOf(ring.next) % ring.count) * kReportSize);
    }
}

void BeginCommands(LayerList& list, const ListRecorder::BeginInfo& info) {
    const nvn::Procs& nvn = nvn::GetProcs();
    void* pCmd = list.pHolder->GetCommands();
    list.pHolder->pCommands = pCmd;
    nvn.CommandBufferInitialize(pCmd, GetGraphicsDevice().pNvnDevice);
    __atomic_fetch_add(&GetRenderManager().openCommandBuffers, 1, __ATOMIC_ACQ_REL);
    nvn.CommandBufferAddControlMemory(pCmd, list.pControlMemory, list.controlSize);
    nvn.CommandBufferAddCommandMemory(pCmd, list.pCommandPool, list.commandOffset, std::max(list.commandSize, kMinCommandSize));
    MarkCallsLists(pCmd);
    if (info.pJobKey != nullptr) {
        engine::GetCalls().name_job_list(info.pJobKey);
    } else if (info.isCompute) {
        engine::GetCalls().name_compute_list();
    } else {
        engine::GetCalls().name_layer_list();
    }
    nvn.CommandBufferBeginRecording(pCmd);
    const engine::Addresses& addresses = engine::GetAddresses();
    const auto& options = **static_cast<const RecordOptions* const*>(addresses.pRecordOptions);
    if ((options.flags & RecordOptions::Flag_MemoryCallback) != 0) {
        nvn.CommandBufferSetMemoryCallback(pCmd, addresses.pMemoryCallback);
        nvn.CommandBufferSetMemoryCallbackData(pCmd, &list);
        if ((list.flags & LayerList::Flag_NoCommandCallback) != 0) nvn.CommandBufferSetCommandMemoryCallbackEnabled(pCmd, 0);
    }
}

void SetLabel(LayerList& list) {
    DrawHolder& holder = *list.pHolder;
    holder.labels[0] = list.pName;
    holder.savedFlags |= DrawHolder::SavedFlag_State;
    holder.stateFlags |= DrawHolder::StateFlag_Saved;
}

/// The holder's saved state flag back into its state
void RestoreState(DrawHolder& holder) {
    const u8 saved = holder.savedFlags;
    if ((saved & (DrawHolder::SavedFlag_Label | DrawHolder::SavedFlag_State)) == 0) return;
    SetFlag(holder.savedFlags, DrawHolder::SavedFlag_State, false);
    SetFlag(holder.stateFlags, DrawHolder::StateFlag_Saved, (saved & DrawHolder::SavedFlag_Label) != 0);
}

void EndCommands(LayerList& list) {
    const nvn::Procs& nvn = nvn::GetProcs();
    void* pCmd = list.pHolder->pCommands;
    list.commandHandle = nvn.CommandBufferEndRecording(pCmd);
    list.controlUsed = static_cast<u32>(nvn.CommandBufferGetControlMemoryUsed(pCmd));
    const u64 commandUsed = nvn.CommandBufferGetCommandMemoryUsed(pCmd);
    list.commandUsed = static_cast<u32>(commandUsed);
    SetFlag(list.flags, LayerList::Flag_HasCommands, commandUsed != 0 || list.controlUsed != 0);
    nvn.CommandBufferFinalize(pCmd);
    __atomic_fetch_sub(&GetRenderManager().openCommandBuffers, 1, __ATOMIC_ACQ_REL);
    if (list.pCommandPool == nullptr || (nvn.MemoryPoolGetFlags(list.pCommandPool) & kPoolCpuCached) == 0) return;
    const u64 first = list.commandOffset & ~(kCacheLine - 1);
    const u64 end = (list.commandOffset + list.commandUsed + kCacheLine - 1) & ~(kCacheLine - 1);
    nvn.MemoryPoolFlushMappedRange(list.pCommandPool, static_cast<s64>(first), end - first);
}

}  // namespace

u32 ListRecorder::FindMostFreeMemory() const {
    u8 best = 0xff;
    u32 mostFree = 0;
    for (s32 i = 0; i < memoryCount; ++i) {
        const u32 free = At(pMemories[i].pCommandBanks, pMemories[i].commandBankCount, commandBank).free;
        if (mostFree >= free) continue;
        best = static_cast<u8>(i);
        mostFree = free;
    }
    return best;
}

s32 ListRecorder::Begin(DrawHolder& holder, const BeginInfo& info) {
    const nvn::Procs& nvn = nvn::GetProcs();
    const engine::Calls& calls = engine::GetCalls();
    const s32 index = static_cast<s32>(NextOf(nextList));
    LayerList& list = GetList(index);

    calls.lock_mutex(&mutex);
    list.memoryIndex = static_cast<u8>((flags & Flag_MostFreeMemory) != 0 ? FindMostFreeMemory() : holder.worker);
    list.commandBank = commandBank;
    list.controlBank = controlBank;
    ListMemory& memory = At(pMemories, static_cast<u32>(memoryCount), list.memoryIndex);
    ListMemory::CommandBank& commands = At(memory.pCommandBanks, memory.commandBankCount, list.commandBank);
    ListMemory::ControlBank& control = At(memory.pControlBanks, memory.controlBankCount, list.controlBank);
    const s32 commandUsed = commands.used;
    const s32 controlUsed = control.used;
    commands.free = 0;
    control.free = 0;
    calls.unlock_mutex(&mutex);

    TakeMemory(list, memory, commands, commandUsed, control, controlUsed);
    list.pName = info.pName;
    list.sortKey = info.sortKey;
    list.pLayer = nullptr;
    SetFlag(list.flags, LayerList::Flag_Kind, info.isCompute || info.kind != 0);
    TakeReports(list, pReports);

    if (holder.pList != nullptr) holder.pList->pHolder = nullptr;
    list.pHolder = &holder;
    holder.pList = holder.pLastList = &list;
    holder.listIndex = -1;
    list.commandUsed = 0;
    SetFlag(list.flags, LayerList::Flag_Ended, false);
    SetFlag(list.flags, LayerList::Flag_HasCommands, list.controlUsed != 0);
    list.controlUsed = 0;
    BeginCommands(list, info);
    if (info.setsLabel) SetLabel(list);
    list.flags |= LayerList::Flag_Recording;

    if ((options & Option_KeepRecordingMode) == 0) {
        u32 mode = info.kind == 2 ? 1u : info.kind == 3 ? 2u : 0u;
        if (info.isCompute) mode = info.kind >= 1 && info.kind <= 3 ? 1u : 2u;
        nvn.CommandBufferSetRecordingMode(holder.GetCommands(), mode);
        holder.recordingMode = static_cast<u8>(mode);
    }
    if ((options & Option_NoReports) == 0) {
        if (list.pReports[0] != nullptr) nvn.CommandBufferReportCounter(holder.pCommands, kCounterTimestamp, *list.pReports[0]);
        if (list.pReports[1] != nullptr) nvn.CommandBufferReportCounter(holder.pCommands, kCounterTimestampEnd, *list.pReports[1]);
    }
    return index;
}

LayerList& ListRecorder::End(DrawHolder& holder, s32 index) {
    const engine::Calls& calls = engine::GetCalls();
    LayerList& list = GetList(index);
    if ((options & Option_NoReports) == 0 && list.pReports[2] != nullptr) {
        nvn::GetProcs().CommandBufferReportCounter(holder.pCommands, kCounterTimestampEnd, *list.pReports[2]);
    }
    RestoreState(*list.pHolder);
    EndCommands(list);
    SetFlag(list.flags, LayerList::Flag_Recording, false);
    list.flags |= LayerList::Flag_Ended;

    ListMemory& memory = At(pMemories, static_cast<u32>(memoryCount), list.memoryIndex);
    ListMemory::CommandBank& commands = At(memory.pCommandBanks, memory.commandBankCount, list.commandBank);
    ListMemory::ControlBank& control = At(memory.pControlBanks, memory.controlBankCount, list.controlBank);
    calls.lock_mutex(&mutex);
    commands.used = static_cast<s32>((static_cast<u32>(commands.used) + list.commandUsed + 3u) & ~3u);
    commands.free = memory.commandSize - static_cast<u32>(commands.used);
    control.used = static_cast<s32>((static_cast<u32>(control.used) + list.controlUsed + 7u) & ~7u);
    control.free = memory.controlSize - static_cast<u32>(control.used);
    calls.unlock_mutex(&mutex);

    if (holder.pList != nullptr) holder.pList->pHolder = nullptr;
    holder.Detach();
    return list;
}

void LayerList::CopyRecorded(const LayerList& list) {
    constexpr u8 kCopied = Flag_HasCommands | Flag_Ended | Flag_Kind;
    commandOffset = list.commandOffset;
    unk10 = list.unk10;
    pCommandPool = list.pCommandPool;
    unk20 = list.unk20;
    commandSize = list.commandSize;
    commandUsed = list.commandUsed;
    flags = static_cast<u8>((flags & ~kCopied) | (list.flags & kCopied));
    commandHandle = list.commandHandle;
    unk70[0] = list.unk70[0];
    unk70[1] = list.unk70[1];
    sortKey = list.sortKey;
    memoryIndex = list.memoryIndex;
    pLayer = list.pLayer;
    for (s32 i = 0; i < 3; ++i) pReports[i] = list.pReports[i];
}

void CallLayerLists(JobHolder& holder, const LayerList* const* ppLists, s32 count) {
    u64 handles[kMaxLists];
    s32 handleCount = 0;
    for (s32 i = 0; i < count; ++i) {
        if ((ppLists[i]->flags & LayerList::Flag_HasCommands) == 0) continue;
        if (handleCount == kMaxLists) {
            engine::GetCalls().fatal("agl::lyr::CallLayerLists: more lists than the engine's array holds");
        }
        handles[handleCount++] = ppLists[i]->commandHandle;
    }
    if (handleCount <= 0) return;
    void* pCmd = holder.commandBuffer.GetNativeCommandBuffer();
    MarkCallsLists(pCmd);
    // (the engine's other branch writes the call into the command memory itself: an inlined copy of the NVN function, for
    // the console's driver)
    nvn::GetProcs().CommandBufferCallCommands(pCmd, handleCount, handles);
}

}  // namespace agl::lyr
