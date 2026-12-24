// The memory pools' Vulkan backing (docs/graphics/memory.md, renderer/api/nvn_pool_role.h).
//
// A pool's class is fixed when it is made, from its NVN flags and the role its maker declares (nvn_pool_classify); so is
// the CPU pointer nvnMemoryPoolMap returns:
//   - HOST_ONLY: no Vulkan memory. A GPU buffer use of it is fatal.
//   - VRAM (CPU_NO_ACCESS): DEVICE_LOCAL memory, made with the pool (shaders may reach it through a stored address only).
//   - UPLOADED: DEVICE_LOCAL memory made with the pool; the game's storage stays the CPU's copy and is read-only
//     (nvn_native.c): copied whole at the next submission (pages that are zero skipped), then only the ranges named by
//     memory_upload (a file read into it, the game's flush of it). The GPU must never write it: a write use, or an
//     invalidate, is fatal (the pool's class is wrong).
//   - HOST_CACHED: HOST_VISIBLE | HOST_COHERENT | HOST_CACHED memory, mapped once and given to the game as the pool's CPU
//     address: one copy, as on the console. Seeded from the storage at creation and copied back at the pool's finalize
//     (the runtime seals the storage in between).
//   - MAPPED: the same, in DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT memory (resizable BAR: required, memory_init).
// Nothing is watched: no submission scans or copies what the CPU may have written.
// A region (the Vulkan buffer of a pool) is entered into the shader address table (bda_emit.h) by 64 KiB granule, or by
// page where pools share a granule. It is released when its pool is finalized and every list that used it was freed,
// once the GPU completed the last submission sent by then.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "nvn_pool_role.h"
#include "os.h"
#include "vk_barrier.h"
#include "vk_check.h"
#include "vk_fault.h"
#include "vk_internal.h"
#include "vk_lists.h"
#include "vk_pool.h"
#include "vk_query.h"
#include "vk_readback.h"

namespace hsd {
void draw_table_set(uint32_t index, uint64_t value);   // (vk_draw.cpp)
uint64_t draw_table_null(uint64_t guest);
}  // namespace hsd

namespace hsd {
namespace {

using clk = std::chrono::steady_clock;

constexpr uint64_t kGuestLimit = 1ull << 39;   // (the NVN logical address space the address table reaches)
constexpr uint32_t kGranuleShift = 16, kPageShift = 12;
constexpr uint32_t kGranulePages = 1u << (kGranuleShift - kPageShift);
constexpr uint32_t kSplitFirst = (1u << (39 - kGranuleShift)) + 8, kSplits = 1u << 16;
constexpr uint64_t kPage = 1ull << kPageShift;
constexpr uint64_t kStagingChunk = 16ull << 20;   // (a submission's copies go through 16 MiB staging chunks)

constexpr VkBufferUsageFlags kRegionUsage =
    VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
    VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
    VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT;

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
    hos_log_flush();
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
    uint64_t block_size = 256ull << 20;
    bool mapped = false;
    std::vector<ArenaBlock> blocks;
    uint64_t live_bytes = 0, block_bytes = 0;

    bool valid() const { return mem_type != UINT32_MAX; }

    bool take(uint64_t size, uint64_t align, uint32_t type_bits, uint32_t& bi, uint64_t& off, uint8_t*& map_out) {
        if (!valid() || !(type_bits >> mem_type & 1)) return false;
        for (uint32_t i = 0; i < blocks.size(); i++) {
            if (!blocks[i].mem) continue;
            for (auto& [o, len] : blocks[i].free) {
                const uint64_t a = (o + align - 1) / align * align;
                if (a + size > o + len) continue;
                const uint64_t o0 = o, end = o + len;
                blocks[i].free.erase(o0);
                if (a > o0) blocks[i].free[o0] = a - o0;
                if (a + size < end) blocks[i].free[a + size] = end - (a + size);
                bi = i, off = a, map_out = blocks[i].map ? blocks[i].map + a : nullptr;
                live_bytes += size;
                return true;
            }
        }
        VkMemoryAllocateFlagsInfo fl{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
        fl.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.pNext = &fl;
        ai.allocationSize = std::max(block_size, (size + align - 1) / align * align);
        ai.memoryTypeIndex = mem_type;
        VkDeviceMemory m = VK_NULL_HANDLE;
        if (vkAllocateMemory(dev.device, &ai, nullptr, &m) != VK_SUCCESS) return false;
        uint8_t* ptr = nullptr;
        if (mapped) {
            void* p = nullptr;
            if (vkMapMemory(dev.device, m, 0, VK_WHOLE_SIZE, 0, &p) != VK_SUCCESS || !p) {
                vkFreeMemory(dev.device, m, nullptr);
                return false;
            }
            ptr = (uint8_t*)p;
        }
        mem_account(MO_POOL_MEM, mem_type, (int64_t)ai.allocationSize);
        block_bytes += ai.allocationSize;
        uint32_t slot = 0;
        while (slot < blocks.size() && blocks[slot].mem) slot++;
        if (slot == blocks.size()) blocks.emplace_back();
        blocks[slot] = ArenaBlock{m, ptr, ai.allocationSize, {}};
        if (size < ai.allocationSize) blocks[slot].free[size] = ai.allocationSize - size;
        bi = slot, off = 0, map_out = ptr;
        live_bytes += size;
        return true;
    }

    void give(uint32_t bi, uint64_t off, uint64_t size) {
        live_bytes -= size;
        ArenaBlock& b = blocks[bi];
        auto& f = b.free;
        auto it = f.emplace(off, size).first;
        if (auto n = std::next(it); n != f.end() && it->first + it->second == n->first) it->second += n->second, f.erase(n);
        if (it != f.begin())
            if (auto p = std::prev(it); p->first + p->second == it->first) p->second += it->second, f.erase(it);
        if (f.size() == 1 && f.begin()->first == 0 && f.begin()->second == b.size) {   // (wholly free: back to Vulkan, unmapped by the free)
            vkFreeMemory(dev.device, b.mem, nullptr);
            mem_account(MO_POOL_MEM, mem_type, -(int64_t)b.size);
            block_bytes -= b.size;
            b = ArenaBlock{};
        }
    }
};

// ---- Pools, regions and the address table ----
struct Region {
    uint64_t lo = 0, hi = 0;   // NVN logical range [lo, hi) (page-aligned)
    uint64_t gpu = 0;          // the pool's address (lo + gpu_off)
    uint8_t* storage = nullptr;   // the game's storage (an uploaded pool's CPU copy)
    uint64_t size = 0;
    uint32_t flags = 0;
    int cls = NVN_POOL_CLASS_INVALID;
    int role = NVN_POOL_ROLE_NONE;
    const char* by = nullptr;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceAddress address = 0;
    uint8_t* map = nullptr;    // a host-cached pool's mapping: its CPU address for the game
    uint32_t block = UINT32_MAX;
    uint64_t block_off = 0, block_size = 0;
    uint64_t gpu_off = 0;
    uint64_t pages = 0;        // its pages in the address table; 0 once its pool is gone
    bool pending = false;      // (mu) its first copy is due at the next submission
    std::atomic<int64_t> refs{0};   // lists holding it (List::mem_refs)
    bool retiring = false;     // (mu) in `retired`
    // (mu) spans of an in-flight memory_prepare_submit that still read the storage and write the buffer: retiring and
    // pool destruction wait for 0; last_use: the timeline value of the batch carrying the latest copy into it
    uint32_t uploading = 0;
    uint64_t last_use = 0;
};

struct PoolRec {
    uint64_t gpu = 0;
    uint8_t* storage = nullptr;
    uint64_t size = 0;
    uint32_t flags = 0;
    int cls = NVN_POOL_CLASS_INVALID;
    int role = NVN_POOL_ROLE_NONE;
    const char* by = nullptr;
    Region* region = nullptr;
};

struct Split {
    uint32_t index = 0;
    std::atomic<Region*> page[kGranulePages];
};

struct Retired {
    Region* r = nullptr;
    uint64_t value = 0;   // the newest timeline value sent when it lost its pool and its last list
};

struct Staging {
    VkBuffer buf = VK_NULL_HANDLE;
    Mem* mem = nullptr;
    uint8_t* map = nullptr;
    bool busy = false;
};

std::atomic<int> state{-1};
std::mutex mu;   // guards arenas, pools, pending, uploads, retired and the address table's updates
std::condition_variable upload_cv;   // (with mu) a prepare's copies finished reading their regions
uint64_t guest_bytes = 0;

Arena arena_vram, arena_host_cached, arena_bar;
std::unique_ptr<std::atomic<uintptr_t>[]> granule_region;
std::unordered_map<uint64_t, std::unique_ptr<Split>> splits;
uint32_t splits_used = 0;
std::vector<std::unique_ptr<Region>> regions_made;   // never freed (lock-free readers hold Region*)
std::vector<Retired> retired;
std::map<uint64_t, PoolRec> pools;                   // by gpu base

std::vector<Region*> pending;            // (mu) uploaded regions whose first copy is due
struct Upload {
    Region* r;
    uint64_t off, len;
};
std::vector<Upload> uploads;             // (mu) ranges of uploaded regions due (memory_upload)
std::atomic<bool> copies_due{false};     // (set with mu held) pending or uploads not empty

// the sender thread's copies: staging and command buffers (stage_mu)
std::mutex stage_mu;
PFN_vkCmdCopyBuffer pCopyBuffer = nullptr;
PFN_vkCmdFillBuffer pFillBuffer = nullptr;
VkCommandPool upload_pool = VK_NULL_HANDLE;
std::vector<VkCommandBuffer> upload_cbs_free;
std::vector<Staging> staging;

std::atomic<int64_t> st_pools_created{0}, st_pools_destroyed{0}, st_class_made[NVN_POOL_CLASSES]{}, st_class_bytes[NVN_POOL_CLASSES]{};
std::atomic<int64_t> st_regions_freed{0}, st_submits_synced{0}, st_submits_copied{0}, st_uploads{0};
std::atomic<int64_t> st_upload_bytes{0}, st_initial_bytes{0}, st_zero_pages{0};
std::atomic<int64_t> st_sync_ns{0}, st_chunks{0}, st_chunks_peak{0}, st_invalidates{0}, st_image_uses{0}, st_lock_ns{0};
std::atomic<int64_t> st_pool_buffer_uses{0};   // (buffer uses of the transient pool's range its sparse buffer serves)
std::atomic<uint64_t> assign_gen{1};

Arena& arena_of(int cls) {
    return cls == NVN_POOL_CLASS_HOST_CACHED ? arena_host_cached : cls == NVN_POOL_CLASS_MAPPED ? arena_bar : arena_vram;
}

const char* role_name(int role) { return role >= 0 && role < NVN_POOL_ROLES ? nvn_pool_role_names[role] : "?"; }
const char* class_name(int cls) { return cls >= 0 && cls < NVN_POOL_CLASSES ? nvn_pool_class_names[cls] : "?"; }

Region* region_at(uint64_t g) {
    if (g >= guest_bytes) return nullptr;
    const uintptr_t v = granule_region[g >> kGranuleShift].load(std::memory_order_acquire);
    if (!(v & 1)) return (Region*)v;
    return ((Split*)(v & ~(uintptr_t)1))->page[g >> kPageShift & (kGranulePages - 1)].load(std::memory_order_acquire);
}

PoolRec* pool_holding(uint64_t g) {   // (mu held)
    auto it = pools.upper_bound(g);
    if (it == pools.begin()) return nullptr;
    --it;
    return g >= it->first && g - it->first < it->second.size ? &it->second : nullptr;
}

VkBuffer make_region_buffer(uint64_t size) {
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = kRegionUsage | query_window_usage();
    uint32_t fam[2];
    share_concurrent(bi, fam);
    VkBuffer b = VK_NULL_HANDLE;
    return vkCreateBuffer(dev.device, &bi, nullptr, &b) == VK_SUCCESS ? b : VK_NULL_HANDLE;
}

// (debug.poolnoreuse, debug.poolpoison) A finalized one-copy pool's memory, once the GPU is done with it: kept out of the
// arena for good, or filled with kPoison and held a while, then checked before the arena may hand it out again: a byte
// that changed was written through the finalized pool's mapping (a stale CPU pointer) or by GPU work that outlived it
constexpr uint8_t kPoison = 0xCD;
struct Quarantined {
    Region* r;
    clk::time_point since;
};
std::vector<Quarantined> quarantine;   // (mu)
std::atomic<int64_t> st_poison_checked{0}, st_poison_hit{0};

void give_back(Region* r) {   // (mu held)
    if (r->block != UINT32_MAX) arena_of(r->cls).give(r->block, r->block_off, r->block_size), r->block = UINT32_MAX;
}

void poison_check(Region* r) {   // (mu held) the poisoned range before it goes back
    const uint64_t n = r->block_size;
    const uint8_t* p = arena_of(r->cls).blocks[r->block].map + r->block_off;
    uint64_t first = n, count = 0;
    for (uint64_t k = 0; k < n; k++)
        if (p[k] != kPoison) first = std::min(first, k), count++;
    st_poison_checked.fetch_add(1, std::memory_order_relaxed);
    if (!count) return;
    st_poison_hit.fetch_add(1, std::memory_order_relaxed);
    logf("direct: memory: POISON: %llu bytes of finalized pool %#llx+%#llx (class %s, role %s by %s) changed after its "
         "finalize, the first at +%#llx (pool offset %+lld): %02x %02x %02x %02x", (unsigned long long)count,
         (unsigned long long)r->gpu, (unsigned long long)r->size, class_name(r->cls), role_name(r->role), r->by ? r->by : "?",
         (unsigned long long)first, (long long)first - (long long)r->gpu_off, p[first], first + 1 < n ? p[first + 1] : 0,
         first + 2 < n ? p[first + 2] : 0, first + 3 < n ? p[first + 3] : 0);
    strict_event("a finalized pool's memory written after its finalize", "pool %#llx+%#llx by %s: %llu bytes, first at +%#llx",
                 (unsigned long long)r->gpu, (unsigned long long)r->size, r->by ? r->by : "?", (unsigned long long)count,
                 (unsigned long long)first);
}

void retired_sweep() {   // (mu held)
    static const bool noreuse = dbg(SET_DBG_POOLNOREUSE), poison = dbg(SET_DBG_POOLPOISON);
    const auto now = clk::now();
    for (size_t i = 0; i < quarantine.size();) {   // (2 s: well past the frames in flight and the game's own reuse)
        if (now - quarantine[i].since < std::chrono::seconds(2)) {
            i++;
            continue;
        }
        Region* r = quarantine[i].r;
        poison_check(r);
        give_back(r);
        quarantine[i] = quarantine.back();
        quarantine.pop_back();
    }
    const uint64_t done = sync_completed();
    for (size_t i = 0; i < retired.size();) {
        Region* r = retired[i].r;
        if (r->uploading || done < std::max(retired[i].value, r->last_use)) {
            i++;
            continue;
        }
        if (r->buffer) vkDestroyBuffer(dev.device, r->buffer, nullptr), r->buffer = VK_NULL_HANDLE;
        const bool one_copy = nvn_pool_class_one_copy(r->cls) && r->block != UINT32_MAX;
        if (one_copy && noreuse) {
            // (kept: its range stays taken and its block stays mapped)
        } else if (one_copy && poison) {
            std::memset(arena_of(r->cls).blocks[r->block].map + r->block_off, kPoison, (size_t)r->block_size);
            quarantine.push_back({r, now});
        } else {
            give_back(r);
        }
        r->map = nullptr;
        st_regions_freed.fetch_add(1, std::memory_order_relaxed);
        retired[i] = retired.back();
        retired.pop_back();
    }
}

/// A region with no pages left and no list holding it retires: its memory goes once the GPU completed every submission
/// sent until now (a list is freed only after its last submission was sent)
void retire_if_unused(Region* r) {   // (mu held)
    if (r->pages || r->retiring || r->refs.load(std::memory_order_acquire)) return;
    r->retiring = true;
    retired.push_back({r, sync_pushed()});
}

void region_lose(Region* from, uint64_t pages) {   // (mu held)
    if (!from || !from->pages) return;
    // (HOOKSHOT_GPU_FAULT: pages taken from a region a list still holds: that list's work, perhaps pending, reads the
    // address table's new entries for them. Counted, the first 8 logged)
    if (fault_on() && from->refs.load(std::memory_order_relaxed) > 0) {
        static std::atomic<int64_t> n{0};
        if (n.fetch_add(1, std::memory_order_relaxed) < 8)
            logf("direct: memory: %llu pages of region %#llx..%#llx (%s) rewritten while %lld lists hold it, at present %llu (timeline %llu "
                 "sent, %llu done)", (unsigned long long)pages, (unsigned long long)from->lo, (unsigned long long)from->hi,
                 role_name(from->role), (long long)from->refs.load(), (unsigned long long)present_count(), (unsigned long long)sync_pushed(),
                 (unsigned long long)sync_completed());
    }
    from->pages -= std::min(from->pages, pages);
    retire_if_unused(from);
}

void region_assign(Region* r, uint64_t lo, uint64_t hi) {   // (mu held)
    assign_gen.fetch_add(1, std::memory_order_acq_rel);
    const uint64_t gsize = 1ull << kGranuleShift;
    for (uint64_t k = lo >> kGranuleShift; k <= (hi - 1) >> kGranuleShift; k++) {
        const uint64_t g0 = k << kGranuleShift, a = std::max(lo, g0), b = std::min(hi, g0 + gsize);
        const uint64_t distance = r ? r->address - r->lo : draw_table_null(g0);
        const uintptr_t v = granule_region[k].load(std::memory_order_relaxed);
        if (a == g0 && b == g0 + gsize) {
            if (v & 1) {
                Split* s = (Split*)(v & ~(uintptr_t)1);
                for (auto& p : s->page)
                    if (Region* o = p.load(std::memory_order_relaxed); o != r) region_lose(o, 1);
            } else if ((Region*)v != r) {
                region_lose((Region*)v, kGranulePages);
            }
            draw_table_set((uint32_t)k, distance);
            granule_region[k].store((uintptr_t)r, std::memory_order_release);
            continue;
        }
        Split* s = nullptr;
        if (auto it = splits.find(k); it != splits.end()) {
            s = it->second.get();
        } else {
            if (splits_used >= kSplits) fatal_mem("exhausted %u split granules in the address table", kSplits);
            auto made = std::make_unique<Split>();
            made->index = kSplitFirst + 16 * splits_used++;
            for (auto& p : made->page) p.store(nullptr, std::memory_order_relaxed);
            s = made.get();
            splits.emplace(k, std::move(made));
        }
        if (!(v & 1)) {
            Region* w = (Region*)v;
            for (uint32_t i = 0; i < kGranulePages; i++) {
                s->page[i].store(w, std::memory_order_relaxed);
                draw_table_set(s->index + i, w ? w->address - w->lo : draw_table_null(g0));
            }
        }
        for (uint64_t q = a; q < b; q += kPage) {
            const uint32_t i = (uint32_t)(q >> kPageShift & (kGranulePages - 1));
            Region* old = s->page[i].load(std::memory_order_relaxed);
            if (old != r) region_lose(old, 1);
            draw_table_set(s->index + i, distance);
            s->page[i].store(r, std::memory_order_release);
        }
        draw_table_set((uint32_t)k, (uint64_t)s->index << 1 | 1);
        granule_region[k].store((uintptr_t)s | 1, std::memory_order_release);
    }
}

Region* alloc_region(const PoolRec& p) {   // (mu held)
    const uint64_t lo = p.gpu & ~(kPage - 1);
    const uint64_t hi = (p.gpu + p.size + kPage - 1) & ~(kPage - 1);
    const uint64_t span = hi - lo;
    const VkBuffer buf = make_region_buffer(span);
    if (!buf) return nullptr;
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(dev.device, buf, &req);
    Arena& ar = arena_of(p.cls);
    uint32_t bi = UINT32_MAX;
    uint64_t off = 0;
    uint8_t* map = nullptr;
    if (!ar.take(req.size, std::max<uint64_t>(req.alignment, kPage), req.memoryTypeBits, bi, off, map)) {
        vkDestroyBuffer(dev.device, buf, nullptr);
        return nullptr;
    }
    if (vkBindBufferMemory(dev.device, buf, ar.blocks[bi].mem, off) != VK_SUCCESS) {
        ar.give(bi, off, req.size);
        vkDestroyBuffer(dev.device, buf, nullptr);
        return nullptr;
    }
    VkBufferDeviceAddressInfo da{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    da.buffer = buf;
    const VkDeviceAddress addr = vkGetBufferDeviceAddress(dev.device, &da);
    if (!addr) {
        ar.give(bi, off, req.size);
        vkDestroyBuffer(dev.device, buf, nullptr);
        return nullptr;
    }
    regions_made.push_back(std::make_unique<Region>());
    Region* r = regions_made.back().get();
    r->lo = lo, r->hi = hi, r->gpu = p.gpu, r->storage = p.storage, r->size = p.size, r->flags = p.flags, r->cls = p.cls;
    r->role = p.role, r->by = p.by, r->gpu_off = p.gpu - lo;
    r->buffer = buf, r->address = addr, r->map = map;
    r->block = bi, r->block_off = off, r->block_size = req.size;
    r->pages = span >> kPageShift;
    region_assign(r, lo, hi);
    st_class_made[p.cls].fetch_add(1, std::memory_order_relaxed);
    return r;
}

void pending_remove(Region* r) {   // (mu held) a region whose pool is gone: no copy into it any more
    if (r->pending) pending.erase(std::find(pending.begin(), pending.end(), r)), r->pending = false;
    uploads.erase(std::remove_if(uploads.begin(), uploads.end(), [r](const Upload& u) { return u.r == r; }), uploads.end());
}

Region* materialize_locked(PoolRec& p) {   // (mu held)
    if (p.region) return p.region;
    Region* r = alloc_region(p);
    if (!r)
        fatal_mem("out of %s memory for pool %#llx+%#llx (flags %#x, role %s by %s)", class_name(p.cls),
                  (unsigned long long)p.gpu, (unsigned long long)p.size, p.flags, role_name(p.role), p.by ? p.by : "?");
    if (p.cls == NVN_POOL_CLASS_UPLOADED) {   // (its storage is read-only from now on: nvn_native.c)
        r->pending = true;
        pending.push_back(r);
        copies_due.store(true, std::memory_order_release);
    }
    p.region = r;
    return r;
}

[[noreturn]] void fatal_use(const char* what, const PoolRec* p, List* l, MemUse use, uint64_t gpu, uint64_t size) {
    if (!p)
        fatal_mem("%s: %s use of %#llx+%#llx outside every memory pool (list lr %#llx)", what, kUseNames[use],
                  (unsigned long long)gpu, (unsigned long long)size, l ? (unsigned long long)l->info.lr : 0ull);
    fatal_mem("%s: %s use of %#llx+%#llx in pool %#llx+%#llx (flags %#x, role %s by %s, class %s; list lr %#llx)", what,
              kUseNames[use], (unsigned long long)gpu, (unsigned long long)size, (unsigned long long)p->gpu,
              (unsigned long long)p->size, p->flags, role_name(p->role), p->by ? p->by : "?", class_name(p->cls),
              l ? (unsigned long long)l->info.lr : 0ull);
}

struct SpanCache {
    uint64_t gen = 0, lo = 0, hi = 0;
    Region* r = nullptr;
};
thread_local SpanCache span_cache;

Region* region_over(uint64_t gpu, uint64_t hi) {
    SpanCache& c = span_cache;
    const uint64_t gen = assign_gen.load(std::memory_order_acquire);
    if (c.gen == gen && gpu >= c.lo && hi <= c.hi) return c.r;
    Region* r = region_at(gpu);
    if (!r || hi > r->hi || ((hi - 1) >> kPageShift != gpu >> kPageShift && region_at(hi - 1) != r)) return nullptr;
    if (!(granule_region[gpu >> kGranuleShift].load(std::memory_order_acquire) & 1)) {
        const uint64_t g0 = gpu >> kGranuleShift << kGranuleShift;
        c.gen = gen, c.lo = std::max<uint64_t>(g0, r->lo), c.hi = std::min<uint64_t>(g0 + (1ull << kGranuleShift), r->hi), c.r = r;
    }
    return r;
}

Region* resolve_use(List* l, MemUse use, uint64_t gpu, uint64_t size) {
    if (!size) return nullptr;
    if (gpu >= guest_bytes || size > guest_bytes - gpu) {
        // (a storage buffer in the transient pool's range (OoT's tile light data): its programs reach it through the
        // pool's sparse buffer, by the virtual range the draws push (vk_vma.cpp), so the writer and the reader share it)
        if ((use == MU_STORAGE || use == MU_STORAGE_WRITTEN) && mem_pool_buffer_use(gpu, size)) {
            if (st_pool_buffer_uses.fetch_add(1, std::memory_order_relaxed) < 4)
                logf("direct: memory: %s use of %#llx+%#llx: render-target storage, served by the transient pool's buffer (list lr %#llx)",
                     kUseNames[use], (unsigned long long)gpu, (unsigned long long)size, l ? (unsigned long long)l->info.lr : 0ull);
            return nullptr;
        }
        // (any other use of a virtual pool's range: render-target storage, the host's images, Stage 4. Not served:
        // counted, named in the log, a strict event)
        if (st_image_uses.fetch_add(1, std::memory_order_relaxed) < 8)
            logf("direct: memory: %s use of %#llx+%#llx: render-target storage, no buffer (list lr %#llx)", kUseNames[use],
                 (unsigned long long)gpu, (unsigned long long)size, l ? (unsigned long long)l->info.lr : 0ull);
        strict_event("a buffer use of render-target storage", "%s %#llx+%#llx", kUseNames[use], (unsigned long long)gpu,
                     (unsigned long long)size);
        return nullptr;
    }
    const uint64_t hi = gpu + size;
    Region* r = region_over(gpu, hi);
    if (!r) {
        std::lock_guard lk(mu);
        PoolRec* p = pool_holding(gpu);
        if (!p) fatal_use("a GPU use of memory no pool holds", nullptr, l, use, gpu, size);
        if (hi > p->gpu + p->size) fatal_use("a GPU use past its pool's end", p, l, use, gpu, size);
        if (p->cls == NVN_POOL_CLASS_HOST_ONLY) fatal_use("a GPU use of a host-only pool", p, l, use, gpu, size);
        r = materialize_locked(*p);
        // (a use the region it resolved to does not hold whole: its buffer range would end past the region's buffer, into
        // the block's next region or an alignment gap. Skipped, the first 8 logged)
        if (r && (gpu < r->lo || hi > r->hi)) {
            static std::atomic<int64_t> n{0};
            if (n.fetch_add(1, std::memory_order_relaxed) < 8)
                logf("direct: memory: %s use of %#llx+%#llx past its region %#llx..%#llx (pool %#llx+%#llx, list lr %#llx) at present %llu: "
                     "skipped", kUseNames[use], (unsigned long long)gpu, (unsigned long long)size, (unsigned long long)r->lo,
                     (unsigned long long)r->hi, (unsigned long long)p->gpu, (unsigned long long)p->size, l ? (unsigned long long)l->info.lr : 0ull,
                     (unsigned long long)present_count());
            return nullptr;
        }
    }
    if (r->cls == NVN_POOL_CLASS_UPLOADED && ((1u << use) & kGpuWriteUses)) {
        PoolRec p{r->gpu, r->storage, r->size, r->flags, r->cls, r->role, r->by, r};
        fatal_use("a GPU write of an uploaded pool (CPU-written memory the GPU only reads: its role is wrong)", &p, l, use, gpu, size);
    }
    if (l && l->mem_last != r) {
        l->mem_last = r;
        if (l->mem_refs.insert(r).second) r->refs.fetch_add(1, std::memory_order_acq_rel);
    }
    return r;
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

int64_t take_staging_chunk() {   // (stage_mu held)
    int idle = 0;
    for (size_t i = 0; i < staging.size(); i++)
        if (staging[i].buf && !staging[i].busy && ++idle > 4) {
            mem_buffer_free(staging[i].buf, staging[i].mem);
            staging[i] = Staging{};
            st_chunks.fetch_sub(1, std::memory_order_relaxed);
        }
    for (size_t i = 0; i < staging.size(); i++)
        if (staging[i].buf && !staging[i].busy) return staging[i].busy = true, (int64_t)i;
    VkBuffer buf = VK_NULL_HANDLE;
    Mem* mem = nullptr;
    void* map = nullptr;
    if (!mem_buffer(kStagingChunk, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, buf, mem, &map, MO_UPLOAD) || !map)
        fatal_mem("out of staging memory");
    const int64_t n = st_chunks.fetch_add(1, std::memory_order_relaxed) + 1;
    for (int64_t p = st_chunks_peak.load(); n > p && !st_chunks_peak.compare_exchange_weak(p, n);) {}
    for (size_t i = 0; i < staging.size(); i++)
        if (!staging[i].buf) return staging[i] = {buf, mem, (uint8_t*)map, true}, (int64_t)i;
    staging.push_back({buf, mem, (uint8_t*)map, true});
    return (int64_t)staging.size() - 1;
}

/// One copy: len bytes at pool offset off, from the pool's storage into its buffer
struct CopySpan {
    Region* r;
    uint64_t off, len;
};

/// Each byte once: the game may flush a range again before the submission (model_bounds_get flushes a model's whole buffer
/// at each call), and copies with no barrier between them must not write the same bytes twice. Every copy reads the
/// storage as it is now, so the ranges' union holds the last write's bytes.
void merge_copies(std::vector<CopySpan>& copies) {
    std::sort(copies.begin(), copies.end(), [](const CopySpan& a, const CopySpan& b) {
        return a.r != b.r ? std::less<Region*>{}(a.r, b.r) : a.off < b.off;
    });
    size_t n = 0;
    for (const CopySpan& c : copies) {
        if (n && copies[n - 1].r == c.r && c.off <= copies[n - 1].off + copies[n - 1].len)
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
    guest_bytes = std::min<uint64_t>(nvn_gpu_address_limit(), kGuestLimit);
    if (!guest_bytes) fatal_mem("the host's nvn_address_limit is 0");

    VkMemoryRequirements req{};
    if (const VkBuffer b = make_region_buffer(64 << 10)) {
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
    arena_vram.block_size = 256ull << 20;
    // HOST_VISIBLE | HOST_COHERENT | HOST_CACHED, not DEVICE_LOCAL: the CPU reads it at cached speed
    const VkMemoryPropertyFlags want_hc =
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    for (int pass = 0; pass < 2 && !arena_host_cached.valid(); pass++)
        for (uint32_t i = 0; i < dev.memory.memoryTypeCount && !arena_host_cached.valid(); i++) {
            const VkMemoryPropertyFlags f = dev.memory.memoryTypes[i].propertyFlags;
            if ((req.memoryTypeBits >> i & 1) && (f & want_hc) == want_hc && (pass || !(f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)))
                arena_host_cached.mem_type = i;
        }
    arena_host_cached.block_size = 64ull << 20;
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
        arena_bar.block_size = 64ull << 20;
        arena_bar.mapped = true;
    }
    if (!arena_vram.valid() || !arena_host_cached.valid())
        fatal_mem("no Vulkan memory type for the pools (DEVICE_LOCAL %d, HOST_VISIBLE | HOST_COHERENT | HOST_CACHED %d)",
                  (int)arena_vram.mem_type, (int)arena_host_cached.mem_type);

    granule_region.reset(new std::atomic<uintptr_t>[(guest_bytes >> kGranuleShift) + 1]);
    for (uint64_t j = 0; j <= guest_bytes >> kGranuleShift; j++) granule_region[j].store(0, std::memory_order_relaxed);
    logf("direct: memory: pools by class: DEVICE_LOCAL type %u, HOST_CACHED type %u, mapped (BAR) type %u (flags %#x, heap %llu MB)",
         arena_vram.mem_type, arena_host_cached.mem_type, arena_bar.mem_type, dev.memory.memoryTypes[arena_bar.mem_type].propertyFlags,
         (unsigned long long)(dev.memory.memoryHeaps[dev.memory.memoryTypes[arena_bar.mem_type].heapIndex].size >> 20));
    state.store(1, std::memory_order_release);
    return true;
}

void* memory_pool_create(uint64_t gpu, void* storage_in, uint64_t size, uint32_t flags, int role, const char* by, int* cls_out) {
    if (!memory_init()) fatal_mem("a memory pool made before the device (pool %#llx+%#llx flags %#x)", (unsigned long long)gpu,
                                  (unsigned long long)size, flags);
    uint8_t* const storage = (uint8_t*)storage_in;
    const char* why = "";
    const int cls = nvn_pool_classify(flags, role, &why);
    if (cls == NVN_POOL_CLASS_INVALID)
        fatal_mem("no class for pool %#llx+%#llx (storage %p, flags %#x, role %s by %s): %s", (unsigned long long)gpu,
                  (unsigned long long)size, (void*)storage, flags, role_name(role), by ? by : "?", why);
    if (!size || gpu >= guest_bytes || size > guest_bytes - gpu)
        fatal_mem("pool %#llx+%#llx outside the NVN address space (%#llx)", (unsigned long long)gpu, (unsigned long long)size,
                  (unsigned long long)guest_bytes);
    if ((cls == NVN_POOL_CLASS_UPLOADED || nvn_pool_class_one_copy(cls)) &&
        (!storage || ((uintptr_t)storage | size) & (kPage - 1)))
        fatal_mem("pool %#llx (storage %p, %#llx bytes, flags %#x, role %s by %s): a %s pool needs page-aligned storage",
                  (unsigned long long)gpu, (void*)storage, (unsigned long long)size, flags, role_name(role), by ? by : "?",
                  class_name(cls));
    std::lock_guard lk(mu);
    retired_sweep();
    if (pools.count(gpu)) fatal_mem("pool %#llx made twice", (unsigned long long)gpu);
    PoolRec& p = pools[gpu];
    p = PoolRec{gpu, storage, size, flags, cls, role, by, nullptr};
    st_pools_created.fetch_add(1, std::memory_order_relaxed);
    st_class_bytes[cls].fetch_add((int64_t)size, std::memory_order_relaxed);
    if (cls_out) *cls_out = cls;
    switch (cls) {
    case NVN_POOL_CLASS_HOST_ONLY: return storage;
    case NVN_POOL_CLASS_VRAM: materialize_locked(p); return nullptr;   // (shaders may reach it by a stored address only)
    case NVN_POOL_CLASS_UPLOADED: materialize_locked(p); return storage;
    default: {
        Region* r = materialize_locked(p);
        std::memcpy(r->map + r->gpu_off, storage, (size_t)size);   // (the CPU's bytes until now: the storage is retired next)
        return r->map + r->gpu_off;
    }
    }
}

void memory_pool_destroy(uint64_t gpu, uint64_t size) {
    if (state.load(std::memory_order_acquire) != 1) return;
    std::unique_lock lk(mu);
    retired_sweep();
    auto it = pools.find(gpu);
    if (it == pools.end()) fatal_mem("finalize of pool %#llx+%#llx, which is not registered", (unsigned long long)gpu, (unsigned long long)size);
    Region* const r = it->second.region;
    st_class_bytes[it->second.cls].fetch_sub((int64_t)it->second.size, std::memory_order_relaxed);
    if (r) {
        if (nvn_pool_class_one_copy(r->cls)) std::memcpy(r->storage, r->map + r->gpu_off, (size_t)r->size);
        pending_remove(r);
        region_assign(nullptr, r->lo, r->hi);
    }
    pools.erase(it);
    st_pools_destroyed.fetch_add(1, std::memory_order_relaxed);
    // (an in-flight prepare may still be copying from the storage, which the game frees once this returns)
    if (r) upload_cv.wait(lk, [r] { return r->uploading == 0; });
}

void memory_invalidate(uint64_t gpu, uint64_t size) {
    if (!size) return;
    st_invalidates.fetch_add(1, std::memory_order_relaxed);
    std::lock_guard lk(mu);
    const PoolRec* p = pool_holding(gpu);
    if (!p) fatal_mem("invalidate of %#llx+%#llx, in no memory pool", (unsigned long long)gpu, (unsigned long long)size);
    if (p->cls == NVN_POOL_CLASS_HOST_ONLY || nvn_pool_class_one_copy(p->cls)) return;   // (the CPU's and the GPU's bytes are the same)
    fatal_mem("invalidate of %#llx+%#llx in pool %#llx+%#llx (flags %#x, role %s by %s, class %s): the CPU reads what the GPU "
              "wrote in memory that class keeps from it (its role is wrong)", (unsigned long long)gpu, (unsigned long long)size,
              (unsigned long long)p->gpu, (unsigned long long)p->size, p->flags, role_name(p->role), p->by ? p->by : "?",
              class_name(p->cls));
}

bool memory_in_region(uint64_t gpu) { return state.load(std::memory_order_acquire) == 1 && region_at(gpu) != nullptr; }

bool memory_holds(uint64_t gpu, uint64_t size) {
    if (!size || state.load(std::memory_order_acquire) != 1 || gpu >= guest_bytes || size > guest_bytes - gpu) return false;
    const uint64_t hi = gpu + size;
    if (Region* r = region_at(gpu); r && hi <= r->hi && region_at(hi - 1) == r) return true;
    std::lock_guard lk(mu);
    PoolRec* p = pool_holding(gpu);
    if (!p || hi > p->gpu + p->size || p->cls == NVN_POOL_CLASS_HOST_ONLY) return false;
    materialize_locked(*p);
    return true;
}

bool memory_span(List* l, MemUse use, uint64_t gpu, uint64_t size, VkBuffer& buffer, VkDeviceSize& offset) {
    Region* r = resolve_use(l, use, gpu, size);
    if (!r) return false;
    buffer = r->buffer, offset = gpu - r->lo;
    return true;
}

bool memory_address(List* l, MemUse use, uint64_t gpu, uint64_t size, VkDeviceAddress& a) {
    Region* r = resolve_use(l, use, gpu, size);
    if (!r) return false;
    a = r->address + (gpu - r->lo);
    return true;
}

void memory_list_free(List* l) {
    if (l->mem_refs.empty()) return;
    std::lock_guard lk(mu);
    for (void* v : l->mem_refs) {
        Region* r = (Region*)v;
        if (r->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) retire_if_unused(r);
    }
    l->mem_refs.clear();
    l->mem_last = nullptr;
}

bool memory_pool_of(uint64_t addr, uint64_t& base, uint64_t& size, uint32_t& flags, bool& in_vram) {
    std::lock_guard lk(mu);
    const PoolRec* p = pool_holding(addr);
    if (!p) return false;
    base = p->gpu, size = p->size, flags = p->flags;
    in_vram = p->cls == NVN_POOL_CLASS_VRAM || p->cls == NVN_POOL_CLASS_UPLOADED || p->cls == NVN_POOL_CLASS_MAPPED;
    return true;
}

bool memory_one_copy(uint64_t gpu, uint64_t size) {
    std::lock_guard lk(mu);
    const PoolRec* p = pool_holding(gpu);
    return p && nvn_pool_class_one_copy(p->cls) && gpu - p->gpu + size <= p->size;
}

bool memory_uploads_due() {
    return state.load(std::memory_order_acquire) == 1 && copies_due.load(std::memory_order_acquire);
}

VkCommandBuffer memory_prepare_submit(uint64_t timeline_value) {
    if (state.load(std::memory_order_acquire) != 1) return VK_NULL_HANDLE;
    st_submits_synced.fetch_add(1, std::memory_order_relaxed);
    if (!copies_due.load(std::memory_order_acquire)) return VK_NULL_HANDLE;   // (no lock: a copy named before the submit set it)
    const auto t0 = clk::now();

    std::vector<CopySpan> copies;
    std::vector<Region*> fills;          // (first copies: the whole buffer zeroed, then the pages that are not zero)
    std::vector<Region*> held;
    bool has_uploads = false;            // (overwrites of existing UPLOADED regions that prior GPU work may still read)
    {
        std::lock_guard lk(mu);
        st_lock_ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count(), std::memory_order_relaxed);
        copies_due.store(false, std::memory_order_relaxed);
        // 1. The ranges named since the last prepare
        has_uploads = !uploads.empty();
        for (const Upload& u : uploads) copies.push_back({u.r, u.off, u.len});
        st_uploads.fetch_add((int64_t)uploads.size(), std::memory_order_relaxed);
        uploads.clear();
        // 2. First copies of the pools made since the last prepare (their storage read-only since)
        for (Region* r : pending) {
            r->pending = false;
            fills.push_back(r);
        }
        pending.clear();
        for (Region* r : fills) {
            const uint8_t* src = r->storage;
            for (uint64_t off = 0; off < r->size; off += kPage) {
                const uint64_t n = std::min(kPage, r->size - off);
                if (page_is_zero(src + off, n)) {
                    st_zero_pages.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                if (!copies.empty() && copies.back().r == r && copies.back().off + copies.back().len == off) copies.back().len += n;
                else copies.push_back({r, off, n});
            }
            st_initial_bytes.fetch_add((int64_t)r->size, std::memory_order_relaxed);
        }
        merge_copies(copies);
        for (const CopySpan& c : copies)
            if (std::find(held.begin(), held.end(), c.r) == held.end()) held.push_back(c.r);
        for (Region* r : fills)
            if (std::find(held.begin(), held.end(), r) == held.end()) held.push_back(r);
        for (Region* r : held) r->uploading++;
    }
    if (copies.empty() && fills.empty()) {
        st_sync_ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count(), std::memory_order_relaxed);
        return VK_NULL_HANDLE;
    }
    // (a copy larger than a staging chunk is cut)
    std::vector<CopySpan> cut;
    cut.reserve(copies.size());
    for (const CopySpan& c : copies)
        for (uint64_t o = 0; o < c.len; o += kStagingChunk) cut.push_back({c.r, c.off + o, std::min(kStagingChunk, c.len - o)});
    copies.swap(cut);

    std::vector<int64_t> held_chunks;
    VkCommandBuffer cb = VK_NULL_HANDLE;
    {
        std::lock_guard slk(stage_mu);
        cb = take_upload_cb();
    }
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cb, &bi);
    // Brand-new regions (fills) have never been read by the GPU; only existing-region overwrites (has_uploads) need a
    // pre-copy WAR execution dependency (UPLOADED pools are never GPU-written, so no cache flush is needed).
    for (Region* r : fills) pFillBuffer(cb, r->buffer, 0, VK_WHOLE_SIZE, 0);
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

    int64_t cur_chunk = -1;
    uint64_t cur_used = 0, total = 0;
    std::vector<VkBufferCopy> batch;
    Region* batch_r = nullptr;
    auto flush_batch = [&] {
        if (batch.empty()) return;
        std::lock_guard slk(stage_mu);
        mem_flush(staging[cur_chunk].mem);
        pCopyBuffer(cb, staging[cur_chunk].buf, batch_r->buffer, (uint32_t)batch.size(), batch.data());
        batch.clear();
    };
    for (const CopySpan& c : copies) {
        if (cur_chunk < 0 || cur_used + c.len > kStagingChunk) {
            flush_batch();
            std::lock_guard slk(stage_mu);
            cur_chunk = take_staging_chunk();
            held_chunks.push_back(cur_chunk);
            cur_used = 0;
        }
        if (batch_r && batch_r != c.r) flush_batch();
        batch_r = c.r;
        uint8_t* dst = nullptr;
        {
            std::lock_guard slk(stage_mu);
            dst = staging[cur_chunk].map + cur_used;
        }
        std::memcpy(dst, c.r->storage + c.off, (size_t)c.len);
        batch.push_back({cur_used, c.r->gpu_off + c.off, c.len});
        cur_used += c.len;
        total += c.len;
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

    st_submits_copied.fetch_add(1, std::memory_order_relaxed);
    st_upload_bytes.fetch_add((int64_t)total, std::memory_order_relaxed);
    st_sync_ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count(), std::memory_order_relaxed);
    {   // (recorded: the regions may retire once the batch carrying the copies completes)
        std::lock_guard lk(mu);
        for (Region* r : held) r->uploading--, r->last_use = std::max(r->last_use, timeline_value);
    }
    upload_cv.notify_all();
    readback_then(timeline_value, [cb, chunks = std::move(held_chunks)]() mutable {
        std::lock_guard slk(stage_mu);
        upload_cbs_free.push_back(cb);
        for (int64_t c : chunks) staging[c].busy = false;
    });
    return cb;
}

void memory_upload(uint64_t gpu, uint64_t size) {
    if (!size || state.load(std::memory_order_acquire) != 1) return;
    std::lock_guard lk(mu);
    PoolRec* p = pool_holding(gpu);
    if (!p || p->cls != NVN_POOL_CLASS_UPLOADED || !p->region) return;   // (the other classes: one copy, or no GPU copy)
    const uint64_t off = gpu - p->gpu, len = std::min(size, p->size - off);
    if (p->region->pending) return;   // (a first copy due reads it all anyway)
    uploads.push_back({p->region, off, len});
    copies_due.store(true, std::memory_order_release);
}

void memory_storage_bytes(int64_t live[2], int64_t resident[2]) {
    live[0] = live[1] = resident[0] = resident[1] = 0;
    if (state.load(std::memory_order_acquire) != 1) return;
    std::vector<std::pair<uint8_t*, uint64_t>> spans[2];
    {
        std::lock_guard lk(mu);
        for (const auto& [gpu, p] : pools) {
            const int k = p.cls == NVN_POOL_CLASS_UPLOADED ? 0 : p.cls == NVN_POOL_CLASS_HOST_ONLY ? 1 : -1;
            if (k < 0 || !p.storage) continue;
            live[k] += (int64_t)p.size;
            spans[k].push_back({p.storage, p.size});
        }
    }
    std::vector<uint8_t> v;
    for (int k = 0; k < 2; k++)
        for (auto [s, n] : spans[k]) {   // (whole pages inside the storage; a pool freed meanwhile answers nothing)
            const uintptr_t lo = ((uintptr_t)s + 4095) & ~(uintptr_t)4095, hi = ((uintptr_t)s + n) & ~(uintptr_t)4095;
            if (hi <= lo) continue;
            v.resize((hi - lo) >> 12);
            if (os_mem_resident((const void*)lo, hi - lo, v.data()) != 0) continue;
            for (uint8_t b : v) resident[k] += (b & 1) ? 4096 : 0;
        }
}

void memory_stats(char* out, size_t cap) {
    if (state.load(std::memory_order_acquire) != 1) {
        std::snprintf(out, cap, "memory: off");
        return;
    }
    std::lock_guard lk(mu);
    retired_sweep();
    auto mb = [](int64_t b) { return (long long)(b >> 20); };
    std::snprintf(out, cap,
                  "memory: pools %lld made, %lld finalized, %zu live; MB live by class: host-only %lld, vram %lld, uploaded %lld, "
                  "host-cached %lld, mapped %lld; regions made: vram %lld, uploaded %lld, host-cached %lld, mapped %lld, freed %lld "
                  "(%zu retiring); arenas: DEVICE_LOCAL %lld MB in use of %lld, HOST_CACHED %lld of %lld, BAR %lld of %lld; sync: "
                  "%lld submits (%lld with copies), %lld uploads, %lld MB copied (%lld MB first copies, %lld zero pages skipped), "
                  "%.1f ms (%.1f ms waiting for the pools' lock); staging %lld chunks (%lld at most); %lld invalidates; %lld "
                  "buffer uses of render-target storage not served, %lld served by the transient pool's buffer; finalized one-copy ranges poisoned and checked %lld, written after their "
                  "finalize %lld, quarantined now %zu",
                  (long long)st_pools_created.load(), (long long)st_pools_destroyed.load(), pools.size(),
                  mb(st_class_bytes[NVN_POOL_CLASS_HOST_ONLY].load()), mb(st_class_bytes[NVN_POOL_CLASS_VRAM].load()),
                  mb(st_class_bytes[NVN_POOL_CLASS_UPLOADED].load()), mb(st_class_bytes[NVN_POOL_CLASS_HOST_CACHED].load()),
                  mb(st_class_bytes[NVN_POOL_CLASS_MAPPED].load()), (long long)st_class_made[NVN_POOL_CLASS_VRAM].load(),
                  (long long)st_class_made[NVN_POOL_CLASS_UPLOADED].load(), (long long)st_class_made[NVN_POOL_CLASS_HOST_CACHED].load(),
                  (long long)st_class_made[NVN_POOL_CLASS_MAPPED].load(), (long long)st_regions_freed.load(), retired.size(),
                  mb((int64_t)arena_vram.live_bytes), mb((int64_t)arena_vram.block_bytes), mb((int64_t)arena_host_cached.live_bytes),
                  mb((int64_t)arena_host_cached.block_bytes), mb((int64_t)arena_bar.live_bytes), mb((int64_t)arena_bar.block_bytes),
                  (long long)st_submits_synced.load(), (long long)st_submits_copied.load(), (long long)st_uploads.load(),
                  mb(st_upload_bytes.load()), mb(st_initial_bytes.load()), (long long)st_zero_pages.load(), st_sync_ns.load() / 1e6,
                  st_lock_ns.load() / 1e6, (long long)st_chunks.load(), (long long)st_chunks_peak.load(),
                  (long long)st_invalidates.load(), (long long)st_image_uses.load(), (long long)st_pool_buffer_uses.load(), (long long)st_poison_checked.load(),
                  (long long)st_poison_hit.load(), quarantine.size());
}

}  // namespace hsd
