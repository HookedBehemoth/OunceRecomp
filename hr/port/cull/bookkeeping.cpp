// The per-view culls' bookkeeping (cull_query_block_alloc 0x8366d570, cull_query_result_read 0x8356ae30,
// cull_instance_lod_flush 0x835b21f0, cull_arena_commit 0x81236090); the overview is in cull/bookkeeping.h.
// Verified by line (cull/bookkeeping.h). The B<n> names are the basic blocks `tools/re/re --game games/oot fn <address>` prints.
#include "port/cull/bookkeeping.h"

#include <cstring>

namespace hr::port::cull {

// ---- cull_query_block_alloc 0x8366d570 ----------------------------------------------------------------------------

/// Phases: the block index (the ring's next, flagging an overflow when it is the mark of the frame after the current
/// one), the slot range (the ring cursor, restarting at 0 past the capacity; an overflow when the range covers that
/// frame's cursor), the block's report range and flags, the flags cleared, the report buffer finalized and created
/// again over the range, the frame and the counters.
QueryBlock& query_block_alloc(QueryPool& pool, int32_t slots, const QueryAllocGlobals& g, BookkeepingHooks& h) {
    const uint32_t n = (uint32_t)slots;
    const uint32_t i = (pool.frame_slot + 1) % 3;                          // B0: umull by 0xaaaaaaab
    const uint32_t mark = pool.block_mark[i];                              // w8
    const uint32_t pending = pool.frame_cursor[i];                         // w12
    const uint32_t capacity = pool.capacity;                               // w11 (read once)
    const uint32_t ring = pool.block_ring_size;                            // w13

    // B1: the block index (cas)
    const uint32_t index = pool.block_index;                               // w10
    bool overflow = index == mark;                                         // w9
    const uint32_t next = index + 1;
    const uint32_t q = ring != 0 ? next / ring : 0;                        // udiv (0 by 0)
    pool.block_index = next - q * ring;                                    // msub

    // B3: the slot range (cas)
    const uint32_t c = pool.cursor;                                        // w14
    const uint32_t end = c + n;                                            // w8
    const bool covers = c <= pending && pending < end;                     // cmp; ccmp #2, ls; cset lo
    bool hit = covers;                                                     // w13 = covers | 0
    uint32_t start, stored;
    if (end <= capacity) {                                                 // cmp w8, w11; ls
        start = c;
        stored = end;
    } else {                                                               // restart at 0
        hit = (pending < n) || hit;
        start = 0;
        stored = n;
    }
    pool.cursor = stored;
    if (overflow || hit) pool.status = pool.status | kQueryPoolOverflow;   // B20: ldset

    // B5..B9: the block and its report range
    QueryBlock& B = pool.blocks[(int64_t)(int32_t)(index < pool.block_count ? index : 0)];   // csel lo; sxtw
    const GpuMemoryPool* mp = pool.source.memory;                          // x10
    uint64_t offset = (uint64_t)start << 5;                                // ubfiz x11
    uint32_t word = 0;                                                     // B18
    if (mp) {
        uint64_t base = 0;                                                 // x12 = [mp+0x110] (0)
        if (mp->base) base = pool.source.base_offset - mp->base->address;  // B7
        word = mp->unk_10c;                                                // B8
        offset = base + offset;
    }
    B.report_offset = offset;
    B.pool_word = word;
    B.memory = mp;
    B.report_source = &pool.source;
    uint8_t* flags;
    if (slots >= 1 && pool.flags != nullptr) {                             // B9 b.lt, B10 cbz
        B.flag_count = n;                                                  // B11
        const uint32_t fs = start < pool.flag_capacity ? start : 0;        // csel lo
        flags = pool.flags + (int64_t)(int32_t)fs;                         // sxtw
        B.slot_flags = flags;
    } else {
        flags = B.slot_flags;                                              // B19
    }
    B.slots_per_row = (uint16_t)n;                                         // B12
    B.unk_0e = 1;
    B.report_bytes = n << 5;
    if (n == 2) {
        std::memset(flags, 0, 2);                                          // strh wzr
    } else {
        std::memset(flags, 0, (size_t)(int64_t)slots);                     // B17: libc_memset(x0, 0, sxtw)
    }

    // B14..B16: the report buffer
    if (B.state & kQueryBlockBufferLive) {
        h.buffer_finalize(B);
        *g.live_buffers = *g.live_buffers - 1;                             // ldadd -1
    }
    h.builder_set_device(g.device);
    h.builder_set_defaults();
    h.builder_set_storage(B.memory, B.report_offset, B.report_bytes);
    h.buffer_initialize(B);
    *g.live_buffers = *g.live_buffers + 1;                                 // ldadd 1
    B.state = (uint8_t)(B.state | kQueryBlockBufferLive);
    B.issue_frame = g.frame;
    pool.allocation_count = pool.allocation_count + 1;                     // ldadd
    pool.allocated_slots = pool.allocated_slots + n;                       // ldadd
    return B;
}

// ---- cull_query_result_read 0x8356ae30 ----------------------------------------------------------------------------

/// The slot's report at report_offset + 0x20 · slot of the pool's CPU mapping (address 0 without one), the cached
/// range [offset & ~0x3f, (offset + 0x5f) & ~0x3f) invalidated first.
bool query_result_read(const QueryBlock& b, uint64_t& res, int32_t a2, int32_t a3, BookkeepingHooks& h) {
    const uint32_t slot = (uint32_t)a2 * b.slots_per_row + (uint32_t)a3;  // madd w8
    const uint64_t at = b.report_offset + ((uint64_t)slot << 5);           // add x21, x9, x8, lsl #5
    if (b.memory && (h.memory_pool_flags(*b.memory) >> kMemoryPoolCpuCachedBit & 1)) {   // B1, B6
        const uint64_t lo = at & ~0x3full;
        h.memory_pool_invalidate(*b.memory, lo, ((at + 0x5f) & ~0x3full) - lo);
    }
    uint64_t base = 0;                                                     // B2..B4, B7
    if (b.report_source && b.report_source->memory) base = reinterpret_cast<uint64_t>(b.report_source->memory->cpu_map);
    std::memcpy(&res, reinterpret_cast<const void*>(base + at), 8);        // ldr x8, [x8, x21]
    return res != 0;
}

// ---- cull_instance_lod_flush 0x835b21f0 ---------------------------------------------------------------------------

namespace {

/// (size + a - 1) & -a with a the buffer's alignment, as B2..B5 (first) and B5..B8 (second) compute it; the first
/// does not devirtualize field_alignment_fn
uint32_t aligned_size(const LodBuffer& b, const LodFlushGlobals& g, BookkeepingHooks& h, bool field_known) {
    const uint32_t size = b.element_size;
    uint64_t fn = b.vtable->alignment;
    uint32_t s, a;
    if (fn == g.default_alignment_fn) {
        s = size + 0xff;
        a = 0x100;
    } else {
        uint32_t a0;
        if (field_known && fn == g.field_alignment_fn) {
            a0 = b.field_alignment;                                        // B19
        } else {
            a0 = (uint32_t)h.call_alignment(fn, b);                        // B24 / B26
            fn = b.vtable->alignment;                                      // reloaded
        }
        s = size + a0 - 1;
        if (fn == g.default_alignment_fn) a = 0x100;
        else if (field_known && fn == g.field_alignment_fn) a = b.field_alignment;   // B22
        else a = (uint32_t)h.call_alignment(fn, b);                        // B25 / B27
    }
    return s & (0u - a);
}

}  // namespace

/// The LOD nibbles go into member 8 of the instance's element (slot ((unk_88 >> 2) & 3) · unk_84 + (unk_88 & 3));
/// the element of the flush range is that slot plus (unk_4a >> 4) · unk_48 elements; then the state bits by the
/// slot's low bits and kLodChanged cleared.
void instance_lod_flush(Instance& i, const LodBuffer& b, const LodFlushGlobals& g, BookkeepingHooks& h) {
    if (!(i.flags & InstanceFlag::kLodChanged)) return;                    // B0
    const uint16_t h88 = i.unk_88;
    const uint32_t lo = h88 & 3;                                           // w21
    const uint32_t slot = ((uint32_t)h88 >> 2 & 3) * i.unk_84 + lo;        // madd w23
    const uint32_t nibbles = i.lod_nibbles;                                // w24
    uint8_t* const map = b.cpu_map;                                        // x26
    const uint32_t stride = aligned_size(b, g, h, false);                  // B2..B5
    std::memcpy(map + (uint64_t)stride * slot + g.lod_member_offset, &nibbles, 4);   // umaddl; str w24, [x9, x25]

    const uint8_t b4a = b.unk_4a;                                          // B5
    const uint16_t h48 = b.unk_48;
    const uint32_t stride2 = aligned_size(b, g, h, true);
    if (b.pool) {                                                          // B8
        const uint32_t size = b.element_size;
        const uint64_t data = b.pool_offset;
        if (h.memory_pool_flags(*b.pool) >> kMemoryPoolCpuCachedBit & 1) { // B9 -> B23
            const uint32_t e = (uint32_t)(b4a >> 4) * h48 + slot;          // madd w8
            const uint64_t p = data + (uint64_t)stride2 * e;               // umaddl
            const uint64_t a = p & ~0x3full;
            h.memory_pool_flush(*b.pool, a, ((size + p + 0x3f) & ~0x3full) - a);
        }
    }
    uint64_t w = i.unk_78;                                                 // B10
    if (lo == 1) {
        w = (w & ~InstanceStateBit::kSlot0) | InstanceStateBit::kSlot1 | InstanceStateBit::kNotSlot2;   // B13, B14
    } else if (lo == 0) {
        w = (w & ~InstanceStateBit::kSlot1) | InstanceStateBit::kSlot0 | InstanceStateBit::kNotSlot2;   // B12, B14
    } else {
        w = w | InstanceStateBit::kSlot0 | InstanceStateBit::kSlot1;       // B16
        if (lo == 2) w = w & ~InstanceStateBit::kNotSlot2;                 // B17
        else w = w | InstanceStateBit::kNotSlot2;                          // B14
    }
    i.unk_78 = w;
    i.flags = (uint16_t)(i.flags & ~InstanceFlag::kLodChanged);
}

// ---- cull_arena_commit 0x81236090 ---------------------------------------------------------------------------------

/// Nothing for a count-only list. The slot's cursor advances by count · 0x28 and is aligned up to 64 bytes; then
/// for the calling core c (the TLS value minus 1, or the core number when it is 0): v = slot[c + 1].unk_00 +
/// (slot[c].unk_08 - low word of slot[c].cursor), stored into slot[c + 1].unk_04 when below it (unsigned).
void arena_commit(const VisibleList& list, int32_t arena, const ArenaGlobals& g, BookkeepingHooks& h) {
    if (list.entries == nullptr) return;                                   // B0
    ArenaSlot& s = g.slots[(int64_t)arena];                                // smaddl
    s.cursor = s.cursor + (uint64_t)((int64_t)list.count * 0x28);          // ldrsw; smaddl
    s.cursor = (s.cursor + 0x3f) & ~0x3full;
    const uint64_t t = h.tls_value(g.core_tls_slot);
    const int32_t core = t != 0 ? (int32_t)((uint32_t)t - 1) : h.core_number();   // B2 / B7
    ArenaSlot* const c = &g.slots[(int64_t)core];                          // B3: smaddl
    const uint32_t v = c[1].unk_00 + (c[0].unk_08 - (uint32_t)c[0].cursor);
    if (v < c[1].unk_04) c[1].unk_04 = v;                                  // b.lo
}

}  // namespace hr::port::cull
