#include "guest/guest_SupervisorCalls.h"

#include <algorithm>
#include <atomic>
#include <cstring>

#include "guest/guest_Clock.h"
#include "guest/guest_Memory.h"
#include "guest/guest_Stops.h"
#include "guest/guest_Trace.h"
#include "guest_Image.h"
#include "host/host_Log.h"
#include "host/host_Process.h"

namespace guest::svc {

namespace {

using Hex = unsigned long long;

constexpr uint64_t kPageSize = 0x1000;

/// The kernel's names of what a page holds and allows (svc::MemoryState, svc::MemoryPermission)
enum class MemoryState : uint32_t { Free = 0, Code = 3, Normal = 5, Stack = 0xB };
constexpr uint32_t kReadWrite = 3, kReadExecute = 5;

/// A page that nn::os::SetDyingMessageRegionPrivate writes its region into, made once
uint64_t GetExceptionContext() {
    static const uint64_t s_Page = GetMemory().AllocateSystem(kPageSize, kPageSize);
    return s_Page;
}

/// False: no such type
bool ReadInfo(InfoType type, uint64_t subtype, uint64_t* pOut) {
    Memory& memory = GetMemory();
    switch (type) {
        case InfoType::CoreMask: *pOut = kCoreMask; return true;
        case InfoType::PriorityMask: *pOut = ~uint64_t{0}; return true;
        case InfoType::AliasRegionAddress:
        case InfoType::HeapRegionAddress: *pOut = memory.GetHeap().base; return true;
        case InfoType::AliasRegionSize:
        case InfoType::HeapRegionSize: *pOut = memory.GetHeapCapacity(); return true;
        case InfoType::TotalMemorySize:
        case InfoType::TotalNonSystemMemorySize: *pOut = memory.GetTotalSize(); return true;
        case InfoType::UsedMemorySize:
        case InfoType::UsedNonSystemMemorySize: *pOut = memory.GetUsedSize(true); return true;
        case InfoType::RandomEntropy: *pOut = 0x5A3C9E1F0B7D2468 ^ (subtype * 0x9E3779B97F4A7C15); return true;
        case InfoType::AslrRegionAddress: *pOut = reinterpret_cast<uint64_t>(hos_image_mem); return true;
        case InfoType::AslrRegionSize: *pOut = uint64_t{1} << 40; return true;
        case InfoType::StackRegionAddress: *pOut = memory.GetSystem().base; return true;
        case InfoType::StackRegionSize: *pOut = memory.GetSystem().size; return true;
        case InfoType::ProgramId: *pOut = hos_program_id; return true;
        case InfoType::UserExceptionContextAddress: *pOut = GetExceptionContext(); return true;
        case InfoType::IsApplication: *pOut = 1; return true;
        case InfoType::FreeThreadCount: *pOut = 256; return true;
        case InfoType::VirtualHeapAddress: *pOut = memory.GetVirtualHeap().base; return true;
        case InfoType::VirtualHeapSize: *pOut = memory.GetVirtualHeap().size; return true;
        case InfoType::VirtualHeapGranule: *pOut = kPageSize; return true;
        case InfoType::DebuggerAttached:
        case InfoType::SystemResourceSizeTotal:
        case InfoType::SystemResourceSizeUsed:
        case InfoType::AliasRegionExtraSize:
        case InfoType::RemoteMemorySize:
        case InfoType::RemoteMemoryUsed:
        case InfoType::TransferMemoryHint:
        case InfoType::Unknown37:
        case InfoType::Unknown38: *pOut = 0; return true;
    }
    return false;
}

/// The message in a thread's buffer: the HIPC header, then what this file knows of it
struct Message {
    static constexpr uint32_t kRequest = 0x49434653, kResponse = 0x4F434653;   // ("SFCI", "SFCO")

    uint32_t words[64];

    /// The command's id. The CMIF header (magic, version, id) comes after the HIPC header, 16-byte aligned
    uint32_t FindCommand() const {
        for (int i = 2; i < 16; ++i) {
            if (words[i] == kRequest) return words[i + 2];
        }
        return 0;
    }
};
static_assert(sizeof(Message) == 0x100);

}  // namespace

// ---- memory ----

Result SetHeapSize(engine::SvcOut<uint64_t>& address, uint64_t size) {
    address.value = GetMemory().GetHeap().base;
    return GetMemory().ResizeHeap(size) ? Result::Success : Result::OutOfMemory;
}
Result SetMemoryPermission() { return Result::Success; }
Result SetMemoryAttribute() { return Result::Success; }

Result QueryMemory(MemoryInfo* pOut, engine::SvcOut<uint32_t>& pageInfo, uint64_t address) {
    const auto put = [&](uint64_t base, uint64_t size, MemoryState state, uint32_t permission) {
        *pOut = {};
        pOut->base = base;
        pOut->size = size;
        pOut->state = static_cast<uint32_t>(state);
        pOut->permission = permission;
    };
    const Thread& self = *Thread::Current();
    pageInfo.value = 0;
    if (address >= self.GetStackBase() && address - self.GetStackBase() < self.GetStackSize()) {
        put(self.GetStackBase(), self.GetStackSize(), MemoryState::Stack, kReadWrite);
    } else if (const std::optional<MemoryRange> range = GetMemory().Find(address)) {
        const bool isImage = range->kind == MemoryKind::Image;
        put(range->base, range->size, isImage ? MemoryState::Code : MemoryState::Normal, isImage ? kReadExecute : kReadWrite);
    } else {
        put(address & ~(kPageSize - 1), kPageSize, MemoryState::Free, 0);
    }
    return Result::Success;
}

Result MapPhysicalMemory(uint64_t address, uint64_t size) {
    GetMemory().Commit(address, size);
    GetMemory().NotePages(address, size, true);
    if (IsTracing()) host::Log("MapPhysicalMemory(%#llx, %#llx)", static_cast<Hex>(address), static_cast<Hex>(size));
    return Result::Success;
}
Result UnmapPhysicalMemory(uint64_t address, uint64_t size) {
    const uint64_t begin = address & ~(kPageSize - 1), end = (address + size + kPageSize - 1) & ~(kPageSize - 1);
    if (end > begin) host::DiscardPages(reinterpret_cast<void*>(begin), end - begin);
    GetMemory().NotePages(address, size, false);
    return Result::Success;
}
void FlushEntireDataCache() {}
Result FlushDataCache() { return Result::Success; }

// ---- threads and the process ----

void ExitProcess() {
    host::Log("svcExitProcess");
    host::FlushLog();
    host::ExitProcess(0);
}
void ExitThread() { host::Thread::Exit(); }

void SleepThread(int64_t ns, engine::SvcAddress address) {
    guest::SleepThread(ns, static_cast<ReturnAddress>(static_cast<uint64_t>(address) | 1));   // (odd: an svc's in log.sleep)
}

Result GetThreadPriority(engine::SvcOut<int32_t>& priority, ThreadHandle thread) {
    const Thread* pThread = Thread::Find(thread);
    priority.value = pThread ? pThread->GetPriority() : 44;
    return pThread ? Result::Success : Result::InvalidHandle;
}
Result SetThreadPriority(ThreadHandle thread, int32_t priority) {
    Thread* pThread = Thread::Find(thread);
    if (!pThread) return Result::InvalidHandle;
    pThread->SetPriority(priority);
    return Result::Success;
}
Result GetThreadCoreMask(engine::SvcOut<int32_t>& core, engine::SvcOut<uint64_t>& mask, ThreadHandle thread) {
    const Thread* pThread = Thread::Find(thread);
    const CorePlacement placement = pThread ? pThread->GetPlacement() : CorePlacement{};
    core.value = placement.GetIdealCore();
    mask.value = placement.GetMask();
    return pThread ? Result::Success : Result::InvalidHandle;
}
Result SetThreadCoreMask(ThreadHandle thread, int32_t idealCore, uint64_t mask) {
    Thread* pThread = Thread::Find(thread);
    if (!pThread) return Result::InvalidHandle;
    if ((mask & ~kCoreMask) != 0) return Result::InvalidCoreId;
    return pThread->SetPlacement(idealCore, mask) ? Result::Success : Result::InvalidCombination;
}
uint32_t GetCurrentProcessorNumber(engine::SvcAddress address) {
    return static_cast<uint32_t>(Thread::AskCurrentCore(static_cast<ReturnAddress>(address)));
}
Result GetThreadId(engine::SvcOut<uint64_t>& id, ThreadHandle thread) {
    const Thread* pThread = Thread::Find(thread);
    id.value = (pThread ? pThread : Thread::Current())->GetId();
    return Result::Success;
}
Result GetProcessId(engine::SvcOut<uint64_t>& id) {
    id.value = 0x51;
    return Result::Success;
}
uint64_t GetSystemTick() { return GetTick(); }

// ---- services ----

Result CloseHandle() { return Result::Success; }

Result ConnectToNamedPort(engine::SvcOut<uint32_t>& session, const char* pName, engine::SvcAddress address) {
    static constinit std::atomic<uint32_t> s_Next{0x7E000001};
    session.value = s_Next.fetch_add(1, std::memory_order_relaxed);
    host::Log("ipc: ConnectToNamedPort(\"%.11s\") -> session %#x (requests answered empty) (pc %#llx)", pName ? pName : "", session.value,
              static_cast<Hex>(address));
    return Result::Success;
}
Result SendSyncRequest(uint32_t session, engine::SvcAddress address) {
    Message& message = *reinterpret_cast<Message*>(Thread::Current()->GetLocalRegion());
    static constinit std::atomic<int> s_Logged{0};
    if (s_Logged.fetch_add(1, std::memory_order_relaxed) < 64) {
        host::Log("ipc: handle %#x command %u (hipc %08x %08x, pc %#llx): answered empty", session, message.FindCommand(), message.words[0],
                  message.words[1], static_cast<Hex>(address));
    }
    message = {};
    message.words[1] = 16;   // (16 words of data, no handles)
    message.words[4] = Message::kResponse;   // (version 0, result 0 after it)
    return Result::Success;
}

// ---- the rest ----

void Break(uint64_t reason, uint64_t info, uint64_t size, engine::SvcAddress address) {
    FatalAt(static_cast<uint64_t>(address), "svcBreak(reason %#llx, info %#llx, size %#llx)", static_cast<Hex>(reason), static_cast<Hex>(info),
            static_cast<Hex>(size));
}
Result OutputDebugString(const char* pText, size_t length) {
    host::Log("debug: %.*s", static_cast<int>(std::min<size_t>(length, 4096)), pText);
    return Result::Success;
}
Result GetInfo(engine::SvcOut<uint64_t>& value, InfoType type, uint32_t, uint64_t subtype, engine::SvcAddress address) {
    if (ReadInfo(type, subtype, &value.value)) return Result::Success;
    host::Log("svcGetInfo: unknown id %#x/%#llx (pc %#llx)", static_cast<uint32_t>(type), static_cast<Hex>(subtype), static_cast<Hex>(address));
    return Result::InvalidEnum;
}

}  // namespace guest::svc
