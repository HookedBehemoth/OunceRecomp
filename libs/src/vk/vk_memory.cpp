// The memory pools' Vulkan backing (docs/graphics/memory.md, libs/include/vk/vk_PoolClass.h).
//
// A pool's class is fixed when it is made, from its NVN flags and the role its maker declares (ClassifyPool); so is
// the CPU pointer nvnMemoryPoolMap returns:
//   - HOST_ONLY: no Vulkan memory. A GPU buffer use of it is fatal.
//   - VRAM (CPU_NO_ACCESS): DEVICE_LOCAL memory, made with the pool (shaders may reach it through a stored address only).
//   - UPLOADED: DEVICE_LOCAL memory made with the pool; the game's storage stays the CPU's copy and is read-only
//     (vk_UploadGuard.cpp): copied whole at the next submission (pages that are zero skipped), then only the ranges named by
//     memory_upload (a file read into it). The GPU must never write it: a write use is fatal (the pool's class is wrong).
//   - HOST_CACHED: HOST_VISIBLE | HOST_COHERENT | HOST_CACHED memory, mapped once and given to the game as the pool's CPU
//     address: one copy, as on the console. Seeded from the storage at creation and copied back at the pool's finalize, but for
//     a heap's pool (KeepsStorageBytes; vk::MemoryPool seals the storage in between).
//   - MAPPED: the same, in DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT memory (resizable BAR: required, memory_init).
// Nothing is watched: no submission scans or copies what the CPU may have written.
// A pool's Vulkan buffer and its place in our memory are in the pool (PoolMemory), and the buffer's device address is the pool's
// GPU address: what the game keeps in memory is what the shaders use. The buffer ends with its pool: the game ends one when the
// GPU has done with it. Only the copies from an uploaded pool's storage are ours, and its end waits for them.

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <utility>
#include <vector>

#include "host/host_Log.h"
#include "os.h"
#include "vk_barrier.h"
#include "vk_check.h"
#include "vk_fault.h"
#include "vk_internal.h"
#include "vk_lists.h"
#include "vk_pool.h"
#include "vk_pool_memory.h"
#include "vk_query.h"
#include "vk_readback.h"
#include "vk_staging.h"
#include "vk_address_map.h"

namespace vk {
namespace {

using nn::gfx::NvnMemoryPoolFlags;
using nn::gfx::PoolRole;

constexpr uint64_t kPage = 4096;
constexpr uint64_t kStagingChunk = 16ull << 20;   // (the most bytes of one copy)

constexpr VkBufferUsageFlags kPoolUsage =
    VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
    VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
    VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT |
    VK_BUFFER_USAGE_CONDITIONAL_RENDERING_BIT_EXT;

const char* const kUseNames[MU_KINDS] = {"uniform", "vertex", "index", "indirect", "storage", "storage written", "copy source",
                                         "copy destination", "fill", "texels", "condition", "task record"};
constexpr uint32_t kGpuWriteUses = (1u << MU_STORAGE_WRITTEN) | (1u << MU_COPY_DST) | (1u << MU_FILL);

[[noreturn]] void fatal_mem(const char* fmt, ...) {
    char b[768];
    va_list a;
    va_start(a, fmt);
    std::vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    logf("direct: memory: FATAL: %s", b);
    host::FlushLog();
    os_exit(88);
}

// ---- Arena sub-allocator (one per Vulkan memory class: DEVICE_LOCAL, HOST_CACHED) ----
struct ArenaBlock {
    VkDeviceMemory mem = VK_NULL_HANDLE;   // (null: a block given back to Vulkan, its slot reused)
    uint8_t* map = nullptr;
    uint64_t size = 0;
    std::map<uint64_t, uint64_t> free;
};

struct Arena {
    uint32_t mem_type = UINT32_MAX;
    uint64_t block_size = 16ull << 20;   // (a larger buffer has a block of its own. Large blocks seldom empty)
    bool mapped = false;
    std::vector<ArenaBlock> blocks;
    uint64_t live_bytes = 0, block_bytes = 0;

    bool valid() const { return mem_type != UINT32_MAX; }

    /// Room for size in the blocks there are (mu held)
    bool take(uint64_t size, uint64_t align, uint32_t& bi, uint64_t& off) {
        // (the smallest gap it fits, of all blocks)
        uint64_t best = UINT64_MAX, gap = 0;
        for (uint32_t i = 0; i < blocks.size(); i++)
            for (const auto& [o, len] : blocks[i].free)
                if (len < best && (o + align - 1) / align * align + size <= o + len) best = len, gap = o, bi = i;
        if (best == UINT64_MAX) return false;
        ArenaBlock& b = blocks[bi];
        const uint64_t end = gap + best;
        off = (gap + align - 1) / align * align;
        b.free.erase(gap);
        if (off > gap) b.free[gap] = off - gap;
        if (off + size < end) b.free[off + size] = end - (off + size);
        live_bytes += size;
        return true;
    }

    /// Another block, with room for size, not yet one of the arena's (without mu: the kernel can take a third of a second for a
    /// large one). No memory: not made
    ArenaBlock make(uint64_t size, uint64_t align) const {
        VkMemoryAllocateFlagsInfo fl{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
        fl.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.pNext = &fl;
        ai.allocationSize = std::max(block_size, (size + align - 1) / align * align);
        ai.memoryTypeIndex = mem_type;
        VkDeviceMemory m = VK_NULL_HANDLE;
        if (vkAllocateMemory(dev.device, &ai, nullptr, &m) != VK_SUCCESS) return {};
        uint8_t* ptr = nullptr;
        if (mapped) {
            void* p = nullptr;
            if (vkMapMemory(dev.device, m, 0, VK_WHOLE_SIZE, 0, &p) != VK_SUCCESS || !p) {
                vkFreeMemory(dev.device, m, nullptr);
                return {};
            }
            ptr = (uint8_t*)p;
        }
        mem_account(MO_POOL_MEM, mem_type, (int64_t)ai.allocationSize);
        return ArenaBlock{m, ptr, ai.allocationSize, {}};
    }

    /// The block is the arena's, its first bytes taken: the block's number (mu held)
    uint32_t enter(const ArenaBlock& made, uint64_t size) {
        uint32_t slot = 0;
        while (slot < blocks.size() && blocks[slot].mem) slot++;
        if (slot == blocks.size()) blocks.emplace_back();
        blocks[slot] = made;
        if (size < made.size) blocks[slot].free[size] = made.size - size;
        block_bytes += made.size;
        live_bytes += size;
        return slot;
    }

    void give(uint32_t bi, uint64_t off, uint64_t size) {
        live_bytes -= size;
        ArenaBlock& b = blocks[bi];
        auto& f = b.free;
        auto it = f.emplace(off, size).first;
        if (auto n = std::next(it); n != f.end() && it->first + it->second == n->first) it->second += n->second, f.erase(n);
        if (it != f.begin())
            if (auto p = std::prev(it); p->first + p->second == it->first) p->second += it->second, f.erase(it);
        const auto empty = [](const ArenaBlock& e) { return e.mem && e.free.size() == 1 && e.free.begin()->second == e.size; };
        // (wholly free: back to Vulkan, unmapped by the free, but for one of the usual size)
        if (empty(b) && (b.size > block_size || std::ranges::count_if(blocks, empty) > 1)) {
            vkFreeMemory(dev.device, b.mem, nullptr);
            mem_account(MO_POOL_MEM, mem_type, -(int64_t)b.size);
            block_bytes -= b.size;
            b = ArenaBlock{};
        }
    }
};

// ---- Pools ----
std::atomic<int> state{-1};
std::mutex mu;   // guards arenas, pending, uploads, and the pools' lastCopy, copying and isFirstCopyDue
std::condition_variable upload_cv;   // (with mu) a prepare's copies finished reading their pools

Arena arena_vram, arena_host_cached, arena_bar;
std::shared_mutex pools_mu;              // (taken with or without mu, never mu within it)
std::map<uint64_t, MemoryPool*> pools;   // (pools_mu) those the GPU can use, by address: the game binds and stores addresses
std::atomic<uint64_t> pools_end{0};      // (memory_pools_end)

std::vector<MemoryPool*> pending;        // (mu) uploaded pools whose first copy is due
struct CopySpan {
    MemoryPool* pool;
    uint64_t off, len;
};
std::vector<CopySpan> uploads;           // (mu) ranges of uploaded pools due (memory_upload)
std::atomic<bool> copies_due{false};     // (set with mu held) pending or uploads not empty

// the sender thread's copies: their command buffers (stage_mu)
std::mutex stage_mu;
PFN_vkCmdCopyBuffer pCopyBuffer = nullptr;
PFN_vkCmdFillBuffer pFillBuffer = nullptr;
VkCommandPool upload_pool = VK_NULL_HANDLE;
std::vector<VkCommandBuffer> upload_cbs_free;

std::atomic<uint64_t> assign_gen{1};   // another number after each change of pools: the threads' caches are of one

bool host_cached_in_video_memory = false;   // (memory_init)

Arena& arena_of(PoolClass cls, nn::gfx::PoolRole role) {
    if (cls == PoolClass::HostCached) return host_cached_in_video_memory && role != nn::gfx::PoolRole::HeapCpuStepped ? arena_bar : arena_host_cached;
    return cls == PoolClass::Mapped ? arena_bar : arena_vram;
}

uint64_t end_of(const MemoryPool& pool) { return pool.GetGpuAddress() + ((pool.GetSize() + kPage - 1) & ~(kPage - 1)); }

VkBuffer make_pool_buffer(uint64_t size) {
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = kPoolUsage;
    uint32_t fam[2];
    share_concurrent(bi, fam);
    VkBuffer b = VK_NULL_HANDLE;
    return vkCreateBuffer(dev.device, &bi, nullptr, &b) == VK_SUCCESS ? b : VK_NULL_HANDLE;
}

bool alloc_memory(MemoryPool& pool) {
    PoolMemory& m = pool.GetMemory();
    const VkBuffer buf = make_pool_buffer((pool.GetSize() + kPage - 1) & ~(kPage - 1));
    if (!buf) return false;
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(dev.device, buf, &req);
    Arena& ar = arena_of(m.poolClass, m.role);
    if (!ar.valid() || !(req.memoryTypeBits >> ar.mem_type & 1)) {
        vkDestroyBuffer(dev.device, buf, nullptr);
        return false;
    }
    const uint64_t align = std::max<uint64_t>(req.alignment, kPage);
    VkDeviceMemory memory;
    uint8_t* map;
    {
        std::unique_lock lk(mu);
        if (!ar.take(req.size, align, m.block, m.blockOffset)) {
            lk.unlock();
            const ArenaBlock made = ar.make(req.size, align);
            if (!made.mem) {
                vkDestroyBuffer(dev.device, buf, nullptr);
                return false;
            }
            lk.lock();
            m.block = ar.enter(made, req.size), m.blockOffset = 0;
        }
        memory = ar.blocks[m.block].mem, map = ar.blocks[m.block].map;
    }
    VkBufferDeviceAddressInfo da{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    da.buffer = buf;
    if (vkBindBufferMemory(dev.device, buf, memory, m.blockOffset) == VK_SUCCESS) m.address = vkGetBufferDeviceAddress(dev.device, &da);
    // (not seen once the addresses below are held, memory_init: its programs would read zeros from it)
    if (m.address && m.address < (1ull << 30)) logf("direct: memory: a pool's GPU address %#llx is below 1 GiB: an unbound buffer's to the programs", (unsigned long long)m.address);
    if (!m.address) {
        std::lock_guard lk(mu);
        ar.give(m.block, m.blockOffset, req.size);
        vkDestroyBuffer(dev.device, buf, nullptr);
        return false;
    }
    m.pBuffer = buf, m.blockSize = req.size;
    if (IsOneCopy(m.poolClass)) m.pCpu = map + m.blockOffset;
    {
        std::lock_guard plk(pools_mu);
        pools.emplace(m.address, &pool);
    }
    {   // (the pools' end, memory_pools_end)
        const uint64_t end = (m.address + req.size + (1ull << 20) - 1) & ~((1ull << 20) - 1);
        uint64_t before = pools_end.load(std::memory_order_relaxed);
        while (before < end && !pools_end.compare_exchange_weak(before, end, std::memory_order_release, std::memory_order_relaxed)) {}
    }
    assign_gen.fetch_add(1, std::memory_order_acq_rel);
    return true;
}

[[noreturn]] void fatal_use(const char* what, const MemoryPool* p, MemUse use, uint64_t gpu, uint64_t size) {
    if (!p)
        fatal_mem("%s: %s use of %#llx+%#llx", what, kUseNames[use], (unsigned long long)gpu, (unsigned long long)size);
    const PoolMemory& m = p->GetMemory();
    fatal_mem("%s: %s use of %#llx+%#llx in pool %#llx+%#llx (flags %#x, role %s by %s, class %s)", what,
              kUseNames[use], (unsigned long long)gpu, (unsigned long long)size, (unsigned long long)m.address,
              (unsigned long long)p->GetSize(), nn::util::ToUnderlying(p->GetFlags()), GetPoolRoleName(m.role), m.pMaker ? m.pMaker : "?", GetPoolClassName(m.poolClass));
}

/// The pools a thread used last, until one begins or ends
struct SpanCache {
    struct Span {
        uint64_t lo = 0, hi = 0;
        const MemoryPool* pool = nullptr;
    };
    uint64_t gen = 0;
    uint32_t next = 0;
    Span spans[8];
};
thread_local SpanCache span_cache;

/// The pool that holds all of [gpu, hi) (null: none that the GPU can use)
const MemoryPool* pool_over(uint64_t gpu, uint64_t hi) {
    SpanCache& c = span_cache;
    const uint64_t gen = assign_gen.load(std::memory_order_acquire);
    if (c.gen != gen) c = SpanCache{gen};
    for (const SpanCache::Span& s : c.spans)
        if (gpu >= s.lo && hi <= s.hi) return s.pool;
    const MemoryPool* pool = memory_pool_at(gpu);
    if (!pool || hi > end_of(*pool)) return nullptr;
    c.spans[c.next++ % std::size(c.spans)] = {pool->GetGpuAddress(), end_of(*pool), pool};
    return pool;
}

/// The pool of a use
const MemoryPool& resolve_use(MemUse use, uint64_t gpu, uint64_t size) {
    if (!size) fatal_use("an empty GPU use", nullptr, use, gpu, size);
    const MemoryPool* const pool = pool_over(gpu, gpu + size);
    if (!pool) {
        if (const MemoryPool* p = memory_pool_at(gpu)) fatal_use("a GPU use past its pool's end", p, use, gpu, size);
        fatal_use(gpu >= kStorageNumbers ? "a buffer use of storage with no GPU memory (a texture's, or a host-only pool's)" : "a GPU use of memory no pool holds",
                  nullptr, use, gpu, size);
    }
    if (pool->GetClass() == PoolClass::Uploaded && ((1u << use) & kGpuWriteUses))
        fatal_use("a GPU write of an uploaded pool (CPU-written memory the GPU only reads: its role is wrong)", pool, use, gpu, size);
    return *pool;
}

// ---- the sender's copies ----
VkCommandBuffer take_upload_cb() {   // (stage_mu held)
    if (!upload_pool) {
        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pi.queueFamilyIndex = dev.queue_family;
        if (vkCreateCommandPool(dev.device, &pi, nullptr, &upload_pool) != VK_SUCCESS) fatal_mem("failed to create the copy command pool");
        pCopyBuffer = (PFN_vkCmdCopyBuffer)vkGetDeviceProcAddr(dev.device, "vkCmdCopyBuffer");
        pFillBuffer = (PFN_vkCmdFillBuffer)vkGetDeviceProcAddr(dev.device, "vkCmdFillBuffer");
        if (!pCopyBuffer || !pFillBuffer) fatal_mem("vkCmdCopyBuffer or vkCmdFillBuffer not found");
    }
    if (!upload_cbs_free.empty()) {
        VkCommandBuffer cb = upload_cbs_free.back();
        upload_cbs_free.pop_back();
        vkResetCommandBuffer(cb, 0);
        return cb;
    }
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = upload_pool, ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, ai.commandBufferCount = 1;
    VkCommandBuffer cb = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(dev.device, &ai, &cb) != VK_SUCCESS) fatal_mem("failed to allocate a copy command buffer");
    return cb;
}

/// Each byte once: files may be read into a range again before the submission, and copies with no barrier between them must not write the same bytes twice. Every copy reads the
/// storage as it is now, so the ranges' union holds the last write's bytes.
void merge_copies(std::vector<CopySpan>& copies) {
    std::sort(copies.begin(), copies.end(), [](const CopySpan& a, const CopySpan& b) {
        return a.pool != b.pool ? std::less<MemoryPool*>{}(a.pool, b.pool) : a.off < b.off;
    });
    size_t n = 0;
    for (const CopySpan& c : copies) {
        if (n && copies[n - 1].pool == c.pool && c.off <= copies[n - 1].off + copies[n - 1].len)
            copies[n - 1].len = std::max(copies[n - 1].len, c.off + c.len - copies[n - 1].off);
        else copies[n++] = c;
    }
    copies.resize(n);
}

bool page_is_zero(const uint8_t* p, uint64_t n) {
    const uint64_t* w = (const uint64_t*)p;
    for (uint64_t i = 0; i < n / 8; i++)
        if (w[i]) return false;
    for (uint64_t i = n & ~7ull; i < n; i++)
        if (p[i]) return false;
    return true;
}

}  // namespace

bool memory_init() {
    const int s = state.load(std::memory_order_acquire);
    if (s >= 0) return s != 0;
    if (!dev.device) return false;
    static std::mutex once;
    std::lock_guard lk(once);
    if (state.load(std::memory_order_relaxed) >= 0) return state.load(std::memory_order_relaxed) != 0;
    VkMemoryRequirements req{};
    if (const VkBuffer b = make_pool_buffer(64 << 10)) {
        vkGetBufferMemoryRequirements(dev.device, b, &req);
        vkDestroyBuffer(dev.device, b, nullptr);
    }
    // DEVICE_LOCAL (one the CPU cannot see first: on a large-BAR GPU, every DEVICE_LOCAL type may be host-visible)
    for (int pass = 0; pass < 2 && !arena_vram.valid(); pass++)
        for (uint32_t i = 0; i < dev.memory.memoryTypeCount && !arena_vram.valid(); i++) {
            const VkMemoryPropertyFlags f = dev.memory.memoryTypes[i].propertyFlags;
            if ((req.memoryTypeBits >> i & 1) && (f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) && (pass || !(f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)))
                arena_vram.mem_type = i;
        }
    // HOST_VISIBLE | HOST_COHERENT | HOST_CACHED, not DEVICE_LOCAL: the CPU reads it at cached speed
    const VkMemoryPropertyFlags want_hc =
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    for (int pass = 0; pass < 2 && !arena_host_cached.valid(); pass++)
        for (uint32_t i = 0; i < dev.memory.memoryTypeCount && !arena_host_cached.valid(); i++) {
            const VkMemoryPropertyFlags f = dev.memory.memoryTypes[i].propertyFlags;
            if ((req.memoryTypeBits >> i & 1) && (f & want_hc) == want_hc && (pass || !(f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)))
                arena_host_cached.mem_type = i;
        }
    arena_host_cached.mapped = true;
    // DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT in a heap of 1 GiB or more: resizable BAR (or a UMA GPU, where every
    // heap is both), for the CPU-written pools. Required: without it the CPU's writes would need a copy into VRAM.
    {
        const VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                           VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        VkDeviceSize best = 0;
        for (uint32_t i = 0; i < dev.memory.memoryTypeCount; i++) {
            const VkMemoryType& t = dev.memory.memoryTypes[i];
            const VkDeviceSize heap = dev.memory.memoryHeaps[t.heapIndex].size;
            if ((req.memoryTypeBits >> i & 1) && (t.propertyFlags & want) == want && heap > best) arena_bar.mem_type = i, best = heap;
        }
        if (best < (1ull << 30))
            fatal_mem("%s has no large CPU-visible video memory (the largest DEVICE_LOCAL | HOST_VISIBLE heap: %llu MB). This "
                      "game needs Resizable BAR (AMD: Smart Access Memory): enable it, and Above 4G Decoding, in the PC's "
                      "firmware (UEFI/BIOS) settings", dev.props.deviceName, (unsigned long long)(best >> 20));
        arena_bar.mapped = true;
    }
    if (!arena_vram.valid() || !arena_host_cached.valid())
        fatal_mem("no Vulkan memory type for the pools (DEVICE_LOCAL %d, HOST_VISIBLE | HOST_COHERENT | HOST_CACHED %d)",
                  (int)arena_vram.mem_type, (int)arena_host_cached.mem_type);

    // NVIDIA: a compute program's loads and atomics on system memory cost many times those on video memory (Kokiri Forest
    // on an RTX 4070 laptop: 81 ms a frame, 54 of them one async compute dispatch; 16 ms with these pools in video
    // memory). The pools the CPU reads back are in the CPU-visible video memory there too: still one coherent copy. Not
    // those whose blocks the CPU steps cell by cell (PoolRole::HeapCpuStepped): a CPU read of video memory is not cached
    // (inside the Deku Tree the interactive floors' steps took 7.7 ms a call there, 36 calls a frame).
    host_cached_in_video_memory = dev.props.vendorID == 0x10DE;
    const uint32_t system_type = arena_host_cached.mem_type;
    // A storage buffer's address below 1 GiB is an unbound one's to every translated program, which reads zeros there
    // (bda_emit.h kNullEnd). NVIDIA's Windows driver gives out GPU addresses from 158 MB up (1485 pools below 1 GiB in
    // Link's house: no light, no 2D). The addresses below are taken here, by memory that is never touched and kept to
    // the end: system memory, 64 MB at a time.
    {
        constexpr VkDeviceSize kStep = 64ull << 20;
        uint32_t held = 0;
        for (;; held++) {
            if (held == 64) fatal_mem("the GPU's addresses below 1 GiB are not taken after %u blocks of 64 MB", held);
            VkMemoryAllocateFlagsInfo fl{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
            fl.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
            VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            ai.pNext = &fl, ai.allocationSize = kStep, ai.memoryTypeIndex = system_type;
            const VkBuffer b = make_pool_buffer(kStep);
            VkDeviceMemory m = VK_NULL_HANDLE;
            if (!b || vkAllocateMemory(dev.device, &ai, nullptr, &m) != VK_SUCCESS || vkBindBufferMemory(dev.device, b, m, 0) != VK_SUCCESS)
                fatal_mem("no memory to take the GPU's addresses below 1 GiB (block %u)", held);
            VkBufferDeviceAddressInfo da{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
            da.buffer = b;
            if (vkGetBufferDeviceAddress(dev.device, &da) >= (1ull << 30)) {
                vkDestroyBuffer(dev.device, b, nullptr);
                vkFreeMemory(dev.device, m, nullptr);
                break;
            }
        }
        if (held) logf("direct: memory: %u blocks of 64 MB hold the GPU's addresses below 1 GiB", held);
    }
    logf("direct: memory: pools by class: DEVICE_LOCAL type %u, HOST_CACHED type %u, mapped (BAR) type %u (flags %#x, heap %llu MB)",
         arena_vram.mem_type, arena_host_cached.mem_type, arena_bar.mem_type, dev.memory.memoryTypes[arena_bar.mem_type].propertyFlags,
         (unsigned long long)(dev.memory.memoryHeaps[dev.memory.memoryTypes[arena_bar.mem_type].heapIndex].size >> 20));
    state.store(1, std::memory_order_release);
    return true;
}

void memory_pool_create(MemoryPool& pool, const nn::gfx::PoolMaker& maker) {
    const uint32_t flags = nn::util::ToUnderlying(pool.GetFlags());
    const uint64_t size = pool.GetSize();
    uint8_t* const storage = pool.GetStorage();
    const char* const role = GetPoolRoleName(maker.role);
    const char* const by = maker.pName ? maker.pName : "?";
    if (!memory_init()) fatal_mem("a memory pool made before the device (%#llx bytes, flags %#x)", (unsigned long long)size, flags);
    const auto [cls, why] = ClassifyPool(pool.GetFlags(), maker.role);
    if (cls == PoolClass::Invalid)
        fatal_mem("no class for a pool of %#llx bytes (storage %p, flags %#x, role %s by %s): %s", (unsigned long long)size, (void*)storage,
                  flags, role, by, why);
    if (!size) fatal_mem("a pool of no bytes (flags %#x, role %s by %s)", flags, role, by);
    if ((cls == PoolClass::Uploaded || IsOneCopy(cls)) && (!storage || ((uintptr_t)storage | size) & (kPage - 1)))
        fatal_mem("a pool (storage %p, %#llx bytes, flags %#x, role %s by %s): a %s pool needs page-aligned storage", (void*)storage,
                  (unsigned long long)size, flags, role, by, GetPoolClassName(cls));
    PoolMemory& m = pool.GetMemory();
    m.poolClass = cls, m.role = maker.role, m.pMaker = maker.pName;
    if (cls != PoolClass::Vram) m.pCpu = storage;
    if (cls == PoolClass::HostOnly) {
        m.address = TakeStorageNumbers(size);
        return;
    }
    if (!alloc_memory(pool))
        fatal_mem("out of %s memory for a pool of %#llx bytes (flags %#x, role %s by %s)", GetPoolClassName(cls), (unsigned long long)size, flags, role, by);
}

void memory_pool_fill(MemoryPool& pool) {
    PoolMemory& m = pool.GetMemory();
    if (KeepsStorageBytes(m.poolClass, m.role)) std::memcpy(m.pCpu, pool.GetStorage(), (size_t)pool.GetSize());
    if (m.poolClass != PoolClass::Uploaded) return;
    std::lock_guard lk(mu);
    m.isFirstCopyDue = true;   // (its storage is read-only: vk_UploadGuard.cpp)
    pending.push_back(&pool);
    copies_due.store(true, std::memory_order_release);
}

void memory_pool_destroy(MemoryPool& pool) {
    PoolMemory& m = pool.GetMemory();
    if (!m.pBuffer) return;
    if (KeepsStorageBytes(m.poolClass, m.role)) std::memcpy(pool.GetStorage(), m.pCpu, (size_t)pool.GetSize());
    {
        std::lock_guard plk(pools_mu);
        pools.erase(m.address);
    }
    assign_gen.fetch_add(1, std::memory_order_acq_rel);
    if (m.poolClass == PoolClass::Uploaded) {
        std::unique_lock lk(mu);
        if (m.isFirstCopyDue) std::erase(pending, &pool);
        std::erase_if(uploads, [&](const CopySpan& u) { return u.pool == &pool; });
        // (a prepare may still be copying from the storage, which the game frees once this returns. The GPU's part of it is
        // unknown to the game)
        upload_cv.wait(lk, [&] { return m.copying == 0; });
        lk.unlock();
        sync_wait_value(m.lastCopy, UINT64_MAX);
    }
    vkDestroyBuffer(dev.device, m.pBuffer, nullptr);
    std::lock_guard lk(mu);
    arena_of(m.poolClass, m.role).give(m.block, m.blockOffset, m.blockSize);
}

uint64_t memory_pools_end() { return pools_end.load(std::memory_order_acquire); }

const MemoryPool* memory_pool_at(uint64_t gpu) {
    std::shared_lock lk(pools_mu);
    auto it = pools.upper_bound(gpu);
    if (it == pools.begin()) return nullptr;
    --it;
    return gpu < end_of(*it->second) ? it->second : nullptr;
}

bool memory_holds(uint64_t gpu, uint64_t size) { return size && pool_over(gpu, gpu + size) != nullptr; }

void memory_span(MemUse use, uint64_t gpu, uint64_t size, VkBuffer& buffer, VkDeviceSize& offset) {
    const MemoryPool& pool = resolve_use(use, gpu, size);
    buffer = pool.GetMemory().pBuffer, offset = gpu - pool.GetGpuAddress();
}

VkDeviceAddress memory_address(MemUse use, uint64_t gpu, uint64_t size) {
    resolve_use(use, gpu, size);
    return gpu;
}

void memory_storage(bool written, uint64_t gpu, uint64_t size) { resolve_use(written ? MU_STORAGE_WRITTEN : MU_STORAGE, gpu, size); }

BlockUse memory_block_use() {
    std::lock_guard lk(mu);
    BlockUse use;
    for (const Arena* arena : {&arena_vram, &arena_bar}) {
        use.blockBytes += (int64_t)arena->block_bytes, use.usedBytes += (int64_t)arena->live_bytes;
        for (const ArenaBlock& b : arena->blocks) {
            use.blocks += b.mem != VK_NULL_HANDLE, use.gaps += (int64_t)b.free.size();
            for (const auto& [offset, size] : b.free) use.largestGap = std::max(use.largestGap, (int64_t)size);
        }
    }
    return use;
}

bool memory_uploads_due() {
    return state.load(std::memory_order_acquire) == 1 && copies_due.load(std::memory_order_acquire);
}

VkCommandBuffer memory_prepare_submit(uint64_t timeline_value) {
    if (state.load(std::memory_order_acquire) != 1) return VK_NULL_HANDLE;
    if (!copies_due.load(std::memory_order_acquire)) return VK_NULL_HANDLE;   // (no lock: a copy named before the submit set it)

    std::vector<CopySpan> copies;
    std::vector<MemoryPool*> fills;      // (first copies: the whole buffer zeroed, then the pages that are not zero)
    std::vector<MemoryPool*> held;
    bool has_uploads = false;            // (overwrites of UPLOADED pools that prior GPU work may still read)
    {
        std::lock_guard lk(mu);
        copies_due.store(false, std::memory_order_relaxed);
        // 1. The ranges named since the last prepare
        has_uploads = !uploads.empty();
        copies.swap(uploads);
        // 2. First copies of the pools made since the last prepare (their storage read-only since)
        fills.swap(pending);
        for (MemoryPool* p : fills) {
            p->GetMemory().isFirstCopyDue = false;
            const uint8_t* src = p->GetStorage();
            for (uint64_t off = 0; off < p->GetSize(); off += kPage) {
                const uint64_t n = std::min(kPage, p->GetSize() - off);
                if (page_is_zero(src + off, n)) continue;
                if (!copies.empty() && copies.back().pool == p && copies.back().off + copies.back().len == off) copies.back().len += n;
                else copies.push_back({p, off, n});
            }
        }
        merge_copies(copies);
        for (const CopySpan& c : copies)
            if (std::find(held.begin(), held.end(), c.pool) == held.end()) held.push_back(c.pool);
        for (MemoryPool* p : fills)
            if (std::find(held.begin(), held.end(), p) == held.end()) held.push_back(p);
        for (MemoryPool* p : held) p->GetMemory().copying++;
    }
    if (copies.empty() && fills.empty()) return VK_NULL_HANDLE;
    // (a copy larger than a staging chunk is cut)
    std::vector<CopySpan> cut;
    cut.reserve(copies.size());
    for (const CopySpan& c : copies)
        for (uint64_t o = 0; o < c.len; o += kStagingChunk) cut.push_back({c.pool, c.off + o, std::min(kStagingChunk, c.len - o)});
    copies.swap(cut);

    std::vector<Staging> pieces;
    VkCommandBuffer cb = VK_NULL_HANDLE;
    {
        std::lock_guard slk(stage_mu);
        cb = take_upload_cb();
    }
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cb, &bi);
    // New pools (fills) have never been read by the GPU; only overwrites of others (has_uploads) need a
    // pre-copy WAR execution dependency (UPLOADED pools are never GPU-written, so no cache flush is needed).
    for (MemoryPool* p : fills) pFillBuffer(cb, p->GetMemory().pBuffer, 0, VK_WHOLE_SIZE, 0);
    if (has_uploads || !fills.empty()) {
        Dep pre{};
        if (has_uploads) {
            pre |= Dep{VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_2_COPY_BIT, 0, 0, 0};
        }
        if (!fills.empty()) {
            pre |= Dep{VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                       VK_ACCESS_2_TRANSFER_WRITE_BIT, 0};
        }
        record_dep(cb, pre);
    }

    std::vector<VkBufferCopy> batch;
    MemoryPool* batch_pool = nullptr;
    VkBuffer batch_from = VK_NULL_HANDLE;
    auto flush_batch = [&] {
        if (!batch.empty()) pCopyBuffer(cb, batch_from, batch_pool->GetMemory().pBuffer, (uint32_t)batch.size(), batch.data());
        batch.clear();
    };
    for (const CopySpan& c : copies) {
        const Staging s = staging_take(c.len);
        pieces.push_back(s);
        if (batch_pool != c.pool || batch_from != s.buffer) flush_batch();
        batch_pool = c.pool, batch_from = s.buffer;
        std::memcpy(s.map, c.pool->GetStorage() + c.off, (size_t)c.len);
        staging_written(s);
        batch.push_back({s.offset, c.off, c.len});
    }
    flush_batch();
    record_dep(cb, Dep{VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT,
                       VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                       VK_ACCESS_2_TRANSFER_WRITE_BIT,
                       VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT | VK_ACCESS_2_UNIFORM_READ_BIT |
                           VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT |
                           VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT,
                       0});
    vkEndCommandBuffer(cb);

    {   // (recorded: a pool may end once the batch carrying the copies completes)
        std::lock_guard lk(mu);
        for (MemoryPool* p : held) p->GetMemory().copying--, p->GetMemory().lastCopy = timeline_value;
    }
    upload_cv.notify_all();
    for (const Staging& s : pieces) staging_sent(s, timeline_value);
    readback_then(timeline_value, [cb] {
        std::lock_guard slk(stage_mu);
        upload_cbs_free.push_back(cb);
    });
    return cb;
}

void memory_upload(MemoryPool& pool, u64 offset, u64 size) {
    std::lock_guard lk(mu);
    if (pool.GetMemory().isFirstCopyDue) return;   // (it reads it all anyway)
    uploads.push_back({&pool, offset, size});
    copies_due.store(true, std::memory_order_release);
}

}  // namespace vk
