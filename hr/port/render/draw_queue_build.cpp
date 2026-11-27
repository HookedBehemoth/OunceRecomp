// The draw queue build: f_800738e0, f_80073410, f_835c3d30. The overview is in render/draw_queue_build.h. Block
// names (B<n>) are f_800738e0's as `tools/re/re --game games/oot fn f_800738e0` prints them.
#include "port/render/draw_queue_build.h"

#include <array>

#include "port/math/a64_arith.h"
#include "port/os_core.h"

namespace hr::port::render {

namespace {

constexpr uint64_t kKeyKeepMask = 0xffff0fffffffffffull;   // and x18, x16, #0xffff0fffffffffff
constexpr uint64_t kKeyBit45 = 1ull << 45;                 // x24
constexpr int64_t kKeyTop10Below = (int64_t)0xc000000000000000ull;   // x23: a key below it (signed) has top bits 10
constexpr int kKeyTopShift = 62;
constexpr uint16_t kRecordStateKeyBit45 = 0x800;           // ShapeListRecord::state bit 11
constexpr uint16_t kItemKeepsRequired = 0x100;             // ShapeListItem::flags bit 8
constexpr uint16_t kGroupIdMask = 0x1fff;
constexpr uint16_t kNoGroup = 0xffff;
constexpr int kGroupTableSize = 0x2000;
constexpr uint32_t kViewsPendingClear = ~QueueLayer::kViewsPending;   // and w8, w8, #0xffffefff

// ldadd w(1): the old value, the word incremented with wrap-around
int32_t claim(int32_t& counter, int32_t add = 1) {
    const int32_t old = counter;
    counter = (int32_t)((uint32_t)old + (uint32_t)add);
    return old;
}

/// The heap sort of all three orders (1-based a = base - 1). pick_right(a[c], a[c + 1]): take the right child.
/// stop(x, a[k]): x stays above the child. The build sifts from n / 2 down (b.gt over the 64-bit index); the
/// extraction swaps the root to the end and sifts the old last element from 1 (the child pick only while c < size,
/// the descent while c < the previous size).
template <class T, class PickRight, class Stop>
void heap_sort(T** base, int32_t n, PickRight pick_right, Stop stop) {
    T** a = base - 1;                                                  // sub x8, x0, #8
    // the build
    for (int64_t i = (int64_t)((uint32_t)n >> 1); i > 0; --i) {        // lsr; subs; b.gt
        T* x = a[i];
        int32_t j = (int32_t)i;
        int32_t c = (int32_t)((uint32_t)i << 1);                       // lsl w13, w9, #1
        if (c <= n) {                                                  // b.gt -> the store
            for (;;) {
                int32_t k = c;
                if (c < n && pick_right(a[c], a[c + 1])) k = c + 1;    // b.ge; cinc
                T* child = a[k];
                if (stop(x, child)) break;                             // b.hs / b.ge: x at j
                a[j] = child;
                c = (int32_t)((uint32_t)k << 1);
                j = k;
                if (!(c <= n)) break;                                  // b.le
            }
        }
        a[j] = x;
    }
    // the extraction
    T* x = a[n];
    a[n] = a[1];
    if (n != 2) {
        int64_t cur = n;
        for (;;) {
            const int64_t size = cur - 1;
            int32_t j = 1, c = 2;
            for (;;) {
                int32_t k = c;
                if ((int64_t)c < size && pick_right(a[c], a[c + 1])) k = c + 1;   // cmp x, w, sxtw; b.le
                T* child = a[k];
                if (stop(x, child)) break;
                a[j] = child;
                c = (int32_t)((uint32_t)k << 1);
                j = k;
                if (!(cur > (int64_t)c)) break;                        // cmp x_cur, w_c, sxtw; b.gt
            }
            a[j] = x;
            x = a[size];
            a[size] = a[1];
            if ((uint64_t)size <= 2) break;                            // b.ls / b.hi
            cur = size;
        }
    }
    a[1] = x;
}

// f_80073410's group order: d(a, b) = a.depth - b.depth, or (int)(a.min_key - b.min_key) on equal depths
float group_diff(const MaterialGroup* a, const MaterialGroup* b) {
    if (a->depth == b->depth) return (float)(int32_t)((uint32_t)a->min_key - (uint32_t)b->min_key);   // scvtf
    return a64::fsub(a->depth, b->depth);
}

}  // namespace

void record_heap_sort(ShapeListRecord** records, int32_t n) {
    if (n < 2) return;                                                 // cmp w1, #2; b.lt
    heap_sort(
        records, n, [](const ShapeListRecord* l, const ShapeListRecord* r) { return l->sort_key < r->sort_key; },
        [](const ShapeListRecord* x, const ShapeListRecord* ch) { return x->sort_key >= ch->sort_key; });
}

// B27..B71, B229, B259.., B283
void queue_list_sort(ViewQueue** list, int32_t n) {
    heap_sort(
        list, n, [](const ViewQueue* l, const ViewQueue* r) { return r->record_count < l->record_count; },   // cinc lt
        [](const ViewQueue* x, const ViewQueue* ch) { return ch->record_count >= x->record_count; });       // b.ge
}

// f_80073410
void material_groups_build(MaterialGroups& g, uint16_t view) {
    std::array<uint16_t, kGroupTableSize> table{};                    // sp (the code leaves it uninitialised; only
                                                                      // the ids written in the first pass are read)
    auto group_id = [](const ShapeListRecord* r) -> uint32_t {
        const ShapeListItem* item = r->item;
        const ShapeListMaterial& m = item->model->params->materials[item->material_index];   // umaddl 0x14
        return m.group_id & kGroupIdMask;
    };
    ViewQueue* first = g.first;                                        // x9 = [x0+8]
    g.count = 0;                                                       // str wzr, [x0, #0x18]
    // B0, B6, B7: the first queue's ids
    if (const int32_t n = first->record_count; n != 0) {
        for (int32_t i = 0;;) {
            table[group_id(first->records[i])] = kNoGroup;
            ++i;
            if (n == i) break;                                         // cmp w8, w10; b.ne
        }
    }
    // B1, B18..B20: the second queue's
    if (ViewQueue* second = g.second; second->record_count != 0) {
        const int32_t n = second->record_count;
        for (int32_t i = 0;;) {
            table[group_id(second->records[i])] = kNoGroup;
            ++i;
            if (n == i) break;
        }
    }
    // B9..B17 (first), B21..B28, B63 (second): the groups
    auto pass = [&](ViewQueue* (MaterialGroups::*which), int32_t n) {
        for (int32_t i = 0;;) {
            ShapeListRecord* r = (g.*which)->records[i];               // re-read [x0+8] / [x0+0x10] each record
            const ShapeListItem* item = r->item;
            const ShapeListItemModel* model = item->model;
            const uint32_t id = group_id(r);
            const float s0 = a64::fadd(model->views[(int32_t)view].unk_60, model->sphere[3]);   // fadd s0, s0, s1
            const uint32_t t = table[id];
            const uint16_t kh = (uint16_t)(r->sort_key >> 48);         // lsr x, x, #0x30
            if (t == kNoGroup) {
                // B14 / B25: a new group
                const uint16_t w17 = (uint16_t)g.count;                // ldrh w17, [x0, #0x18]
                r->sub_index = w17;
                table[id] = w17;
                const int32_t e = (uint32_t)g.count < g.entry_limit ? g.count : 0;   // csel lo
                MaterialGroup* entry = &g.entries[e];                 // sxtw #3
                entry->index = w17;
                entry->depth = s0;
                entry->min_key = kh;
                const int32_t cnt = g.count;                          // ldp w, w, [x0, #0x18]
                if (cnt < g.capacity) {                               // b.ge
                    g.list[cnt] = entry;
                    g.count = g.count + 1;
                }
            } else {
                // B11 / B23: an existing group
                r->sub_index = (uint16_t)t;
                const uint64_t e = g.entry_limit > t ? t : 0;          // csel hi
                MaterialGroup* entry = &g.entries[e];
                const float d = entry->depth;
                entry->depth = d > s0 ? d : s0;                        // fcmp; fcsel gt
                if ((uint32_t)entry->min_key > (uint32_t)kh) entry->min_key = kh;   // b.hi
            }
            ++i;
            if (n == i) break;
        }
    };
    if (const int32_t n = first->record_count; n != 0) pass(&MaterialGroups::first, n);   // B2: x9 re-read count
    if (const int32_t n = g.second->record_count; n != 0) pass(&MaterialGroups::second, n);   // B17: [x0+0x10]
    // B4, B29..B62: the sort
    const int32_t n = g.count;
    if (n < 2) return;                                                 // b.ge B29
    heap_sort(
        g.list, n, [](const MaterialGroup* l, const MaterialGroup* r) { return group_diff(l, r) < 0.0f; },   // mi
        [](const MaterialGroup* x, const MaterialGroup* ch) { return group_diff(x, ch) >= 0.0f; });         // ge
}

// B18..B24 (one view)
void view_queues_gather(QueueLayer& layer, int32_t claim_index) {
    const int32_t v = (uint32_t)claim_index < layer.view_limit ? claim_index : 0;   // csel lo
    QueueView& view = layer.views[v];                                  // smaddl 0x830
    material_groups_build(view.groups, view.index);                    // bl f_80073410 (x20+0x7d8, h[x20])
    const uint32_t cfg = layer.config->flags;                          // [[x28+0x3270]+0x1b70]+0x18
    view.flags = (uint8_t)(((cfg >> LayerConfig::kViewFlagShift) & QueueView::kConfig13) |
                           (view.flags & (uint8_t)~QueueView::kConfig13));
    for (int q = 0; q < ShapeQueue::kCount; ++q) {
        ViewQueue& queue = view.queues[q];
        if (queue.record_count < 1) continue;                          // cmp w8, #1; b.ge
        queue.sort_mode = layer.sort_modes[q];                         // ldrb; str w
        const int32_t i = claim(layer.list_count);                     // ldadd [x28+0x32b0]
        if (i < layer.list_capacity) layer.list[i] = &queue;           // b.ge; sxtw
    }
}

// B84..B112, B113..B233 (one queue, count >= 1)
void draw_queue_finish(ViewQueue& q) {
    // B84, B278..B280: count > capacity spins an assert loop with no effect
    ShapeListRecord** records = q.records;                             // x0
    const int32_t n = q.record_count;                                  // w1
    uint32_t any10 = 0, any00 = 0;                                     // w9, w11
    for (int32_t i = 0; i < n; ++i) {
        ShapeListRecord* r = records[i];
        const ShapeListItem* item = r->item;                           // x14 = [x15+0x10]
        const uint64_t key = r->sort_key;                              // x16
        uint64_t bit45 = 0;
        if ((q.flags & QueueFlag::kKeyBit45) && (r->state & kRecordStateKeyBit45) &&   // tbnz #5; tbz #0xb
            !((item->unk_28 >> (q.item_bit & 31)) & 1))                // lsr w; tst #1; csel eq
            bit45 = kKeyBit45;
        r->sort_key = bit45 | (key & kKeyKeepMask);
        if ((int64_t)key < kKeyTop10Below) any10 = 1;                  // csel w9, w26, w9, lt
        else any00 |= (key >> kKeyTopShift) == 0 ? 1u : 0u;            // csel w11, w11, w17, lt
        q.present_mask = q.present_mask | r->mask;
        if (!(item->flags & kItemKeepsRequired)) q.required_mask = q.required_mask & ~r->mask;   // bic
        q.item_bits = q.item_bits | item->unk_10;
    }
    // B111, B112
    q.flags = (uint8_t)((q.flags & 0xfc) | ((any00 & 1) ? 2 : 0) | (any10 & 1));
    const int32_t mode = q.sort_mode;                                  // ldr w8, [x8, #0xc]
    if (mode == SortMode::kHeapInline || mode == SortMode::kHeapInline1 ||
        (mode >= SortMode::kHeapCallFirst && mode <= SortMode::kHeapCallLast))
        record_heap_sort(records, n);                                  // all three: the same sort, n >= 2
}

// f_800738e0
void draw_queues_build(QueueManager& m, uint32_t tls_slot) {
    // B0..B5: phase 0
    const int32_t n0 = m.layer_count;                                  // ldrsw x20
    for (int32_t i = 0; i < n0; ++i) {
        const uint32_t bit = 1u << (i & 31);                           // lsl w26, w25, w22
        const uint32_t old = m.setup_started;
        m.setup_started = old | bit;                                   // ldset
        if (old & bit) continue;                                       // tst; b.eq B5
        hook_layer_queue_setup(*m.layers[i]);
        m.setup_done = m.setup_done | bit;                             // ldset [x19+0x210]
    }
    // B6: the full mask ~(-1 << n) (32-bit shift)
    const uint32_t full = ~(0xffffffffu << ((uint32_t)n0 & 31));
    os_yield_thread();
    // B7..B73: phase 1
    const int32_t n1 = m.layer_count;
    for (int32_t i = 0; i < n1; ++i) {
        QueueLayer& l = *m.layers[i];
        (void)os_core_index(tls_slot);                                 // B8: the result is not used
        int32_t w8 = claim(l.view_claims);
        uint32_t count = l.view_count;                                 // ldrb [x26+0x2a2]
        bool done = false;
        if (w8 == 0 && count == 0) {
            done = true;                                               // ccmp; b.eq B72
        } else if (w8 < (int32_t)count) {
            int32_t claimed = 0;                                       // w27
            do {
                view_queues_gather(l, w8);
                ++claimed;
                w8 = claim(l.view_claims);                             // B24
                count = l.view_count;
            } while (w8 < (int32_t)count);
            const int32_t old = claim(l.views_done, claimed);          // ldaddal
            if ((int32_t)(count - (uint32_t)old) == claimed) {         // sub w8, w9, w8; cmp w8, w27
                l.unk_3200 = l.unk_3200 & kViewsPendingClear;          // B26
                const int32_t nl = l.list_count;
                if (nl >= 2) queue_list_sort(l.list, nl);
                done = true;
            }
        }
        if (done) m.views_done = m.views_done | (1u << (i & 31));      // B72: ldset
    }
    os_yield_thread();                                                 // B74
    // B75..B221: phases 2 and 3 until both masks are full
    for (;;) {
        const uint32_t setup = m.setup_done;                           // w25
        const uint32_t views = m.views_done;                           // w28
        const int32_t n2 = m.layer_count;
        for (int32_t i = 0; i < n2; ++i) {
            const uint32_t bit = 1u << (i & 31);
            if (!((bit & setup) && (bit & views))) continue;           // B77
            QueueLayer& l = *m.layers[i];
            (void)os_core_index(tls_slot);                             // B78: the result is not used
            int32_t k = claim(l.queue_claims);
            if (k >= l.list_count) continue;                           // B79 b.ge -> B212
            int32_t processed = 0;                                     // w22
            do {
                ViewQueue& q = *l.list[k];                             // sxtw
                if (q.record_count >= 1) draw_queue_finish(q);
                ++processed;
                k = claim(l.queue_claims);                             // B82
            } while (k < l.list_count);
            claim(l.queues_done, processed);                           // B209: ldaddal
        }
        os_yield_thread();                                             // B213
        // B214..B217: phase 3
        const int32_t n3 = m.layer_count;
        for (int32_t i = 0; i < n3; ++i) {
            QueueLayer& l = *m.layers[i];
            const uint32_t core = os_core_index(tls_slot);             // B215, B216 / B275
            hook_layer_views_update(l, core);
        }
        os_yield_thread();                                             // B218
        if (views == full && setup == full) return;                    // B218, B277, B219
        hook_queue_wait();                                             // B220, B221, B285, B286
    }
}

}  // namespace hr::port::render
