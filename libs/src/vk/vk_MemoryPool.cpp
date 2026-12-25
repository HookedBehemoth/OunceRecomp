#include "vk_MemoryPool.h"

#include "host/host_Log.h"
#include "host/host_Memory.h"
#include "ounce/ounce_Settings.h"
#include "rx_nvn.h"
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

bool IsAllowed(PoolWork work) { return g_pBeforePoolWork == nullptr || g_pBeforePoolWork(work); }

const char* GetName(const nn::gfx::PoolMaker& maker) { return maker.pName != nullptr ? maker.pName : "?"; }

}  // namespace

bool (*g_pBeforePoolWork)(PoolWork work) = nullptr;

void MemoryPool::Initialize(u8* pStorage, u64 size, NvnMemoryPoolFlags flags, const nn::gfx::PoolMaker& maker) {
    if (!IsAllowed(PoolWork::Make)) return;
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
    m_GpuAddress = ReserveAddresses(reinterpret_cast<u64>(pStorage), size);
    const PoolClass poolClass = ClassifyPool(flags, maker.role).poolClass;
    // (before the renderer has the pool: the bytes of a file read that ends from here on are in its first copy or named to it)
    if (poolClass == PoolClass::Uploaded) GuardStorage({pStorage, size, m_GpuAddress, flagBits, GetPoolRoleName(maker.role), pName});
    if (IsOneCopy(poolClass) && IsFileReadInto(pStorage, size)) {
        host::Fatal("a %s pool of %#llx bytes at %p, made by %s, while a file is read into it: the bytes would miss the pool's memory",
                    GetPoolClassName(poolClass), static_cast<Hex>(size), static_cast<void*>(pStorage), pName);
    }
    m_pCpuAddress = hsd::memory_pool_create(m_GpuAddress, pStorage, size, flags, maker, m_Class);
    if (IsOneCopy(m_Class)) {
        // (the mapping has the storage's bytes: every reader by GPU address goes to it, then the storage goes)
        RetargetAddresses(m_GpuAddress, reinterpret_cast<u64>(m_pCpuAddress));
        host::DiscardPages(pStorage, size);
        if (host::ProtectPages(pStorage, size, host::Protection::None) != host::Error::None) {
            host::Fatal("pool %#llx: its storage %p (%#llx bytes) could not be sealed", static_cast<Hex>(m_GpuAddress), static_cast<void*>(pStorage), static_cast<Hex>(size));
        }
    }
    if (setting_bool(SET_NVN_LOG_POOLS)) {
        host::Log("nvn: pool %#llx size %#llx flags %#x role %s by %s: %s, storage %p", static_cast<Hex>(m_GpuAddress), static_cast<Hex>(size), flagBits,
                  GetPoolRoleName(maker.role), pName, GetPoolClassName(m_Class), static_cast<void*>(pStorage));
    }
}

void MemoryPool::InitializeVirtual(u64 size, NvnMemoryPoolFlags flags, const nn::gfx::PoolMaker& maker) {
    if (!IsAllowed(PoolWork::Make)) return;
    if (maker.role != PoolRole::Images) host::Fatal("a virtual pool (size %#llx) of %s, not made as images' storage", static_cast<Hex>(size), GetName(maker));
    if (size == 0 || size % kVirtualPage != 0 || size >= kVirtualBase) host::Fatal("a virtual pool of %#llx bytes, made by %s", static_cast<Hex>(size), GetName(maker));
    *this = {};
    m_Magic = kMagic;
    m_Flags = nn::util::ToUnderlying(flags | NvnMemoryPoolFlags::Virtual);
    m_Size = size;
    m_GpuAddress = ReserveVirtualAddresses(size);
    host::Log("nvn: virtual pool %#llx bytes at GPU %#llx: render-target storage (%s)", static_cast<Hex>(size), static_cast<Hex>(m_GpuAddress), GetName(maker));
}

void MemoryPool::Finalize() {
    if (!IsAllowed(PoolWork::End)) return;
    if (IsInitialized() && !IsVirtual()) {   // (a virtual pool's addresses are not given again)
        if (m_Class == PoolClass::Uploaded) ReleaseStorage(m_GpuAddress);
        if (IsOneCopy(m_Class) && host::ProtectPages(m_pStorage, m_Size, host::Protection::ReadWrite) != host::Error::None) {
            host::Fatal("pool %#llx: its storage %p could not be unsealed", static_cast<Hex>(m_GpuAddress), static_cast<void*>(m_pStorage));
        }
        // (the CPU's memory is another pool's as soon as it is given back, the GPU addresses only after the renderer's record)
        ForgetCpuMemory(m_GpuAddress);
        hsd::memory_pool_destroy(m_GpuAddress, m_Size);   // (a one-copy pool's bytes back into its storage)
        if (IsOneCopy(m_Class)) EndStorageWrite(m_pStorage, m_Size);   // (it may lie in an uploaded pool's)
        ReleaseAddresses(m_GpuAddress);
        if (setting_bool(SET_NVN_LOG_POOLS)) host::Log("nvn: pool %#llx ended", static_cast<Hex>(m_GpuAddress));
    }
    *this = {};
}

void MemoryPool::Flush(s64 offset, u64 size) const {
    if (m_Class != PoolClass::Uploaded || offset < 0 || !IsAllowed(PoolWork::Flush)) return;
    hsd::memory_upload(m_GpuAddress + static_cast<u64>(offset), size);
}

void MemoryPool::Invalidate(s64 offset, u64 size) const {
    if (offset < 0 || !IsAllowed(PoolWork::Invalidate)) return;
    hsd::memory_invalidate(m_GpuAddress + static_cast<u64>(offset), size);
}

}  // namespace vk

// ---- for runtime/nvn_native.c's textures, and runtime/nn_fs.c ----

uint64_t nvn_pool_gpu(const nvn_pool* p) {
    const auto* pPool = reinterpret_cast<const vk::MemoryPool*>(p);
    if (!pPool->IsInitialized()) host::Fatal("a texture is made in memory pool %p, which has ended", static_cast<const void*>(p));
    return pPool->GetGpuAddress();
}
void nvn_pool_file_read(uint64_t address, uint64_t size, int done) { done ? vk::EndFileRead(address, size) : vk::BeginFileRead(address, size); }
