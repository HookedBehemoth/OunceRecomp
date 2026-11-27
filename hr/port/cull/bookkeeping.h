// Verified against 0x8366d570..0x8366d818, 0x8356ae30..0x8356aed8, 0x835b21f0..0x835b2440 and 0x81236090..0x81236144 by
// line on 2026-11-27: 0 deviations fixed. Confirmed: the udiv by a zero ring size (0, so the index is index + 1); the
// slot range's ccmp / csel ls (unsigned) and the overflow bit; the block and flag indices csel lo then sxtw; the
// strh / libc_memset(sxtw) split at 2 slots; the report offset ubfiz (zero-extended); query_result_read's madd (32
// bits, then zero-extended); the LOD flush's two alignment computations (the first without the g_84cb4fa8
// devirtualization), its umaddl and the flush range; the state bits by slot; arena_commit's ldrsw / smaddl and the
// low-water compare b.lo (unsigned). Tested by emulation against the out-of-line bodies: hr/port/tests/cull_bookkeeping.
// The inlined copies in entries 79 / 111 were compared against these bodies on 2026-11-27 (C: the same field offsets,
// GOT cells and pfn cells, the same branches and widths; the caller binds the arguments). In 0x812342c0:
// query_block_alloc 0x81234aec..0x81234d1c (blocks 0x812350e0, 0x81235620, 0x81235680, 0x81235b80..0x81235ba8; the
// slots < 1 test comes first, as the template's guard), two query_result_read copies 0x81234660.. / 0x81234700.. with
// invalidates 0x81234798 / 0x812347c0 (the 64-bit report returned in a register, no store), the LOD flush
// 0x81234884..0x812349e8 and 0x81235980..0x81235b50 (alignment blocks 0x81235d90, 0x81235e98, 0x81235ef8..0x81235fe0,
// 0x81235f24); arena_commit is called out of line at 0x81234488. In 0x83647b20: arena_commit 0x83647cbc..0x83647db4
// (smull by 0x18 on a 32-bit arena index, the same as smaddl), query_block_alloc 0x836480a8..0x836482f0 (blocks
// 0x83649434..0x83649468, 0x83648820, 0x83648fbc, 0x83649138), query_result_read 0x83647f24.. / 0x83647fa0.. with
// invalidates 0x83648dc4 / 0x83648dec, the LOD flush 0x83648e38..0x83649038 and 0x8364903c..0x836491d0 (blocks
// 0x83649280, 0x83649340, 0x83649168, 0x83649314, 0x836496e0, 0x83649838, 0x83649870, 0x83649954).
// Only these four callees' copies are compared (C). The rest of entries 79 and 111 is tracked in hr/port/README.md
// row 21: parts of 79 are compared, and its occluder sphere test, LOD choice and tail are open, as is all of 111
// beyond the copies above.
//
// Ports: cull_query_block_alloc 0x8366d570 (170 instructions), cull_query_result_read 0x8356ae30 (42),
// cull_instance_lod_flush 0x835b21f0 (148), cull_arena_commit 0x81236090 (45). Each is out of line in the engine
// (34 / 4 / 124 / 127 callers) and inlined into the single-view instance cull entries 79 (cull_cpu_occlusion_reader
// 0x812342c0) and 111 (cull_instances_view_e111 0x83647b20; 79 calls cull_arena_commit out of line).
//
// Translation unit: four functions far apart (no ported neighbour unit). Likely original units (I): the occlusion
// query pool (alloc, result read), the instance buffer (the LOD flush), the cull arena (the commit).
//
// The per-view culls' bookkeeping the template entries (cull/instances_view.h) and the model view loop
// (cull/model_views.h) reach through hooks:
//   query_block_alloc: a new block of n query report slots from the pool's ring (the overflow bit when the ring wraps
//     onto the slots of the frame about to be read back), its report buffer (re)created over the pool memory;
//   query_result_read: one slot's 64-bit report from the CPU mapping (the mapped range invalidated first);
//   instance_lod_flush: an instance whose LOD nibbles changed writes them into its element of the instance buffer
//     (member 8 of InstanceMemberLayout) and flushes the element's range, then sets its state bits;
//   arena_commit: the view's visible list is committed: the arena slot's cursor advances past its entries (64-byte
//     aligned) and the calling core's low-water word is updated.
// The atomics (cas / ldadd / ldset on the pool words and the counter) are single-threaded here: one read, one write.
// The hooks are the NVN procs, the instance buffer's alignment vfunc and the thread queries (BookkeepingHooks).
#pragma once

#include <cstdint>

#include "port/cull/types.h"
#include "port/cull/visible_list.h"

namespace hr::port::cull {

// ---- the GPU memory pool wrapper (game logic / system: the graphics memory pools) -----------------------------------

/// [[mp+0x110]] (system)
struct GpuMemoryBase {
    uint64_t address = 0;              // +0x18: subtracted from QueryReportSource::base_offset
};

/// A memory pool wrapper (its first bytes the NVNmemoryPool the procs take)
struct GpuMemoryPool {
    uint8_t* cpu_map = nullptr;        // +0x100: the CPU mapping (query_result_read reads the reports there)
    uint32_t unk_10c = 0;              // +0x10c: into QueryBlock::pool_word (meaning unknown)
    const GpuMemoryBase* base = nullptr;   // +0x110
};

/// nvnMemoryPoolGetFlags bit 2: the pool is CPU-cached (the flush / invalidate procs are needed; I)
constexpr uint32_t kMemoryPoolCpuCachedBit = 2;

// ---- the occlusion query pool (g_84ea2cc8, through [g_84cb5640]) ----------------------------------------------------

/// The pool's sub-object at +0x28 (each block keeps its address, QueryBlock::report_source)
struct QueryReportSource {
    uint64_t base_offset = 0;          // +0x08 (pool +0x30)
    const GpuMemoryPool* memory = nullptr;   // +0x10 (pool +0x38): null: the reports are read at address 0 + offset
};

/// The query pool (system; the frame code advances frame_slot and the marks, I)
struct QueryPool {
    uint32_t capacity = 0;             // +0x08: the ring's slots
    uint32_t frame_cursor[3] = {};     // +0x0c + 4i: the cursor at frame i's start (i = (frame_slot + 1) % 3 is read)
    uint32_t cursor = 0;               // +0x18: the ring cursor (slots)
    uint32_t allocated_slots = 0;      // +0x20: += slots per allocation
    QueryReportSource source;          // +0x28 (+0x30 base_offset, +0x38 memory)
    uint32_t flag_capacity = 0;        // +0x68: flag bytes (a start at or past it uses flag 0)
    uint8_t* flags = nullptr;          // +0x70: one flag byte per slot; null: the block keeps its flags
    uint32_t block_ring_size = 0;      // +0xd8: the block ring's modulus
    uint32_t block_mark[3] = {};       // +0xdc + 4i: the block index at frame i's start
    uint32_t block_index = 0;          // +0xe8: the next block (cas: (index + 1) % block_ring_size)
    uint32_t status = 0;               // +0xec: see kQueryPoolOverflow (ldset)
    uint32_t allocation_count = 0;     // +0xf0 (ldadd 1)
    uint32_t block_count = 0;          // +0x128: an index at or past it uses block 0
    QueryBlock* blocks = nullptr;      // +0x130: 0x80 bytes each
    uint32_t frame_slot = 0;           // +0x138
};
constexpr uint32_t kQueryPoolOverflow = 1u << 0;   // QueryPool::status: an allocation reached a pending frame's slots

/// The system values the allocator reads
struct QueryAllocGlobals {
    uint64_t device = 0;               // [[g_84cacc98]+0x170]: the NVN device (nvnBufferBuilderSetDevice)
    uint32_t* live_buffers = nullptr;  // [[g_84ca2d60]+0xd34]: -1 per finalized, +1 per initialized buffer (ldadd)
    uint32_t frame = 0;                // w[[g_84e9fc78]+0xc] (the frame counter, QueryGlobals::frame)
};

// ---- the instance buffer the LOD nibbles go to ([I+0x10]) -----------------------------------------------------------

/// Its vtable (guest code addresses)
struct LodBufferVtable {
    uint64_t alignment = 0;            // +0x28: the element alignment
};

/// [I+0x10] (game logic / system: the instance set's buffer; the same object as render::InstanceBuffer)
struct LodBuffer {
    const LodBufferVtable* vtable = nullptr;   // +0x00
    uint8_t* cpu_map = nullptr;        // +0x18
    uint64_t pool_offset = 0;          // +0x20: the same element's address in the pool's terms
    const GpuMemoryPool* pool = nullptr;   // +0x30: null: no flush
    uint32_t element_size = 0;         // +0x40
    uint16_t unk_48 = 0;               // +0x48: times unk_4a >> 4 in the flush's element index (meaning unknown)
    uint8_t unk_4a = 0;                // +0x4a
    uint32_t field_alignment = 0;      // +0x88: the alignment when the vfunc is LodFlushGlobals::field_alignment_fn
};

/// The system values the flush reads
struct LodFlushGlobals {
    uint64_t default_alignment_fn = 0; // g_84cb56e0: the vfunc whose alignment is 0x100 (devirtualized)
    uint64_t field_alignment_fn = 0;   // g_84cb4fa8: the vfunc returning LodBuffer::field_alignment (devirtualized
                                       // in the second computation only)
    uint32_t lod_member_offset = 0;    // w[[[[g_84cb5a08]]+0xa0]]+0x64]: render::InstanceMemberLayout member 8's offset
};

/// Instance::unk_78 bits the flush sets by the buffer slot's low bits (h[I+0x88] & 3; meaning unknown)
namespace InstanceStateBit {
constexpr uint64_t kSlot1 = 1ull << 8;    // set for slot bits 1, 2, 3; cleared for 0
constexpr uint64_t kSlot0 = 1ull << 26;   // set for slot bits 0, 2, 3; cleared for 1
constexpr uint64_t kNotSlot2 = 1ull << 44;   // set for slot bits 0, 1, 3; cleared for 2
}  // namespace InstanceStateBit

// ---- the cull arena ([[g_84cb5a10]]) ------------------------------------------------------------------------------

/// One 0x18-byte slot of the arena array; a core's low-water update reads slot c's unk_08 and cursor and slot c + 1's
/// first two words (0x81236100..0x81236134; meaning unknown)
struct ArenaSlot {
    uint32_t unk_00 = 0;               // +0x00
    uint32_t unk_04 = 0;               // +0x04: the previous slot's core low-water word
    uint32_t unk_08 = 0;               // +0x08
    uint32_t unk_0c = 0;               // +0x0c (not read)
    uint64_t cursor = 0;               // +0x10: the visible entries' cursor (CullGlobals::arena_cursor)
};

/// The system values the commit reads
struct ArenaGlobals {
    ArenaSlot* slots = nullptr;        // [[g_84cb5a10]]
    uint32_t core_tls_slot = 0;        // w[g_84e9f7ac]: the TLS slot holding core + 1
};

// ---- the hooks ----------------------------------------------------------------------------------------------------

struct BookkeepingHooks {
    /// [[B]+0x28] called with B (not a default): the buffer's alignment
    virtual int32_t call_alignment(uint64_t fn, const LodBuffer& b) = 0;
    /// nvnMemoryPoolGetFlags (pfn [g_84cad820])
    virtual uint32_t memory_pool_flags(const GpuMemoryPool& p) = 0;
    /// nvnMemoryPoolFlushMappedRange (pfn [g_84cadbd0])
    virtual void memory_pool_flush(const GpuMemoryPool& p, uint64_t offset, uint64_t size) = 0;
    /// nvnMemoryPoolInvalidateMappedRange (pfn g_84d67398, read directly)
    virtual void memory_pool_invalidate(const GpuMemoryPool& p, uint64_t offset, uint64_t size) = 0;
    /// nvnBufferFinalize(B+0x50) (pfn [g_84cad828])
    virtual void buffer_finalize(QueryBlock& b) = 0;
    /// the builder on the stack: nvnBufferBuilderSetDevice(device), SetDefaults, SetStorage(memory, offset, size),
    /// then nvnBufferInitialize(B+0x50, builder) (pfns [g_84cad808] / [g_84d67450], [g_84cad800], [g_84cad810],
    /// [g_84cad818]), in this order
    virtual void builder_set_device(uint64_t device) = 0;
    virtual void builder_set_defaults() = 0;
    virtual void builder_set_storage(const GpuMemoryPool* memory, uint64_t offset, uint32_t size) = 0;
    virtual void buffer_initialize(QueryBlock& b) = 0;
    /// os_get_tls_value 0x851095f0
    virtual uint64_t tls_value(uint32_t slot) = 0;
    /// nn::os::GetCurrentCoreNumber
    virtual int32_t core_number() = 0;

protected:
    ~BookkeepingHooks() = default;
};

// ---- the functions ------------------------------------------------------------------------------------------------

/// cull_query_block_alloc 0x8366d570: a block of `slots` slots (slots >= 1; 0 clears no flags); returns the block
QueryBlock& query_block_alloc(QueryPool& pool, int32_t slots, const QueryAllocGlobals& g, BookkeepingHooks& h);

/// cull_query_result_read 0x8356ae30: the report of slot a3 + a2 · slots_per_row into res; res != 0
bool query_result_read(const QueryBlock& b, uint64_t& res, int32_t a2, int32_t a3, BookkeepingHooks& h);

/// cull_instance_lod_flush 0x835b21f0 on I and its buffer B = [I+0x10] (read only with InstanceFlag::kLodChanged)
void instance_lod_flush(Instance& i, const LodBuffer& b, const LodFlushGlobals& g, BookkeepingHooks& h);

/// cull_arena_commit 0x81236090: the list's entries committed in arena slot `arena`
void arena_commit(const VisibleList& list, int32_t arena, const ArenaGlobals& g, BookkeepingHooks& h);

}  // namespace hr::port::cull
