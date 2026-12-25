#include "vk_MemoryPool.h"

#include "host/host_Log.h"
#include "host/host_Memory.h"
#include "nvn_pool_role.h"
#include "ounce/ounce_Settings.h"
#include "rx_nvn.h"
#include "vk_UploadGuard.h"
#include "vk_address_map.h"
#include "vk_pool_memory.h"

namespace vk {
namespace {

using nn::gfx::NvnMemoryPoolFlags;
using nn::gfx::PoolRole;

static_assert(static_cast<int>(PoolRole::Heap) == NVN_POOL_ROLE_HEAP && static_cast<int>(PoolRole::Host) == NVN_POOL_ROLE_HOST &&
              static_cast<int>(PoolRole::Images) == NVN_POOL_ROLE_IMAGES && static_cast<int>(PoolRole::GpuInput) == NVN_POOL_ROLE_GPU_INPUT &&
              static_cast<int>(PoolRole::Shared) == NVN_POOL_ROLE_SHARED && static_cast<int>(PoolRole::Dynamic) == NVN_POOL_ROLE_DYNAMIC);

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
    const s32 role = static_cast<s32>(maker.role);
    if (maker.role == PoolRole::None || role >= NVN_POOL_ROLES) {
        host::Fatal("a memory pool of no role (flags %#x size %#llx), made by %s (nn/gfx/gfx_PoolRole.h)", flagBits, static_cast<Hex>(size), pName);
    }
    if (pStorage == nullptr) host::Fatal("a memory pool without storage (flags %#x size %#llx), made by %s", flagBits, static_cast<Hex>(size), pName);
    *this = {};
    m_Magic = kMagic;
    m_Flags = flagBits;
    m_pStorage = pStorage;
    m_Size = size;
    m_Role = role;
    m_GpuAddress = ReserveAddresses(reinterpret_cast<u64>(pStorage), size);
    m_pCpuAddress = hsd::memory_pool_create(m_GpuAddress, pStorage, size, flagBits, role, pName, &m_Class);
    if (IsUploaded()) GuardStorage({pStorage, size, m_GpuAddress, flagBits, nvn_pool_role_names[role], pName});
    if (nvn_pool_class_one_copy(m_Class)) {
        // (the mapping has the storage's bytes: every reader by GPU address goes to it, then the storage goes)
        RetargetAddresses(m_GpuAddress, reinterpret_cast<u64>(m_pCpuAddress));
        host::DiscardPages(pStorage, size);
        if (host::ProtectPages(pStorage, size, host::Protection::None) != host::Error::None) {
            host::Fatal("pool %#llx: its storage %p (%#llx bytes) could not be sealed", static_cast<Hex>(m_GpuAddress), static_cast<void*>(pStorage), static_cast<Hex>(size));
        }
    }
    if (setting_bool(SET_NVN_LOG_POOLS)) {
        host::Log("nvn: pool %#llx size %#llx flags %#x role %s by %s: %s", static_cast<Hex>(m_GpuAddress), static_cast<Hex>(size), flagBits,
                  nvn_pool_role_names[role], pName, nvn_pool_class_names[m_Class]);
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
    m_Role = static_cast<s32>(maker.role);
    m_GpuAddress = ReserveVirtualAddresses(size);
    host::Log("nvn: virtual pool %#llx bytes at GPU %#llx: render-target storage (%s)", static_cast<Hex>(size), static_cast<Hex>(m_GpuAddress), GetName(maker));
}

void MemoryPool::Finalize() {
    if (!IsAllowed(PoolWork::End)) return;
    if (IsInitialized() && !IsVirtual()) {   // (a virtual pool's addresses are not given again)
        if (IsUploaded()) ReleaseStorage(m_GpuAddress);
        if (nvn_pool_class_one_copy(m_Class) && host::ProtectPages(m_pStorage, m_Size, host::Protection::ReadWrite) != host::Error::None) {
            host::Fatal("pool %#llx: its storage %p could not be unsealed", static_cast<Hex>(m_GpuAddress), static_cast<void*>(m_pStorage));
        }
        hsd::memory_pool_destroy(m_GpuAddress, m_Size);   // (a one-copy pool's bytes back into its storage)
        ReleaseAddresses(m_GpuAddress);
    }
    m_Magic = 0;
}

bool MemoryPool::IsUploaded() const { return m_Class == NVN_POOL_CLASS_UPLOADED; }

void MemoryPool::Flush(s64 offset, u64 size) const {
    if (!IsUploaded() || offset < 0 || !IsAllowed(PoolWork::Flush)) return;
    hsd::memory_upload(m_GpuAddress + static_cast<u64>(offset), size);
}

void MemoryPool::Invalidate(s64 offset, u64 size) const {
    if (offset < 0 || !IsAllowed(PoolWork::Invalidate)) return;
    hsd::memory_invalidate(m_GpuAddress + static_cast<u64>(offset), size);
}

}  // namespace vk

// ---- for runtime/nvn_native.c's buffers and textures, and runtime/nn_fs.c ----

namespace {
const vk::MemoryPool& ToPool(const nvn_pool* p) { return *reinterpret_cast<const vk::MemoryPool*>(p); }
}  // namespace

int nvn_pool_is_live(const nvn_pool* p) { return p != nullptr && ToPool(p).IsInitialized(); }
uint64_t nvn_pool_size(const nvn_pool* p) { return ToPool(p).GetSize(); }
uint64_t nvn_pool_gpu(const nvn_pool* p) { return ToPool(p).GetGpuAddress(); }
uint64_t nvn_pool_cpu(const nvn_pool* p) { return reinterpret_cast<uint64_t>(ToPool(p).GetCpuAddress()); }
void nvn_pool_flush(const nvn_pool* p, int64_t offset, uint64_t size) { ToPool(p).Flush(offset, size); }
void nvn_pool_invalidate(const nvn_pool* p, int64_t offset, uint64_t size) { ToPool(p).Invalidate(offset, size); }
void nvn_pool_file_read(uint64_t address, uint64_t size, int done) { done ? vk::EndFileRead(address, size) : vk::BeginFileRead(address, size); }
