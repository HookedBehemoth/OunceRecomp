#include "vk_UploadGuard.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <vector>

#include "host/host_Fault.h"
#include "host/host_Log.h"
#include "host/host_Memory.h"
#include "host/host_Module.h"
#include "vk_MemoryPool.h"
#include "vk_pool_memory.h"

namespace vk {
namespace {

/// Whole pages
struct Pages {
    uintptr_t begin;
    uintptr_t end;

    bool Holds(uintptr_t address) const { return address >= begin && address < end; }
};

Pages PagesOf(uintptr_t address, u64 size) {
    const uintptr_t page = host::GetPageSize();
    return {address / page * page, (address + size + page - 1) / page * page};
}
Pages PagesOf(const PoolStorage& storage) { return PagesOf(reinterpret_cast<uintptr_t>(storage.pStorage), storage.size); }

/// The storage of a pool, or of none (size 0). Written under s_Mutex; the fault handler reads it without
class Entry {
public:
    PoolStorage Get() const {
        for (;;) {
            const u32 before = m_Sequence.load(std::memory_order_acquire);
            u64 words[kWords];
            for (u32 i = 0; i < kWords; ++i) words[i] = m_Words[i].load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);
            if (before % 2 != 0 || m_Sequence.load(std::memory_order_relaxed) != before) continue;   // (being written)
            PoolStorage storage;
            std::memcpy(&storage, words, sizeof storage);
            return storage;
        }
    }
    void Set(const PoolStorage& storage) {
        u64 words[kWords];
        std::memcpy(words, &storage, sizeof storage);
        const u32 sequence = m_Sequence.load(std::memory_order_relaxed);
        m_Sequence.store(sequence + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        for (u32 i = 0; i < kWords; ++i) m_Words[i].store(words[i], std::memory_order_relaxed);
        m_Sequence.store(sequence + 2, std::memory_order_release);
    }

private:
    static constexpr u32 kWords = sizeof(PoolStorage) / sizeof(u64);
    static_assert(sizeof(PoolStorage) % sizeof(u64) == 0);

    std::atomic<u32> m_Sequence{0};   // odd while it is written
    std::atomic<u64> m_Words[kWords]{};
};

/// A file read under way: its pages are writable. The handler reads it without s_Mutex; an answer from a read that ends
/// meanwhile only makes the write fault again
struct FileRead {
    std::atomic<u64> address{0};
    std::atomic<u64> size{0};   // 0: no read
};

constexpr u32 kChunkSize = 1024;
constexpr u32 kChunkCount = 64;
constexpr u32 kReadCount = 256;

std::mutex s_Mutex;
// (a chunk stays where it is; an ended pool's entry is another's later)
std::atomic<Entry*> s_Chunks[kChunkCount];
std::atomic<u32> s_Count{0};
FileRead s_Reads[kReadCount];
/// The storage of the pools with one copy (s_Mutex held; never destroyed: pools end at exit)
std::vector<PoolStorage>& s_Sealed = *new std::vector<PoolStorage>;

Entry& GetEntry(u32 index) { return s_Chunks[index / kChunkSize].load(std::memory_order_acquire)[index % kChunkSize]; }

bool IsPageReadInto(uintptr_t page) {
    for (const FileRead& read : s_Reads) {
        const u64 size = read.size.load(std::memory_order_acquire);
        if (size != 0 && PagesOf(read.address.load(std::memory_order_relaxed), size).Holds(page)) return true;
    }
    return false;
}

void Protect(Pages pages, host::Protection protection) {
    if (host::ProtectPages(reinterpret_cast<void*>(pages.begin), pages.end - pages.begin, protection) != host::Error::None) {
        host::Fatal("an uploaded pool's storage %#llx..%#llx could not be made %s", static_cast<unsigned long long>(pages.begin),
                    static_cast<unsigned long long>(pages.end), protection == host::Protection::Read ? "read-only" : "writable");
    }
}

/// The pages' protection made what the pools and the file reads ask now: read-only in a live pool's storage, writable where a
/// file is read into it. Pools may lie in one another and share pages. Those of no pool are left alone (s_Mutex held)
void UpdateProtection(Pages pages) {
    // (it changes only where a storage or a read begins or ends)
    std::vector<uintptr_t> edges{pages.begin, pages.end};
    std::vector<Pages> storages;
    const auto addEdges = [&](Pages other) {
        for (const uintptr_t edge : {other.begin, other.end}) {
            if (edge > pages.begin && edge < pages.end) edges.push_back(edge);
        }
    };
    const u32 count = s_Count.load(std::memory_order_relaxed);
    for (u32 i = 0; i < count; ++i) {
        const PoolStorage storage = GetEntry(i).Get();
        const Pages other = PagesOf(storage);
        if (storage.size == 0 || other.end <= pages.begin || other.begin >= pages.end) continue;
        storages.push_back(other);
        addEdges(other);
    }
    for (const FileRead& read : s_Reads) {
        const u64 size = read.size.load(std::memory_order_relaxed);
        if (size != 0) addEdges(PagesOf(read.address.load(std::memory_order_relaxed), size));
    }
    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    for (size_t i = 0; i + 1 < edges.size(); ++i) {
        const Pages part{edges[i], edges[i + 1]};
        if (std::none_of(storages.begin(), storages.end(), [&](const Pages& s) { return s.Holds(part.begin); })) continue;
        Protect(part, IsPageReadInto(part.begin) ? host::Protection::ReadWrite : host::Protection::Read);
    }
}

host::FaultAnswer OnFault(const host::Fault& fault, uintptr_t) {
    if (fault.kind != host::FaultKind::Access || !fault.isWrite) return host::FaultAnswer::Pass;
    const u32 count = s_Count.load(std::memory_order_acquire);
    for (u32 i = 0; i < count; ++i) {
        const PoolStorage s = GetEntry(i).Get();
        const uintptr_t begin = reinterpret_cast<uintptr_t>(s.pStorage);
        if (fault.address < begin || fault.address - begin >= s.size) continue;
        if (IsPageReadInto(fault.address)) return host::FaultAnswer::Resume;   // (writable meanwhile)
        host::Fatal("a CPU write to %#llx in uploaded pool %#llx+%#llx (flags %#x, role %s by %s), storage %p, at host pc exe+%#llx: the "
                    "GPU's copy would not see it. Upload the range at that site, or give the pool's maker another role "
                    "(nn::gfx::PoolMaker)",
                    static_cast<unsigned long long>(fault.address), static_cast<unsigned long long>(s.pPool->GetGpuAddress()),
                    static_cast<unsigned long long>(s.size), s.flags, s.pRole, s.pMaker, static_cast<void*>(s.pStorage),
                    static_cast<unsigned long long>(fault.pc - host::GetExecutableBase()));
    }
    return host::FaultAnswer::Pass;
}

bool Overlaps(const PoolStorage& storage, u64 address, u64 size) {
    const u64 begin = reinterpret_cast<u64>(storage.pStorage);
    return address < begin + storage.size && begin < address + size;
}

[[noreturn]] void FailSealedRead(const PoolStorage& storage, u64 address, u64 size) {
    host::Fatal("a file is read into %#llx+%#llx, storage of pool %#llx+%#llx (flags %#x, role %s by %s): the bytes would miss the pool's memory",
                static_cast<unsigned long long>(address), static_cast<unsigned long long>(size), static_cast<unsigned long long>(storage.pPool->GetGpuAddress()),
                static_cast<unsigned long long>(storage.size), storage.flags, storage.pRole, storage.pMaker);
}

/// An entry of no pool (s_Mutex held)
Entry& TakeEntry() {
    const u32 count = s_Count.load(std::memory_order_relaxed);
    for (u32 i = 0; i < count; ++i) {
        if (GetEntry(i).Get().size == 0) return GetEntry(i);
    }
    if (count == kChunkSize * kChunkCount) host::Fatal("more than %u uploaded pools", count);
    if (count % kChunkSize == 0) s_Chunks[count / kChunkSize].store(new Entry[kChunkSize], std::memory_order_release);
    s_Count.store(count + 1, std::memory_order_release);
    return GetEntry(count);
}

/// The bytes' part of each uploaded pool goes to the GPU (s_Mutex held)
void Upload(u64 address, u64 size) {
    const u32 count = s_Count.load(std::memory_order_relaxed);
    for (u32 i = 0; i < count; ++i) {
        const PoolStorage storage = GetEntry(i).Get();
        const u64 poolBegin = reinterpret_cast<u64>(storage.pStorage);
        const u64 begin = std::max(address, poolBegin);
        const u64 end = std::min(address + size, poolBegin + storage.size);
        if (storage.size != 0 && begin < end) memory_upload(*storage.pPool, begin - poolBegin, end - begin);
    }
}

}  // namespace

void GuardStorage(const PoolStorage& storage) {
    static const bool s_IsHandlerAdded = (host::AddFaultHandler(OnFault, 0, host::FaultOrder::First), true);
    static_cast<void>(s_IsHandlerAdded);
    if (storage.size == 0) return;
    const std::lock_guard lock(s_Mutex);
    TakeEntry().Set(storage);
    UpdateProtection(PagesOf(storage));
}

void ReleaseStorage(const MemoryPool& pool) {
    const std::lock_guard lock(s_Mutex);
    const u32 count = s_Count.load(std::memory_order_relaxed);
    for (u32 i = 0; i < count; ++i) {
        const PoolStorage storage = GetEntry(i).Get();
        if (storage.size == 0 || storage.pPool != &pool) continue;
        // (writable while the entry still names the pool, then read-only again where another pool lies)
        Protect(PagesOf(storage), host::Protection::ReadWrite);
        GetEntry(i).Set({});
        UpdateProtection(PagesOf(storage));
        return;
    }
}

void SealStorage(const PoolStorage& storage) {
    const std::lock_guard lock(s_Mutex);
    for (const FileRead& read : s_Reads) {
        const u64 size = read.size.load(std::memory_order_relaxed);
        const u64 address = read.address.load(std::memory_order_relaxed);
        if (size != 0 && Overlaps(storage, address, size)) FailSealedRead(storage, address, size);
    }
    s_Sealed.push_back(storage);
}

void UnsealStorage(const MemoryPool& pool) {
    const std::lock_guard lock(s_Mutex);
    std::erase_if(s_Sealed, [&](const PoolStorage& storage) { return storage.pPool == &pool; });
}

void EndStorageWrite(const u8* pMemory, u64 size) {
    const std::lock_guard lock(s_Mutex);
    UpdateProtection(PagesOf(reinterpret_cast<uintptr_t>(pMemory), size));
    Upload(reinterpret_cast<u64>(pMemory), size);
}

// (kept whether or not a pool is there: one may be made over the range before the read ends. A write of the CPU's to the same
// pages meanwhile is not seen: the game does not write a buffer that it reads a file into)
void BeginFileRead(u64 address, u64 size) {
    if (size == 0) return;
    const std::lock_guard lock(s_Mutex);
    for (const PoolStorage& storage : s_Sealed) {
        if (Overlaps(storage, address, size)) FailSealedRead(storage, address, size);
    }
    for (FileRead& read : s_Reads) {
        if (read.size.load(std::memory_order_relaxed) != 0) continue;
        read.address.store(address, std::memory_order_relaxed);
        read.size.store(size, std::memory_order_release);
        UpdateProtection(PagesOf(address, size));
        return;
    }
    host::Fatal("more than %u file reads at once", kReadCount);
}

void EndFileRead(u64 address, u64 size) {
    if (size == 0) return;
    const std::lock_guard lock(s_Mutex);
    // (of equal reads any: they open the same pages)
    FileRead* const pRead = std::find_if(std::begin(s_Reads), std::end(s_Reads), [&](const FileRead& read) {
        return read.address.load(std::memory_order_relaxed) == address && read.size.load(std::memory_order_relaxed) == size;
    });
    if (pRead == std::end(s_Reads)) host::Fatal("the end of a file read into %#llx+%#llx that did not begin", static_cast<unsigned long long>(address), static_cast<unsigned long long>(size));
    pRead->size.store(0, std::memory_order_release);
    UpdateProtection(PagesOf(address, size));
    Upload(address, size);
}

}  // namespace vk
