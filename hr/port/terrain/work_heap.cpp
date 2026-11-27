// Verified against 0x807f8614..0x807f88c4, 0x807f9124..0x807f9438, 0x807fa080..0x807fa094, 0x807f898c..0x807f8ac4 by line on 2026-11-27: 2 deviations fixed
//   tera_ground_work_create: list 1 skips the alloc on a null thread heap and is not re-read after a manager-less
//   list 0; the item block's last link is at the 32-bit (cap - 1) << 3 words
// The Ground stage's per-call walk work (StageFlag::kHeapWork): the allocations before the walk and the frees after
// it, both inline in tera_ground_select (0x807f75e0). Sections: create 0x807f8614..0x807f88c4 with the out-of-line
// blocks 0x807f9124..0x807f9438 and 0x807fa080..0x807fa094; destroy 0x807f898c..0x807f8ac4.
//
// What it does (C): five allocations, each from the stage's override heap ([[g_84c9f1e8] + 0x20]), else the
// thread's current heap (TLS +0x88, else the manager's root heap), else heap_aligned_alloc when there is no heap
// manager at all. The bucket store and the two lists have no null check on the allocation's result; the buckets,
// the page pool and the two item blocks do. The destroy frees in the reverse order through the override heap only.
#include <cstdint>
#include <cstring>

#include "port/terrain/ground_select.h"
#include "port/terrain/ground_select_post.h"

namespace hr::port::terrain {
namespace {

constexpr uint32_t kBucketCount = 40;          // mov w8, #0x28
constexpr uint64_t kItemSlotBytes = 0x48;      // add x8, x27, x27, lsl #3; lsl #3: an item and its pointer
constexpr uint64_t kPageBytes = 0x400;         // 128 record pointers

/// The heap one allocation goes to (the same sequence at every allocation site): the override heap, else the
/// thread's current heap, else the manager's root heap. Null when the chosen thread heap is null.
TeraHeap* thread_or_override(TeraHeapManager* mgr, TeraHeap* override_heap) {
    if (override_heap != nullptr) return override_heap;
    const uint64_t tls = os_get_tls_value(tera_heap_tls_slot());
    if (tls == 0) return mgr->root_heap;                                              // csel eq: mgr + 8
    return *reinterpret_cast<TeraHeap**>(tls + 0x88);
}

/// One allocation site with a null check on the heap: heap_aligned_alloc(8, size) without a manager, the heap's
/// vfunc +0x30 with one, and `skipped` set (nothing allocated) when the heap is null.
void* alloc_checked(TeraHeap* override_heap, uint64_t size, bool* skipped) {
    *skipped = false;
    TeraHeapManager* mgr = tera_heap_manager();                                       // re-read at each site
    if (mgr == nullptr) return heap_aligned_alloc(8, size);
    TeraHeap* h = thread_or_override(mgr, override_heap);
    if (h == nullptr) {
        *skipped = true;
        return nullptr;
    }
    return tera_heap_alloc(h, size, 8);
}

/// The item block of one list (0x807f9248..0x807f92c4 for list 0, 0x807f9324..0x807f937c for list 1): `cap`
/// items of 0x40 bytes chained into the free list, then `cap` item pointers. Only for cap >= 1.
void list_items_init(TeraWorkList* list, uint8_t* block, int32_t cap) {
    if (block == nullptr) return;                                                     // cbz x0
    TeraWorkItem* items = reinterpret_cast<TeraWorkItem*>(block);
    list->free_head = items;                                                          // str x0, [x28] (+0x10)
    const uint32_t last = (uint32_t)cap - 1u;
    for (uint32_t i = 0; i < last; i++) items[i].node = reinterpret_cast<TeraNode*>(&items[i + 1]);
    const uint32_t last_words = last << 3;                                            // lsl w8, w8, #3 (32-bit)
    TeraNode* const null_node = nullptr;                                              // str xzr, [x0, w8, uxtw #3]
    std::memcpy(block + (uint64_t)last_words * 8u, &null_node, sizeof null_node);
    std::memcpy(list->unk_18, &block, sizeof block);                                  // +0x18: the block to free
    const uintptr_t pointers = reinterpret_cast<uintptr_t>(block) + (uint64_t)(uint32_t)cap * 0x40u;  // adds, lsl #6
    if (pointers == 0) return;                                                        // b.eq: the sum wrapped to 0
    list->items = reinterpret_cast<TeraWorkItem**>(pointers);
    list->count = 0;
    list->capacity = cap;
}

void list_zero(TeraWorkList* list) {
    list->free_head = nullptr;                                                        // stp xzr, xzr, [x0, #0x10]
    std::memset(list->unk_18, 0, sizeof list->unk_18);
    list->count = 0;                                                                  // stp xzr, xzr, [x0]
    list->capacity = 0;
    list->items = nullptr;
}

/// The list frees of the destroy (list 1 at 0x807f899c..0x807f89f8, list 0 at 0x807f89fc..0x807f8a58).
void list_release(TeraWorkList* list, TeraHeap* h) {
    if (list->items == nullptr) return;                                               // cbz [list + 8]
    if (list->count >= 1) {
        TeraWorkItem* head = list->free_head;
        for (int64_t i = 0; i < (int64_t)list->count; i++) {                          // ldrsw: re-read each time
            TeraWorkItem* item = list->items[i];
            item->node = reinterpret_cast<TeraNode*>(head);
            list->free_head = item;
            head = item;
        }
    }
    void* block;
    std::memcpy(&block, list->unk_18, sizeof block);
    list->count = 0;
    heap_free_in(block, h);
    // +0x04 .. +0x1f zeroed: str wzr [+0x1c], stur xzr [+0x14], [+0xc], [+0x4]
    std::memset(list->unk_18, 0, sizeof list->unk_18);
    list->free_head = nullptr;
    list->items = nullptr;
    list->capacity = 0;
}

}  // namespace

// ---- create (0x807f8614..0x807f88c4, 0x807f9124..0x807f9438, 0x807fa080..0x807fa094) ----

/// Allocates the walk's bucket store, its 40 buckets and page pool, and the two walk lists with their item blocks,
/// all sized by the stage's record pool capacity. The override heap is read once ([[g_84c9f1e8] + 0x20], x24); the
/// heap manager is re-read at every site. A null thread heap makes the bucket store and both lists null (the engine
/// then stores through the null pointer: a fault, kept as is) and skips the other allocations.
TeraWorkParts tera_ground_work_create(TeraGroundStage* stage) {
    TeraHeap* const override_heap = tera_heap_override();                             // x24
    const int32_t cap = (int32_t)stage->pool.capacity;                               // w27 = [stage + 0xd0]

    // the bucket store (0x38 bytes; no null check on the result)
    TeraBucketStore* store;
    {
        TeraHeapManager* mgr = tera_heap_manager();
        if (mgr == nullptr) {
            store = static_cast<TeraBucketStore*>(heap_aligned_alloc(8, 0x38));       // 0x807f9124
        } else {
            TeraHeap* h = thread_or_override(mgr, override_heap);                     // 0x807f9154 / 0x807fa080
            store = h == nullptr ? nullptr : static_cast<TeraBucketStore*>(tera_heap_alloc(h, 0x38, 8));
        }
    }
    store->page_capacity = 0;                                                         // 0x807f865c
    store->bucket_count = 0;
    store->buckets = nullptr;
    store->pages = nullptr;
    store->pool = nullptr;
    store->pages_used = 0;

    // the buckets (40 x 0x108)
    bool skipped;
    auto* buckets = static_cast<TeraBucket*>(alloc_checked(override_heap, 0x2940, &skipped));
    if (!skipped && buckets != nullptr) {                                             // cbz x0, 0x807f87e4
        for (uint32_t b = 0; b < kBucketCount; b++) {
            buckets[b].pages[0] = nullptr;
            buckets[b].page_index = -1;                                               // the u64 0x00000000ffffffff
            buckets[b].page_count = 0;
        }
        store->bucket_count = kBucketCount;
        store->buckets = buckets;
    }

    // the page pool: max(((cap + 0x7f) >> 6) & ~1, 40) pages (32-bit, the compare unsigned)
    uint32_t pages_n = (((uint32_t)cap + 0x7fu) >> 6) & 0x3fffffeu;
    pages_n = pages_n > kBucketCount ? pages_n : kBucketCount;                        // csel hi
    void* pages = alloc_checked(override_heap, (uint64_t)pages_n * kPageBytes, &skipped);
    if (skipped) {
        store->pool = store;                                                          // 0x807f91e4..0x807f91f0
        store->allocator = nullptr;
    } else {
        if (pages != nullptr) {
            store->page_capacity = pages_n;
            store->pages = static_cast<TeraRecord**>(pages);
        }
        store->pool = store;
        store->allocator = override_heap;                                             // str x24, [x8, #0x30]
    }

    // list 0 and list 1 (0x20 bytes each; no null check on the result). List 0 has no null check on the thread heap
    // (ldr x8, [x0] faults); list 1 skips the call on a null one (0x807f93d8) and its zeroing faults. Without a
    // manager at list 0 the engine goes on to list 1's heap_aligned_alloc without re-reading it (0x807f9218 falls
    // into 0x807f921c).
    TeraWorkList* lists[2];
    TeraHeapManager* mgr = tera_heap_manager();                                       // 0x807f8834
    if (mgr == nullptr) {
        lists[0] = static_cast<TeraWorkList*>(heap_aligned_alloc(8, 0x20));           // 0x807f91f8
        list_zero(lists[0]);
        lists[1] = static_cast<TeraWorkList*>(heap_aligned_alloc(8, 0x20));           // 0x807f921c
    } else {
        lists[0] = static_cast<TeraWorkList*>(tera_heap_alloc(thread_or_override(mgr, override_heap), 0x20, 8));
        list_zero(lists[0]);
        mgr = tera_heap_manager();                                                    // 0x807f8888
        if (mgr == nullptr) {
            lists[1] = static_cast<TeraWorkList*>(heap_aligned_alloc(8, 0x20));       // 0x807f921c
        } else {
            TeraHeap* h = thread_or_override(mgr, override_heap);
            lists[1] = h == nullptr ? nullptr : static_cast<TeraWorkList*>(tera_heap_alloc(h, 0x20, 8));
        }
    }
    list_zero(lists[1]);                                                              // 0x807f9228

    // the item blocks: cap * 0x48 bytes per list, only for cap >= 1 (b.lt 0x807f938c)
    if (cap >= 1) {
        const uint64_t bytes = (uint64_t)cap * kItemSlotBytes;
        for (int k = 0; k < 2; k++) {
            auto* block = static_cast<uint8_t*>(alloc_checked(override_heap, bytes, &skipped));
            if (!skipped) list_items_init(lists[k], block, cap);
        }
    }
    return TeraWorkParts{store, {lists[0], lists[1]}};
}

// ---- destroy (0x807f898c..0x807f8ac4) ----

/// Returns the walk's items to their lists' free lists and frees, in order: list 1's item block, list 0's item
/// block, list 1, list 0, the page pool, the buckets, the bucket store. The item blocks and the lists go to the
/// override heap (no null check on it for the object frees); the page pool and the buckets to the store's
/// allocator (+0x30).
void tera_ground_work_destroy(TeraGroundStage* stage, TeraWorkParts work) {
    TeraHeap* const h = tera_heap_override();                                         // x21
    list_release(work.lists[1], h);
    list_release(work.lists[0], h);
    tera_heap_free_object(h, work.lists[1]);
    tera_heap_free_object(h, work.lists[0]);
    TeraBucketStore* store = work.buckets;
    if (store->pages != nullptr) {
        heap_free_in(store->pages, static_cast<TeraHeap*>(store->allocator));
        store->pages = nullptr;
        store->page_capacity = 0;
    }
    if (store->buckets != nullptr) {
        heap_free_in(store->buckets, static_cast<TeraHeap*>(store->allocator));     // +0x30 re-read
        store->buckets = nullptr;
        store->bucket_count = 0;
    }
    tera_heap_free_object(h, store);
}

}  // namespace hr::port::terrain
