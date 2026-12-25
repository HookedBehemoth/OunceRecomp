#include "vk_Buffer.h"

#include <cstdlib>
#include <mutex>

#include "host/host_Log.h"

namespace vk {
namespace {

// (one for every such buffer, zero at first; a smaller one stays where it is when it grows, for who still writes there)
u8* GetScratch(u64 size) {
    constexpr u64 kStep = 0x10000;
    constexpr s32 kLogged = 4;
    static std::mutex s_Mutex;
    static u8* s_pMemory = nullptr;
    static u64 s_Size = 0;
    static s32 s_Count = 0;
    const std::lock_guard lock(s_Mutex);
    if (s_pMemory == nullptr || size > s_Size) {
        s_Size = (size / kStep + 1) * kStep;
        s_pMemory = static_cast<u8*>(std::calloc(1, s_Size));
        if (s_pMemory == nullptr) host::Fatal("no memory for a buffer of no pool (%#llx bytes)", static_cast<unsigned long long>(size));
    }
    if (s_Count++ < kLogged) host::Log("vk: a buffer of no memory pool written by the CPU: %#llx bytes of scratch", static_cast<unsigned long long>(size));
    return s_pMemory;
}

}  // namespace

void Buffer::Initialize(const MemoryPool* pPool, s64 offset, u64 size) {
    *this = {};
    m_Size = size;
    if (pPool == nullptr) return;
    if (!pPool->IsInitialized()) {
        host::Fatal("a buffer of %#llx bytes at %#llx is made in memory pool %p, which has ended", static_cast<unsigned long long>(size),
                    static_cast<unsigned long long>(offset), static_cast<const void*>(pPool));
    }
    if (offset < 0 || static_cast<u64>(offset) > pPool->GetSize() || size > pPool->GetSize() - static_cast<u64>(offset)) {
        host::Fatal("a buffer of %#llx bytes at %#llx of pool %#llx, which has %#llx", static_cast<unsigned long long>(size), static_cast<unsigned long long>(offset),
                    static_cast<unsigned long long>(pPool->GetGpuAddress()), static_cast<unsigned long long>(pPool->GetSize()));
    }
    m_pPool = pPool;
    m_Offset = offset;
    m_PoolAddress = pPool->GetGpuAddress();
}

void Buffer::FailEndedPool() const {
    host::Fatal("buffer %p (%#llx bytes at %#llx) is used after the end of its memory pool %p, which was at GPU %#llx", static_cast<const void*>(this),
                static_cast<unsigned long long>(m_Size), static_cast<unsigned long long>(m_Offset), static_cast<const void*>(m_pPool),
                static_cast<unsigned long long>(m_PoolAddress));
}

u8* Buffer::GetCpuAddress() const {
    if (!HasPool()) return GetScratch(m_Size);
    u8* const pCpu = m_pPool->GetCpuAddress();
    return pCpu != nullptr ? pCpu + m_Offset : nullptr;
}

void Buffer::Flush(s64 offset, u64 size) const {
    if (HasPool()) m_pPool->Flush(m_Offset + offset, size);
}

void Buffer::Invalidate(s64 offset, u64 size) const {
    if (HasPool()) m_pPool->Invalidate(m_Offset + offset, size);
}

}  // namespace vk
