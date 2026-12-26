#include "vk_MemoryPool.h"

#include "host/host_Log.h"
#include "host/host_Memory.h"
#include "ounce/ounce_Settings.h"
#include "vk_UploadGuard.h"
#include "vk_address_map.h"
#include "vk_pool_memory.h"

namespace vk {
namespace {

using nn::gfx::NvnMemoryPoolFlags;
using nn::gfx::PoolRole;

/// What the textures' images of a virtual pool are placed in
constexpr u64 kVirtualPage = 0x10000;

using Hex = unsigned long long;

bool IsAllowed() { return g_pBeforePoolWork == nullptr || g_pBeforePoolWork(); }

const char* GetName(const nn::gfx::PoolMaker& maker) { return maker.pName != nullptr ? maker.pName : "?"; }

}  // namespace

bool (*g_pBeforePoolWork)() = nullptr;

void MemoryPool::Initialize(u8* pStorage, u64 size, NvnMemoryPoolFlags flags, const nn::gfx::PoolMaker& maker) {
    if (!IsAllowed()) return;
    const char* pName = GetName(maker);
    const u32 flagBits = nn::util::ToUnderlying(flags);
    if (maker.role == PoolRole::None) {
        host::Fatal("a memory pool of no role (flags %#x size %#llx), made by %s (nn/gfx/gfx_PoolRole.h)", flagBits, static_cast<Hex>(size), pName);
    }
    if (pStorage == nullptr) host::Fatal("a memory pool without storage (flags %#x size %#llx), made by %s", flagBits, static_cast<Hex>(size), pName);
    *this = {};
    m_Magic = kMagic;
    m_Flags = flagBits;
    m_pStorage = pStorage;
    m_Size = size;
    memory_pool_create(*this, maker);
    AddAddresses(m_Memory.address, reinterpret_cast<u64>(pStorage), size);
    // (before the first copy: the bytes of a file read that ends from here on are in it or named to the pool)
    const PoolStorage storage{pStorage, size, this, flagBits, GetPoolRoleName(maker.role), pName};
    if (GetClass() == PoolClass::Uploaded) GuardStorage(storage);
    if (IsOneCopy(GetClass())) SealStorage(storage);
    memory_pool_fill(*this);
    if (IsOneCopy(GetClass())) {
        // (the mapping has the storage's bytes: every reader by GPU address goes to it, then the storage goes)
        RetargetAddresses(m_Memory.address, reinterpret_cast<u64>(m_Memory.pCpu));
        host::DiscardPages(pStorage, size);
        if (host::ProtectPages(pStorage, size, host::Protection::None) != host::Error::None) {
            host::Fatal("pool %#llx: its storage %p (%#llx bytes) could not be sealed", static_cast<Hex>(m_Memory.address), static_cast<void*>(pStorage), static_cast<Hex>(size));
        }
    }
}

void MemoryPool::InitializeVirtual(u64 size, NvnMemoryPoolFlags flags, const nn::gfx::PoolMaker& maker) {
    if (!IsAllowed()) return;
    if (maker.role != PoolRole::Images) host::Fatal("a virtual pool (size %#llx) of %s, not made as images' storage", static_cast<Hex>(size), GetName(maker));
    if (size == 0 || size % kVirtualPage != 0) host::Fatal("a virtual pool of %#llx bytes, made by %s", static_cast<Hex>(size), GetName(maker));
    *this = {};
    m_Magic = kMagic;
    m_Flags = nn::util::ToUnderlying(flags | NvnMemoryPoolFlags::Virtual);
    m_Size = size;
    m_Memory.address = TakeStorageNumbers(size + kVirtualTail);
    host::Log("vk: a virtual pool of %#llx bytes at %#llx: render-target storage (%s)", static_cast<Hex>(size), static_cast<Hex>(m_Memory.address), GetName(maker));
}

void MemoryPool::InitializeGpuOnly(u64 size, const nn::gfx::PoolMaker& maker) {
    if (!IsAllowed()) return;
    constexpr NvnMemoryPoolFlags kFlags = NvnMemoryPoolFlags::CpuNoAccess | NvnMemoryPoolFlags::GpuCached;
    if (ClassifyPool(kFlags, maker.role).poolClass != PoolClass::Vram) host::Fatal("a pool of video memory (size %#llx) of %s, whose role is another's", static_cast<Hex>(size), GetName(maker));
    *this = {};
    m_Magic = kMagic;
    m_Flags = nn::util::ToUnderlying(kFlags);
    m_Size = size;
    memory_pool_create(*this, maker);
    AddAddresses(m_Memory.address, 0, size);
}

void MemoryPool::Finalize() {
    if (!IsAllowed()) return;
    if (IsInitialized() && !IsVirtual()) {   // (a virtual pool has only numbers)
        if (GetClass() == PoolClass::Uploaded) ReleaseStorage(*this);
        if (IsOneCopy(GetClass()) && host::ProtectPages(m_pStorage, m_Size, host::Protection::ReadWrite) != host::Error::None) {
            host::Fatal("pool %#llx: its storage %p could not be unsealed", static_cast<Hex>(m_Memory.address), static_cast<void*>(m_pStorage));
        }
        // (all that knows the pool by its address forgets it first: another pool may have it once the renderer's record is gone)
        ReleaseAddresses(m_Memory.address);
        if (IsOneCopy(GetClass())) UnsealStorage(*this);
        memory_pool_destroy(*this);   // (a one-copy pool's bytes back into its storage)
        if (IsOneCopy(GetClass())) EndStorageWrite(m_pStorage, m_Size);   // (it may lie in an uploaded pool's)
    }
    *this = {};
}

}  // namespace vk
