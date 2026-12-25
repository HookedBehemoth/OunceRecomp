#include "vk_UploadGuard.h"

#include <algorithm>
#include <atomic>
#include <mutex>

#include "host/host_Fault.h"
#include "host/host_Log.h"
#include "host/host_Memory.h"
#include "host/host_Module.h"
#include "vk_MemoryPool.h"
#include "vk_pool_memory.h"

namespace vk {
namespace {

struct Entry {
    UploadedStorage storage;
    std::atomic<bool> isLive{false};
    std::atomic<u32> readers{0};   // file reads into it now: writable meanwhile

    uintptr_t Begin() const { return reinterpret_cast<uintptr_t>(storage.pStorage); }
    uintptr_t End() const { return Begin() + storage.size; }
};

constexpr u32 kChunkSize = 1024;
constexpr u32 kChunkCount = 64;

std::mutex s_Mutex;   // entries are added, ended and opened under it
// (the fault handler reads them without it: a chunk stays where it is, an ended pool's entry is another's later)
std::atomic<Entry*> s_Chunks[kChunkCount];
std::atomic<u32> s_Count{0};

Entry& GetEntry(u32 index) { return s_Chunks[index / kChunkSize].load(std::memory_order_acquire)[index % kChunkSize]; }

void Protect(const UploadedStorage& storage, host::Protection protection) {
    if (host::ProtectPages(storage.pStorage, storage.size, protection) != host::Error::None) {
        host::Fatal("pool %#llx: its storage %p could not be made %s", static_cast<unsigned long long>(storage.gpuAddress),
                    static_cast<void*>(storage.pStorage), protection == host::Protection::Read ? "read-only" : "writable");
    }
}

host::FaultAnswer OnFault(const host::Fault& fault, uintptr_t) {
    if (fault.kind != host::FaultKind::Access || !fault.isWrite) return host::FaultAnswer::Pass;
    const u32 count = s_Count.load(std::memory_order_acquire);
    for (u32 i = 0; i < count; ++i) {
        const Entry& entry = GetEntry(i);
        if (!entry.isLive.load(std::memory_order_acquire) || fault.address < entry.Begin() || fault.address >= entry.End()) continue;
        if (entry.readers.load(std::memory_order_acquire) != 0) return host::FaultAnswer::Resume;   // (opened meanwhile)
        const UploadedStorage& s = entry.storage;
        host::Fatal("a CPU write to %#llx in uploaded pool %#llx+%#llx (flags %#x, role %s by %s), storage %p, at host pc exe+%#llx: the "
                    "GPU's copy would not see it. Upload the range at that site, or give the pool's maker another role "
                    "(nn::gfx::PoolMaker)",
                    static_cast<unsigned long long>(fault.address), static_cast<unsigned long long>(s.gpuAddress),
                    static_cast<unsigned long long>(s.size), s.flags, s.pRole, s.pMaker, static_cast<void*>(s.pStorage),
                    static_cast<unsigned long long>(fault.pc - host::GetExecutableBase()));
    }
    return host::FaultAnswer::Pass;
}

/// An entry of no live pool (s_Mutex held)
Entry& TakeEntry() {
    const u32 count = s_Count.load(std::memory_order_relaxed);
    for (u32 i = 0; i < count; ++i) {
        if (!GetEntry(i).isLive.load(std::memory_order_relaxed)) return GetEntry(i);
    }
    if (count == kChunkSize * kChunkCount) host::Fatal("more than %u uploaded pools", count);
    if (count % kChunkSize == 0) s_Chunks[count / kChunkSize].store(new Entry[kChunkSize], std::memory_order_release);
    s_Count.store(count + 1, std::memory_order_release);
    return GetEntry(count);
}

}  // namespace

void GuardStorage(const UploadedStorage& storage) {
    static const bool s_IsHandlerAdded = (host::AddFaultHandler(OnFault, 0, host::FaultOrder::First), true);
    static_cast<void>(s_IsHandlerAdded);
    const std::lock_guard lock(s_Mutex);
    Entry& entry = TakeEntry();
    entry.storage = storage;
    entry.isLive.store(true, std::memory_order_release);
    Protect(storage, host::Protection::Read);
}

void ReleaseStorage(u64 gpuAddress) {
    const std::lock_guard lock(s_Mutex);
    const u32 count = s_Count.load(std::memory_order_relaxed);
    for (u32 i = 0; i < count; ++i) {
        Entry& entry = GetEntry(i);
        if (!entry.isLive.load(std::memory_order_relaxed) || entry.storage.gpuAddress != gpuAddress) continue;
        Protect(entry.storage, host::Protection::ReadWrite);
        entry.readers.store(0, std::memory_order_relaxed);
        entry.isLive.store(false, std::memory_order_release);
        return;
    }
}

// (a write of the CPU's between the two is not seen: the thread that reads the file is in the kernel, and the game does not
// write a buffer that it reads a file into)
void BeginFileRead(u64 address, u64 size) {
    if (size == 0 || s_Count.load(std::memory_order_acquire) == 0) return;
    const std::lock_guard lock(s_Mutex);
    const u32 count = s_Count.load(std::memory_order_relaxed);
    for (u32 i = 0; i < count; ++i) {
        Entry& entry = GetEntry(i);
        if (!entry.isLive.load(std::memory_order_relaxed) || address + size <= entry.Begin() || address >= entry.End()) continue;
        if (entry.readers.fetch_add(1, std::memory_order_acq_rel) == 0) Protect(entry.storage, host::Protection::ReadWrite);
    }
}

void EndFileRead(u64 address, u64 size) {
    if (size == 0 || s_Count.load(std::memory_order_acquire) == 0) return;
    const std::lock_guard lock(s_Mutex);
    const u32 count = s_Count.load(std::memory_order_relaxed);
    for (u32 i = 0; i < count; ++i) {
        Entry& entry = GetEntry(i);
        if (!entry.isLive.load(std::memory_order_relaxed) || address + size <= entry.Begin() || address >= entry.End()) continue;
        const u64 begin = std::max<u64>(address, entry.Begin());
        const u64 end = std::min<u64>(address + size, entry.End());
        hsd::memory_upload(entry.storage.gpuAddress + (begin - entry.Begin()), end - begin);
        const u32 readers = entry.readers.load(std::memory_order_relaxed);
        if (readers == 0) continue;   // (the pool was made while the file was read: never opened)
        entry.readers.store(readers - 1, std::memory_order_release);
        if (readers == 1) Protect(entry.storage, host::Protection::Read);
    }
}

}  // namespace vk
