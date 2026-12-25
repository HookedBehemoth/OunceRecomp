#include "agl/agl_LayerList.h"
#include "nn/util/util_MinMax.h"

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

namespace agl::lyr {

namespace {

constexpr s32 kMaxLists = 0x40;

/// The word the engine sets in the NVN command buffer before it calls lists (meaning unknown; inlined NVN code)
void MarkCallsLists(NvnCommandBufferObject* pCmd) { pCmd->reserved[0x10] = 1; }

constexpr u32 kMinCommandSize = 0x200;
constexpr u32 kCounterTimestamp = 0x10;
constexpr u32 kCounterTimestampEnd = 0;
constexpr u64 kCacheLine = 0x40;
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
    list.poolSerial = hasMemory ? commands.poolSerial : 0;
    list.pCommandPool = hasMemory ? commands.pPool : nullptr;
    list.memoryBlock = hasMemory ? reinterpret_cast<u64>(commands.pBlock) : 0;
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
    cmd.InitializeNative(GetGraphicsDevice().pNvnDevice);
    __atomic_fetch_add(&GetRenderManager().openCommandBuffers, 1, __ATOMIC_ACQ_REL);
    cmd.AddControlMemory(list.pControlMemory, list.controlSize);
    cmd.AddCommandMemory(list.pCommandPool->GetNvnMemoryPool(), list.commandOffset, nn::util::Max(list.commandSize, kMinCommandSize));
    MarkCallsLists(pCmd);
    using Kind = nn::gfx::CommandListKind;
    cmd.BeginRecording({
        .kind = info.pPassKey != nullptr ? Kind::Job : info.isHead ? Kind::Head : info.isCompute ? Kind::Compute : Kind::Layer,
        .pPassKey = info.pPassKey,
    });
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
    list.recorded = cmd.EndRecording();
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

/// The command memory's copies (of a quarter of it each), alignment and kind ("agl::lyr::RenderDLBuffer")
constexpr s64 kCommandCopies = 4;
constexpr u32 kCommandAlignment = 4;
constexpr u32 kCommandKind = 1;
constexpr s32 kHeapAlignment = 8;

/// count elements, each made as T(), from the heap (null: the thread's); null when it had no room
template <typename T>
T* NewArray(sead::Heap* pHeap, u64 count) {
    auto* pElements = static_cast<T*>(detail::AllocHeapMemory(pHeap, sizeof(T) * count, kHeapAlignment));
    if (pElements == nullptr) return nullptr;
    for (u64 i = 0; i < count; ++i) new (&pElements[i]) T();
    return pElements;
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

void ListRecorder::Reset(bool turns) {
    commandUsed = 0;
    controlUsed = 0;
    for (s32 i = 0; i < memoryCount; ++i) {
        const ListMemory& memory = pMemories[i];
        if (memory.commandBankCount == 0) continue;
        const u64 bankCommandUsed = static_cast<u64>(static_cast<s64>(At(memory.pCommandBanks, memory.commandBankCount, commandBank).used));
        const u64 bankControlUsed = static_cast<u64>(static_cast<s64>(At(memory.pControlBanks, memory.controlBankCount, controlBank).used));
        commandUsed += bankCommandUsed;
        controlUsed += bankControlUsed;
        mostBankCommandUsed = nn::util::Max(mostBankCommandUsed, bankCommandUsed);
        mostBankControlUsed = nn::util::Max(mostBankControlUsed, bankControlUsed);
    }
    mostCommandUsed = nn::util::Max(mostCommandUsed, commandUsed);
    mostControlUsed = nn::util::Max(mostControlUsed, controlUsed);

    if (turns && commandBankCount != 0) {
        lastCommandBank = commandBank;
        commandBank = static_cast<u8>((commandBank + 1) % commandBankCount);
        lastControlBank = controlBank;
        controlBank = controlBankCount != 0 ? static_cast<u8>((controlBank + 1) % controlBankCount) : static_cast<u8>(controlBank + 1);
    }

    mostLists = static_cast<u16>(nn::util::Max<u32>(mostLists, nextList));
    if (timestampListCount > 0) {
        for (u32 i = 0; i < lastListCount; ++i) {
            At(pTimestampLists, static_cast<u32>(timestampListCount), i).CopyRecorded(GetList(static_cast<s32>(i)));
        }
    }
    if (turns && commandBankCount != 0) {
        for (s32 i = 0; i < listsPerFrame; ++i) GetList(i).recorded.Reset();
    }
    lastListCount = static_cast<u16>(nextList);
    nextList = 0;
    for (s32 i = 0; i < memoryCount; ++i) {
        ListMemory& memory = pMemories[i];
        if (memory.commandBankCount == 0) continue;
        ListMemory::CommandBank& commands = At(memory.pCommandBanks, memory.commandBankCount, commandBank);
        ListMemory::ControlBank& control = At(memory.pControlBanks, memory.controlBankCount, controlBank);
        control.used = 0;
        commands.used = 0;
        commands.free = memory.commandSize;
        control.free = memory.controlSize;
    }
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

bool CommandList::BeginImmediate(const nn::gfx::CommandListInfo& info) {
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
    cmd.BeginRecording(info);
    if ((GetGraphicsSettings().flags & GraphicsSettings::Flag_MemoryCallback) != 0) {
        cmd.SetMemoryCallback(engine::addresses.pLayerListMemoryCallback);
        cmd.SetMemoryCallbackData(this);
        if (NN_UTIL_HAS_ANY(flags, Flag::NoCommandCallback)) cmd.SetCommandMemoryCallbackEnabled(false);
    }
    flags = flags | Flag::Recording;
    return true;
}

bool CommandList::BeginInMemory(const GPUMemAddress& memory, u64 size, bool invalidate) {
    SetMemory(memory, size, invalidate);
    return BeginImmediate({.loadKind = nn::gfx::LoadListKind::VertexListMeasure});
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

LayerList::LayerList() {
    pVtable = engine::pLayerListVtable + kVtableHeader;
    pName = engine::pUntitledName;
    ticks[0] = static_cast<u64>(nn::os::GetSystemTick());
    ticks[1] = static_cast<u64>(nn::os::GetSystemTick());
}

void ListRecorder::Initialize(const RenderDLBufferArg& arg, sead::Heap* pHeap, sead::Heap* pTimestampHeap) {
    // the memories (sead's Buffer: zeroed, from the heap or the thread's)
    const s32 entryCount = static_cast<s32>(arg.entryCount);
    if (entryCount >= 1) {
        sead::Heap* pFrom = pHeap != nullptr ? pHeap : sead::GetCurrentHeap();
        if (void* pPlace = pFrom->TryAlloc(sizeof(ListMemory) * static_cast<u32>(entryCount), kHeapAlignment)) {
            auto* pNew = static_cast<ListMemory*>(pPlace);
            for (s32 i = 0; i < entryCount; ++i) new (&pNew[i]) ListMemory();
            memoryCount = entryCount;
            pMemories = pNew;
        }
    }
    commandBankCount = static_cast<u8>(arg.copyCount);
    controlBankCount = static_cast<u8>(arg.copyCount);
    commandSize = nn::util::AlignUp(static_cast<u64>(arg.commandSize), 4);
    controlSize = nn::util::AlignUp(static_cast<u64>(arg.controlSize), 8);
    const u64 memories = static_cast<u64>(static_cast<s64>(memoryCount));
    commandMemorySize = commandSize * commandBankCount * memories;
    controlMemorySize = controlSize * controlBankCount * memories;

    // each memory's banks
    for (s32 i = 0; i < memoryCount; ++i) {
        ListMemory& memory = pMemories[i];
        if (commandBankCount != 0) {
            if (auto* pBanks = NewArray<ListMemory::CommandBank>(pHeap, commandBankCount)) {
                memory.commandBankCount = commandBankCount;
                memory.pCommandBanks = pBanks;
            }
        }
        if (controlBankCount != 0) {
            if (auto* pBanks = NewArray<ListMemory::ControlBank>(pHeap, controlBankCount)) {
                memory.controlBankCount = controlBankCount;
                memory.pControlBanks = pBanks;
            }
        }
    }

    if (commandMemorySize != 0) {
        GPUMemBlockDesc desc;
        desc.size = commandMemorySize / kCommandCopies;
        desc.pHeap = pHeap;
        desc.alignment = kCommandAlignment;
        desc.kind = kCommandKind;
        desc.pName = "agl::lyr::RenderDLBuffer";
        commandBlocks[0].Allocate(desc, kCommandCopies);
        commandBlocks[0].SetKind(kCommandKind);
        if (controlMemorySize != 0) pControlMemory[0] = static_cast<u8*>(detail::AllocHeapMemory(pHeap, controlMemorySize, kHeapAlignment));

        // the banks placed: the command banks in the blocks in turn, the control banks after each other (in the second
        // memory once the first's would be past its end)
        u64 commandOffsets[2] = {};
        u32 block = 0;
        u8* pControl = pControlMemory[0];
        u64 controlOffset = 0;
        for (s32 i = 0; i < memoryCount; ++i) {
            ListMemory& memory = pMemories[i];
            memory.commandSize = static_cast<u32>(commandSize);
            for (u32 k = 0; k < memory.commandBankCount; ++k) {
                ListMemory::CommandBank& bank = memory.pCommandBanks[k];
                const GPUMemBlockBase& commands = commandBlocks[block];
                // (the offset's quarter taken as an s32, as the game takes it)
                const u64 offset = static_cast<u64>(static_cast<s64>(static_cast<s32>(static_cast<u32>(commandOffsets[block] >> 2)))) * 4;
                detail::MemoryPool* pPool = commands.GetMemoryPool();
                bank.offset = pPool != nullptr ? commands.GetMemoryPoolOffset() + offset : offset;
                bank.poolSerial = pPool != nullptr ? pPool->GetSerial() : 0;
                bank.pPool = pPool;
                bank.pBlock = &commands;
                commandOffsets[block] += memory.commandSize;
                bank.free = memory.commandSize;
                block = block == 0 && commandBlocks[1].GetSize() > 3 ? 1u : 0u;
            }
            memory.controlSize = static_cast<u32>(controlSize);
            const u32 span = memory.controlSize * controlBankCount;
            if (pControl == pControlMemory[0] && controlMemorySize < span + controlOffset) {
                controlOffset = 0;
                pControl = pControlMemory[1];
            }
            for (u32 k = 0; k < memory.controlBankCount; ++k) {
                ListMemory::ControlBank& bank = memory.pControlBanks[k];
                bank.pMemory = pControl + controlOffset + k * memory.controlSize;
                bank.free = memory.controlSize;
            }
            controlOffset += span;
        }
    }

    // the lists
    listsPerFrame = static_cast<u16>(arg.listCount);
    if (arg.listCount >= 1) {
        const u32 lists = static_cast<u32>(arg.listCount) * commandBankCount;
        if (commandBankCount != 0) {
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
    recorded = list.recorded;
    ticks[0] = list.ticks[0];
    ticks[1] = list.ticks[1];
    sortKey = list.sortKey;
    memoryIndex = list.memoryIndex;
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
    MarkCallsLists(pCmd);
    // (the engine's other branch writes the call into the command memory itself: an inlined copy of the NVN function, for
    // the console's driver)
    nn::gfx::CommandBuffer(pCmd).CallCommands(listCount, lists);
}

}  // namespace agl::lyr
