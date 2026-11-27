// Verified against 0x8363c470 .. 0x8363c96c by line on 2026-11-27: 0 deviations fixed (on the literal form,
//   hr/port/cull_instances_view.{h,cpp} and hr/port/ccs_view_cull_variants.{h,cpp}; this file is its readability pass,
//   object code identical: work/handover/tools/port_neutral.py)
//   (0x8363c95c..0x8363c96c, the occluder-bits block past the named end, included; b.hi / b.pl taken on NaN, b.gt /
//   b.mi / fcsel gt not, as ported.)
//   The template entries: entry 76 by line; each entry bit by a register-normalized diff against entries that differ
//   in it: last 77, first 78 (G0 + G1), 66 (neither), 70 (G0), 74 (G1), 67 (first and last), G2 80, G3 32 / 124, no G4
//   0 / 16; the 128 table words dumped (79 0x812342c0, 111 0x83647b20 outside the template's address run).
//
// Translation unit: 0x8363c470, one engine function: cull_instances_view and its template instances are the entries
// of one C++ template (the code pointers of the table 0x84c2f838, around 0x83628cb0..0x8364f5d0); the next ported
// function, cull_model_views_0 0x8364f5d0, lies 50 functions on. Likely original unit (I): the instance culler of the
// cull subsystem (a template over the view-test, cascade and query options).
//
// The per-view instance cull: cull_instances_view(model, ctx, a2, a3, flags, arena) (319 instructions). For each
// instance of the model's instance set: the view record, the near test, the 4 side planes, the occluder, then the LOD
// (lod::choose_instance_lod), the LOD nibble, the read-back request and the view's visible list.
// docs/graphics/shadows.md "Recipe: the per-view instance cull" is the prose. Callers: none by bl; the model view
// loop through the cull function table 0x84c2f838 (entry e = 4·(index & 31) + (first view ? 2 : 0) + (last view ? 1 :
// 0)); cull_instances_view is entry 76 (group 19, a middle view). cull_instances_view_entry<E> is the template with
// the parts each entry bit selects:
//
//   e bit 0 (last view): cull_instance_lod_flush(I) for an instance with records but not drawn or not in the view
//                 (then the next instance; entry 77 0x8363cb0c b.eq 0x8363caf4), and after the LOD nibble.
//   e bit 1 (first view): each instance with records gets the query tail on its record right after the mask is
//                 cleared (before the draw test): group bit 0 cull_query_rotate, bit 1 the allocation, both
//                 cull_query_rotate_pair, none the query words zeroed. Middle and last entries do not read group bits
//                 0, 1: entries 64, 68, 72, 76 are the same code.
//   group bit 2:  after the tests: when the mask has the record's view bits, InstanceFlag::kEntryFrom90 and the
//                 instance's depth bits object: the context's max depth below the view's near flag depth sets the
//                 view's bit there and RecordFlag::kNearDepth, else clears the view's bit.
//   group bit 3:  cull_cascade_mask_instance on the instance's sphere with its screen size.
//   group bit 4:  the view tests (near, the 4 side planes, the occluder with CullFlag::kOccluderBit). Without it no
//                 test: the instance's mask is the full mask (the occluder is never read).
//   Entries 79 (0x812342c0..0x81236088, cull_cpu_occlusion_reader) and 111 (0x83647b20..0x83649a5c; the label
//   cull_instances_view_e111, formerly ubo_transient_buffer_wrap) are the single-view entries of groups 19 and 27, placed apart with every
//   callee inlined (cull_query_rotate_pair, cull_query_block_alloc, the occluder sphere test, the LOD choice, nibble,
//   flush, visible list add; 111 also cull_cascade_mask_instance and cull_arena_commit): the template's operations in
//   its order (two plane maxima, C), so they dispatch through the table like the others.
//
// cull_instances_view's structs (InstanceCullModel, InstanceCullView, InstanceCullContext) are the subsets entry 76
// reads, in the host layout it was verified with; the template entries take the view loop's full ViewCullRecord /
// CullView (cull/types.h). Both mirror the same engine objects.
//
// Where the hand port in hr/renderer.cpp ("the main view's per-instance cull") differs from this code: it uses the
// occluder path's near test (near > r - z) and view x / y (the y product rounded) for every view; without an occluder
// the code tests near - r > -z and rounds the x product instead. Its plane max drops a NaN (fmaxv keeps it: culled)
// and its near test keeps an unordered compare (b.hi culls). No occluder test, no query object adjust (vfunc 0 under
// ModelQueryFlag::kMoveSphere). A culled instance there is dropped; here it loses only its view bit(s) and keeps its
// other bits, LOD and list entry. The occluder's bits into LodQuery::occluder_bits, the minimum LOD, n = 1 without
// CullFlag::kLodCount, inv_tan_half_fovy (there from std::tan) and the context maxima, read-back queue and LOD nibble
// are not there.
#pragma once

#include <cstdint>

#include "port/cull/bookkeeping.h"
#include "port/cull/model_sphere.h"
#include "port/cull/occluder_sphere.h"
#include "port/cull/types.h"
#include "port/cull/visible_list.h"
#include "port/lod/instance_lod.h"

namespace hr::port::cull {

/// M = [model+0x48], the instance set (port: the instance set update)
struct InstanceSet {
    Instance* const* instances = nullptr;     // +0x10: instance_count entries
    uint16_t instance_count = 0;              // +0x24
    uint32_t view_count = 0;                  // +0x30: a view at or past it uses list 0
    VisibleList* visible_lists = nullptr;     // +0x38: one header per view (0x10 bytes each)
};

/// [model+0x38] / [ctx+8] as cull_instances_view reads it (ModelCullParams in full)
struct CameraIndexParams {
    uint8_t camera_index = 0;                 // +0x22: the camera record index k; also the mask bit a culled instance
                                              // loses (0: bits 0 and 1)
};

/// x0, the model (port: the model)
struct InstanceCullModel {
    uint16_t query_flags = 0;                 // +0x12: see ModelQueryFlag (kMoveSphere)
    uint8_t lod_count = 0;                    // +0x17
    const CameraIndexParams* params = nullptr;   // +0x38
    const uint8_t* lod_tables = nullptr;      // +0x40: 0x100 bytes per view (lod::LodQuery::lod_table)
    InstanceSet* instance_set = nullptr;      // +0x48
    const lod::SceneLodSettings* lod_owner = nullptr;   // +0x88
    const void* query_object = nullptr;       // &model+0x90 (the hooks' this)
};

/// [x1+0], the view as cull_instances_view reads it (CullView in full; game logic: cull_view_setup)
struct InstanceCullView {
    uint16_t view_index = 0;                  // +0x000
    float view_depth_limit = 0;               // +0x008: lod::LodQuery::view_depth_limit
    const CameraRecord* const* cameras = nullptr;   // +0x018 + 8k, k < 28 (cull_view_setup 0x807cd6bc..)
    const Occluder* occluder = nullptr;       // +0x818: read only with CullFlag::kOccluderBit (0x8363c4c8)
};

/// x1, the cull context as cull_instances_view reads it (ViewCullRecord in full; written by the view loop)
struct InstanceCullContext {
    const InstanceCullView* view = nullptr;           // +0x00
    const CameraIndexParams* model_params = nullptr;  // +0x08
    uint32_t mask = 0;                // +0x10: the instance's mask (written), at the end the OR of the visible masks
    uint8_t flags = 0;                // +0x1b: bit 0: a visible instance had InstanceFlag::kContext
    float max_depth = 0;              // +0x1c: max(z + r) over the tested instances
    uint32_t full_mask = 0;           // +0x24
    float max_screen_size = 0;        // +0x28: over the tested instances
    uint8_t min_lod = 0;              // +0x2c
};
constexpr uint8_t kContextHadFlaggedInstance = 1u << 0;   // InstanceCullContext::flags / ViewCullRecord::flags bit 0

// ---- the read-back requests (x3 = the calc context K) -------------------------------------------------------------

/// What a read-back entry names (ReadbackEntry::kind). Named constants of a uint8_t, not an enum class: the field is
/// a byte the code stores before it loads the model pointer, and a char-typed store may alias that load (the literal
/// form's order; an enum class store would let the compiler hoist the load)
namespace ReadbackKind {
constexpr uint8_t kModel = 0;      // the view loop's model-level record
constexpr uint8_t kInstance = 1;   // an instance
}  // namespace ReadbackKind

/// A read-back queue entry (16 bytes)
struct ReadbackEntry {
    uint8_t kind = ReadbackKind::kModel;        // +0x00: see ReadbackKind
    const void* subject = nullptr;              // +0x08: the Instance or the model
};

/// A read-back queue (record + 0x54e8 + 0x18k)
struct ReadbackQueue {
    uint32_t capacity = 0;                    // +0x00
    ReadbackEntry* entries = nullptr;         // +0x08
    uint32_t counter = 0;                     // +0x10 (ldadd in the engine)
};

/// A view's read-back record (K+0x138 + 0x5548·view; game logic, the reader unknown)
struct ReadbackRecord {
    uint16_t flags = 0;                       // +0x54dc: see kReadbackRequested (both bits: queue)
    uint8_t queue_index = 0;                  // +0x54e1
    ReadbackQueue* queues = nullptr;          // the queues inline at +0x54e8 (0x18 bytes each; 0x81235874)
};

/// ReadbackRecord::flags: bits 9 and 10, both set: a view may queue read-back requests (meaning I)
constexpr uint32_t kReadbackRequested = 0x600;

/// x3 / K: the read-back set
struct ReadbackSet {
    uint32_t record_count = 0;                // +0x130: a view at or past it uses record 0
    ReadbackRecord* records = nullptr;        // +0x138
};

/// The system values the cull reads (besides lod::LodGlobals)
struct CullGlobals {
    VisibleEntry* arena_cursor = nullptr;     // [[g_84cb5a10] + 0x18·arena + 0x10] (ArenaGlobals::slots[arena].cursor)
    uint32_t frame_parity = 0;                // w[[[g_84ca6db8]]+0xc] (bit 0, I)
    // the template entries' bookkeeping (cull/bookkeeping.h; cull_instances_view (entry 76) calls the
    // cull_arena_commit hook instead)
    LodFlushGlobals lod_flush;                // instance_lod_flush (the last-view entries)
    ArenaGlobals arena;                       // arena_commit
    BookkeepingHooks* hooks = nullptr;
};

/// The query object's adjust record for an instance (sp+0xb0..+0xf7)
struct InstanceQuery {
    QueryKind kind = QueryKind::kSphere;      // +0x00
    const InstanceCullModel* model = nullptr; // +0x08
    const Instance* instance = nullptr;       // +0x10
    uint64_t unk_18 = 0;                      // +0x18
    uint32_t view_index = 0;                  // +0x20
    const CameraRecord* camera = nullptr;     // +0x28
    float* sphere = nullptr;                  // +0x30: the sphere copy (x, y, z, r); the hook may change it
    uint64_t unk_38 = 0, unk_40 = 0;          // +0x38, +0x40
};

/// Hook (virtual, [[model+0x90]+0] called with model+0x90 and the record): may rewrite the sphere copy
void query_object_adjust(const void* query_object, InstanceQuery& args);

/// Hook: cull_arena_commit 0x81236090 (45 instructions, 127 callers) for cull_instances_view (entry 76, which hr's
/// renderer runs without an arena): commits the list's count · 0x28 bytes of the arena slot (the cursor advances and
/// is 64-byte aligned) and updates the slot's per-core low-water mark; no draw-set effect. Ported as arena_commit
/// (cull/bookkeeping.h), which the template entries call.
void cull_arena_commit(const VisibleList& list, int32_t arena);

/// cull_instances_view 0x8363c470 (entry 76): true when some instance stayed visible (ctx.mask the OR of their masks)
bool cull_instances_view(const InstanceCullModel& model, InstanceCullContext& ctx, ReadbackSet* readback,
                         uint32_t flags, int32_t arena, const lod::LodGlobals& lg, const CullGlobals& cg);

// ---- the template entries ------------------------------------------------------------------------------------------

/// [I+0x90] with InstanceFlag::kEntryFrom90, and [model+0x50] (game logic, the owner unknown)
struct NearViewBits {
    uint16_t near_views = 0;   // +0x12: the views whose max z + r was below CullView::near_flag_depth (group bit 2;
                               // the model view loop's index bits 2 and 4)
};

/// The arguments of one entry (x0 model, x1 R, w2 the tested view count, x3 K, w4 the flags & 0xffff, w5 the arena)
struct InstanceCullArgs {
    const InstanceCullModel* model = nullptr;   // the fields cull_instances_view reads
    const void* self = nullptr;                 // the model, for its vfunc hooks (+0x1e8, +0x1f0)
    ViewCullRecord* record = nullptr;
    int32_t count = 0;
    ReadbackSet* readback = nullptr;            // K (+0x130, +0x138)
    const CascadeContext* cascades = nullptr;   // K+0xae0
    uint32_t flags = 0;
    int32_t arena = 0;
};

/// The storage of an instance record's words +0x20..+0x3f (beside InstanceViewRecord): the integration's
QueryRecordTail& instance_record_tail(Instance& i, uint32_t view);

/// The pointer [I+0x90] (game logic, the owner unknown)
NearViewBits* instance_depth_bits(const Instance& i);

/// Hook: the instance's buffer [I+0x10] (Instance::unk_10 holds its address) as instance_lod_flush (cull/bookkeeping.h)
/// reads it; called only with InstanceFlag::kLodChanged
const LodBuffer& instance_lod_buffer(const Instance& i);

/// One entry e (0..127)
template <uint32_t E>
bool cull_instances_view_entry(const InstanceCullArgs& a, const lod::LodGlobals& lg, const CullGlobals& cg,
                               const QueryGlobals& qg);

/// The table 0x84c2f838
uint32_t cull_instances_view_call(uint32_t entry, const InstanceCullArgs& a, const lod::LodGlobals& lg,
                                  const CullGlobals& cg, const QueryGlobals& qg);

}  // namespace hr::port::cull
