#include "agl/agl_LayerList.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_GraphicsSettings.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/os/os_Mutex.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/util/util_BitUtil.h"

namespace agl::lyr {

namespace {

constexpr s32 kMaxLists = 0x40;

/// The word the engine sets in the NVN command buffer before it calls lists (meaning unknown; inlined NVN code)
void MarkCallsLists(NvnCommandBufferObject* pCmd) { pCmd->reserved[0x10] = 1; }

constexpr u32 kMinCommandSize = 0x200;
constexpr u32 kCounterTimestamp = 0x10;
constexpr u32 kCounterTimestampEnd = 0;
constexpr u64 kCacheLine = 0x40;
constexpr u32 kReportSize = 0x28;
constexpr usize kVtableHeader = 0x10;   // (a vtable symbol's address to its first function)

u32 NextOf(u32& counter) { return __atomic_fetch_add(&counter, 1u, __ATOMIC_ACQ_REL); }

template <typename T>
T& At(T* pElements, u32 count, u32 index) { return pElements[index < count ? index : 0u]; }

template <typename T>
void SetFlag(T& flags, T flag, bool isSet) { flags = static_cast<T>(isSet ? flags | flag : flags & ~flag); }

/// The list's part of this frame's bank, from where the last list in it ended
void TakeMemory(LayerList& list, const ListMemory& memory, const ListMemory::CommandBank& commands, s32 commandUsed,
                const ListMemory::ControlBank& control, s32 controlUsed) {
    const bool hasMemory = memory.commandSize != 0;
    list.commandOffset = hasMemory ? commands.offset + static_cast<u64>(static_cast<s64>(commandUsed)) : 0;
    list.poolSerial = hasMemory ? commands.unk08 : 0;
    list.pCommandPool = hasMemory ? commands.pPool : nullptr;
    list.memoryBlock = hasMemory ? commands.unk18 : 0;
    const u32 left = memory.commandSize - static_cast<u32>(commandUsed);
    list.commandSize = list.pCommandPool != nullptr ? nn::util::Min(left, ListMemory::MaxCommandSize) : 0u;
    list.commandUsed = 0;
    SetFlag(list.flags, CommandListFlag::Ended, false);
    SetFlag(list.flags, CommandListFlag::HasCommands, list.controlUsed != 0);
    if (control.pMemory != nullptr && memory.controlSize != static_cast<u32>(controlUsed)) {
        list.flags = list.flags | CommandListFlag::HasControlMemory;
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
    NvnCommandBufferObject* pCmd = list.pHolder->GetCommands();
    list.pHolder->pCommands = pCmd;
    nn::gfx::CommandBuffer cmd(pCmd);
    cmd.InitializeNative(GetGraphicsDevice().pNvnDevice);
    __atomic_fetch_add(&GetRenderManager().openCommandBuffers, 1, __ATOMIC_ACQ_REL);
    cmd.AddControlMemory(list.pControlMemory, list.controlSize);
    cmd.AddCommandMemory(list.pCommandPool->GetNvnMemoryPool(), list.commandOffset, nn::util::Max(list.commandSize, kMinCommandSize));
    MarkCallsLists(pCmd);
    if (info.pJobKey != nullptr) {
        engine::NameJobList(info.pJobKey);
    } else if (info.isHead) {
        engine::NameHeadList();
    } else if (info.isCompute) {
        engine::NameComputeList();
    } else {
        engine::NameLayerList();
    }
    cmd.BeginRecording();
    if ((GetGraphicsSettings().flags & GraphicsSettings::Flag_MemoryCallback) != 0) {
        cmd.SetMemoryCallback(engine::addresses.pLayerListMemoryCallback);
        cmd.SetMemoryCallbackData(&list);
        if (NN_UTIL_HAS_ANY(list.flags, CommandListFlag::NoCommandCallback)) cmd.SetCommandMemoryCallbackEnabled(false);
    }
}

void SetLabel(CommandList& list) {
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

void EndCommands(CommandList& list) {
    nn::gfx::CommandBuffer cmd(list.pHolder->pCommands);
    list.commandHandle = cmd.EndRecording();
    list.controlUsed = static_cast<u32>(cmd.GetControlMemoryUsed());
    const u64 commandUsed = cmd.GetCommandMemoryUsed();
    list.commandUsed = static_cast<u32>(commandUsed);
    SetFlag(list.flags, CommandListFlag::HasCommands, commandUsed != 0 || list.controlUsed != 0);
    cmd.FinalizeNative();
    __atomic_fetch_sub(&GetRenderManager().openCommandBuffers, 1, __ATOMIC_ACQ_REL);
    if (list.pCommandPool == nullptr ||
        !NN_UTIL_HAS_ANY(nn::gfx::MemoryPool::GetFlags(list.pCommandPool->GetNvnMemoryPool()),
                        nn::gfx::NvnMemoryPoolFlags::CpuCached)) return;
    const u64 first = nn::util::AlignDown(list.commandOffset, kCacheLine);
    const u64 end = nn::util::AlignUp(list.commandOffset + list.commandUsed, kCacheLine);
    nn::gfx::MemoryPool::FlushMappedRange(list.pCommandPool->GetNvnMemoryPool(), static_cast<s64>(first), end - first);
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
    const s32 index = static_cast<s32>(NextOf(nextList));
    LayerList& list = GetList(index);

    nn::os::LockMutex(&mutex);
    list.memoryIndex = static_cast<u8>(NN_UTIL_HAS_ANY(flags, Flag::MostFreeMemory) ? FindMostFreeMemory() : holder.worker);
    list.commandBank = commandBank;
    list.controlBank = controlBank;
    ListMemory& memory = At(pMemories, static_cast<u32>(memoryCount), list.memoryIndex);
    ListMemory::CommandBank& commands = At(memory.pCommandBanks, memory.commandBankCount, list.commandBank);
    ListMemory::ControlBank& control = At(memory.pControlBanks, memory.controlBankCount, list.controlBank);
    const s32 commandUsed = commands.used;
    const s32 controlUsed = control.used;
    commands.free = 0;
    control.free = 0;
    nn::os::UnlockMutex(&mutex);

    TakeMemory(list, memory, commands, commandUsed, control, controlUsed);
    list.pName = info.pName;
    list.sortKey = info.sortKey;
    list.pLayer = nullptr;
    SetFlag(list.flags, CommandListFlag::Kind, info.isCompute || info.kind != 0);
    TakeReports(list, pReports);

    if (holder.pList != nullptr) holder.pList->pHolder = nullptr;
    list.pHolder = &holder;
    holder.pList = holder.pLastList = &list;
    holder.listIndex = -1;
    list.commandUsed = 0;
    SetFlag(list.flags, CommandListFlag::Ended, false);
    SetFlag(list.flags, CommandListFlag::HasCommands, list.controlUsed != 0);
    list.controlUsed = 0;
    BeginCommands(list, info);
    if (info.setsLabel) SetLabel(list);
    list.flags = list.flags | CommandListFlag::Recording;

    nn::gfx::CommandBuffer cmd(holder.pCommands);
    if (!NN_UTIL_HAS_ANY(options, Option::KeepRecordingMode)) {
        u32 mode = info.kind == 2 ? 1u : info.kind == 3 ? 2u : 0u;
        if (info.isCompute) mode = info.kind >= 1 && info.kind <= 3 ? 1u : 2u;
        if (mode != 0) {
            nn::gfx::SecondaryInheritanceInfo sec;
            sec.recordingMode = mode;
            cmd.BeginSecondary(sec);
        } else {
            cmd.SetRecordingMode(mode);
        }
        holder.recordingMode = static_cast<u8>(mode);
    }
    if (!NN_UTIL_HAS_ANY(options, Option::NoReports)) {
        if (list.pReports[0] != nullptr) cmd.ReportCounter(kCounterTimestamp, *list.pReports[0]);
        if (list.pReports[1] != nullptr) cmd.ReportCounter(kCounterTimestampEnd, *list.pReports[1]);
    }
    return index;
}

LayerList& ListRecorder::End(DrawHolder& holder, s32 index) {
    LayerList& list = GetList(index);
    if (!NN_UTIL_HAS_ANY(options, Option::NoReports) && list.pReports[2] != nullptr) {
        nn::gfx::CommandBuffer(holder.pCommands).ReportCounter(kCounterTimestampEnd, *list.pReports[2]);
    }
    list.EndRecordedCommands();

    ListMemory& memory = At(pMemories, static_cast<u32>(memoryCount), list.memoryIndex);
    ListMemory::CommandBank& commands = At(memory.pCommandBanks, memory.commandBankCount, list.commandBank);
    ListMemory::ControlBank& control = At(memory.pControlBanks, memory.controlBankCount, list.controlBank);
    nn::os::LockMutex(&mutex);
    commands.used = static_cast<s32>(nn::util::AlignUp(static_cast<u32>(commands.used) + list.commandUsed, 4));
    commands.free = memory.commandSize - static_cast<u32>(commands.used);
    control.used = static_cast<s32>(nn::util::AlignUp(static_cast<u32>(control.used) + list.controlUsed, 8));
    control.free = memory.controlSize - static_cast<u32>(control.used);
    nn::os::UnlockMutex(&mutex);

    if (holder.pList != nullptr) holder.pList->pHolder = nullptr;
    holder.Detach();
    return list;
}

u32 CommandList::EndRecordedCommands() {
    RestoreState(*pHolder);
    EndCommands(*this);
    SetFlag(flags, Flag::Recording, false);
    flags = flags | Flag::Ended;
    return commandUsed;
}

bool CommandList::BeginImmediate(const void* pLabel) {
    const bool hasControl = controlUsed != 0;
    commandUsed = 0;
    controlUsed = 0;
    SetFlag(flags, Flag::Ended, false);
    SetFlag(flags, Flag::HasCommands, hasControl);
    NvnCommandBufferObject* pCmd = pHolder->GetCommands();
    pHolder->pCommands = pCmd;
    nn::gfx::CommandBuffer cmd(pCmd);
    cmd.InitializeNative(GetGraphicsDevice().pNvnDevice);
    __atomic_fetch_add(&GetRenderManager().openCommandBuffers, 1, __ATOMIC_ACQ_REL);
    cmd.AddControlMemory(pControlMemory, controlSize);
    cmd.AddCommandMemory(pCommandPool->GetNvnMemoryPool(), commandOffset, nn::util::Max(commandSize, kMinCommandSize));
    MarkCallsLists(pCmd);
    cmd.BeginRecording();
    if ((GetGraphicsSettings().flags & GraphicsSettings::Flag_MemoryCallback) != 0) {
        cmd.SetMemoryCallback(engine::addresses.pLayerListMemoryCallback);
        cmd.SetMemoryCallbackData(this);
        if (NN_UTIL_HAS_ANY(flags, Flag::NoCommandCallback)) cmd.SetCommandMemoryCallbackEnabled(false);
    }
    if (pLabel != nullptr) SetLabel(*this);
    flags = flags | Flag::Recording;
    return true;
}

bool CommandList::BeginInMemory(const GPUMemAddress& memory, u64 size, bool invalidate) {
    SetMemory(memory, size, invalidate);
    // (a load list's measuring copy, list_kinds.c's kind 5: a vertex list's, or ubo_view_block_templates_init's)
    engine::NameLoadList(engine::LoadListKind::VertexListMeasure);
    return BeginImmediate(nullptr);
}

void CommandList::SetMemory(const GPUMemAddress& memory, u64 size, bool invalidate) {
    detail::MemoryPool* pPool = memory.pPool;
    if (invalidate && pPool != nullptr &&
        NN_UTIL_HAS_ANY(nn::gfx::MemoryPool::GetFlags(pPool->GetNvnMemoryPool()),
                       nn::gfx::NvnMemoryPoolFlags::CpuCached)) {
        const u64 first = nn::util::AlignDown(memory.offset, kCacheLine);
        const u64 end = nn::util::AlignUp(size + memory.offset, kCacheLine);
        nn::gfx::MemoryPool::InvalidateMappedRange(pPool->GetNvnMemoryPool(), static_cast<s64>(first), end - first);
    }
    commandOffset = memory.offset;
    poolSerial = memory.poolSerial;
    pCommandPool = pPool;
    memoryBlock = reinterpret_cast<u64>(memory.pBlock);
    commandSize = pPool != nullptr ? static_cast<u32>(size) : 0u;
}

OwnControlList::OwnControlList() {
    pVtable = engine::pOwnControlListVtable + kVtableHeader;
    pName = engine::pUntitledName;
    pControlMemory = controlMemory;
    controlSize = ControlSize;
}

CopyList::CopyList() {
    pVtable = engine::pCopyListVtable + kVtableHeader;
    pName = engine::pUntitledName;
    pControlMemory = controlMemory;
    controlSize = ControlSize;
}

void CommandList::TakeMemory(const GPUMemAddress& memory, u32 size) {
    commandSize = memory.pPool != nullptr ? size : 0u;
    commandOffset = memory.offset;
    poolSerial = memory.poolSerial;
    pCommandPool = memory.pPool;
    memoryBlock = reinterpret_cast<u64>(memory.pBlock);
    commandUsed = 0;
    const Flag kept = flags & ~(Flag::HasCommands | Flag::Ended);
    flags = kept | (controlSize != 0 ? Flag::HasCommands : Flag::None);
}

void LayerList::CopyRecorded(const LayerList& list) {
    constexpr Flag kCopied = Flag::HasCommands | Flag::Ended | Flag::Kind;
    commandOffset = list.commandOffset;
    poolSerial = list.poolSerial;
    pCommandPool = list.pCommandPool;
    memoryBlock = list.memoryBlock;
    commandSize = list.commandSize;
    commandUsed = list.commandUsed;
    flags = (flags & ~kCopied) | (list.flags & kCopied);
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
        if (!NN_UTIL_HAS_ANY(ppLists[i]->flags, CommandListFlag::HasCommands)) continue;
        if (handleCount == kMaxLists) {
            engine::Fatal("agl::lyr::CallLayerLists: more lists than the engine's array holds");
        }
        handles[handleCount++] = ppLists[i]->commandHandle;
    }
    if (handleCount <= 0) return;
    NvnCommandBufferObject* pCmd = holder.commandBuffer.GetNativeCommandBuffer();
    MarkCallsLists(pCmd);
    // (the engine's other branch writes the call into the command memory itself: an inlined copy of the NVN function, for
    // the console's driver)
    nn::gfx::CommandBuffer(pCmd).CallCommands(handleCount, handles);
}

}  // namespace agl::lyr
