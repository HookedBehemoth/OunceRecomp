// Verified against 0x807f75e0 .. 0x807fad78 (ported parts), 0x807fb000 .. 0x807fc118 by line on 2026-11-27: 2 deviations fixed; work parts edit checked on 2026-11-27: 0 deviations
//   (see ground_select.cpp; math_logf is port/math/logf.h)
// The TeraTerrain Ground stage's patch selection: span 0x807f75e0..0x807fc11c, the stage's vfunc +0x40
// tera_ground_select (0x807f75e0), the seam list sort f_807fae40 (0x807fae40, not ported here) and
// tera_ground_node_test (0x807fb000). Likely original unit: the Ground stage class of TeraTerrain (I).
//
// What it does (C unless marked): tera_view_select (0x80a3c4cc) calls the stage once per view. The stage walks the
// scene's node quadtree breadth first from the root. Each node, and each virtual quarter of a node that has no
// resident children, is tested by tera_ground_node_test against the eye: a node far enough away (or small enough,
// or deep enough) is a leaf, a node beyond the view's cull distance gets no record. Every tested node that is not
// culled gets a 0x80-byte record, filed in a bucket by level; the buckets are then flattened (deepest level first)
// into the stage's record list at +0xa8. Leaf records are the drawn patches (I: the 32 grid; a leaf whose distance
// lies beyond the previous level's range end is drawn one level coarser, the "half" bit, I: the 16 grid).
//
// Inputs. File data (I): the node quadtree, the per-node resources' height ranges and height-bound grids, the scene
// transform (+0x18..+0x38), the view's distance ranges (tera_scene_view_setup). Game-logic state that must come
// from a capture (I): the residency bitsets and resource readiness (streaming), the eye, the resolution at the view
// context +0x14, the record capacities, the stage flags at +0x468.
#pragma once

#include <cstdint>

#include "port/math/logf.h"

namespace hr::port::terrain {

// ---- flags ----

/// The node's first byte (C: the and #0xf, ubfx #4 #3 and sxtb / tbnz #31 reads)
enum class NodeBits : uint8_t {
    kLevelMask = 0x0f,       // the node's quadtree level
    kChildShift = 4,         // bits 4..6: the child index in the parent (0..3)
    kChildMask = 0x70,
    kHasData = 0x80,         // I: the node carries its own patch; a real node without it is skipped by the walk
};

/// The record's +5 byte (C: node_test 0x807fbdb8..0x807fbffc)
enum class RecordFlag : uint8_t {
    kClassMask = 0x03,       // the distance class 0..2 (2 = not classified)
    kHalf = 0x04,            // the distance lies beyond the previous level's range end (I: drawn one level coarser)
    kLeaf = 0x08,            // a drawn patch
};

/// The stage's +0x468 byte (C: 0x807f75e0, 0x807f795c)
enum class StageFlag : uint8_t {
    kActive = 0x02,          // the stage selects at all; also the return value
    kHeapWork = 0x04,        // the work lists and buckets are allocated per call instead of kept at +0xf0
};

/// The resource's +0x14 word (C)
enum class ResourceFlag : uint32_t {
    kReady = 1u << 2,        // the resource counts as present regardless of its state word
    kInvalidate = 1u << 12,  // the CPU copies of its memory pools must be invalidated before reading
};

/// The scene's +0 word (C: ubfx #9 at 0x807f79f4)
enum class SceneFlag : uint32_t {
    kClassify = 1u << 9,     // leaf records get a distance class
};

// ---- the data the walk reads ----

struct NvnMemoryPool;    // opaque: NVNmemoryPool

/// One level of a resource's height-bound grid (0x20 bytes at data +0x4e0 + 32k)
struct HeightBoundsLevel {
    const uint8_t* texels;     // +0x00
    uint32_t size;             // +0x08 (the level's bytes: dims x stride, f_802fa780 / f_802fa900; node_test reads
                               // level 0's as the bias subtracted when +0x4d8 is 0, never in OoT)
    uint16_t format;           // +0x0c (read from level 0 only: the texture format)
    uint8_t texel_stride;      // +0x0e
    uint8_t unk_0f;
    uint16_t dim_x;            // +0x10
    uint16_t dim_z;            // +0x12
    uint16_t scale_x;          // +0x14
    uint16_t scale_z;          // +0x16
    float offset_x;            // +0x18
    float offset_z;            // +0x1c
};
static_assert(sizeof(HeightBoundsLevel) == 0x20);

/// A resource's data object (resource +8): the memory pools of its maps and the hierarchical height bounds
struct TeraResourceData {
    uint8_t unk_000[0x2d0];
    uint64_t map0_offset;            // +0x2d0
    uint8_t unk_2d8[0x8];
    NvnMemoryPool* map0_pool;        // +0x2e0
    uint8_t unk_2e8[0x8];
    uint64_t map1_offset;            // +0x2f0
    uint8_t unk_2f8[0x8];
    NvnMemoryPool* map1_pool;        // +0x300
    uint8_t unk_308[0x18];
    uint64_t map0_size;              // +0x320
    uint8_t unk_328[0x4];
    uint32_t map1_size;              // +0x32c
    uint8_t unk_330[0x4d8 - 0x330];
    uint8_t bounds_layer_count;      // +0x4d8 (the sampler's header starts here): the descriptor's ((+6 >> 12) & 7) + 1
                                     // (f_802fa780 / f_802fa900 header byte +0, copied by f_802fa070), never 0: the
                                     // node test's bias when it is 0 is not taken
    uint8_t bounds_level_count;      // +0x4d9
    uint8_t unk_4da[0x6];
    HeightBoundsLevel bounds[16];    // +0x4e0 (U: the level count's upper bound)
};
static_assert(__builtin_offsetof(TeraResourceData, bounds_layer_count) == 0x4d8);
static_assert(__builtin_offsetof(TeraResourceData, bounds) == 0x4e0);

/// One streamed resource of a node (node +0x10[k])
struct TeraResource {
    uint8_t unk_00[0x8];
    TeraResourceData* data;    // +0x08
    uint8_t unk_10[0x4];
    uint32_t flags;            // +0x14 (ResourceFlag)
    uint32_t state;            // +0x18 (ready when nonzero with the top two bits clear)
    int16_t height_lo;         // +0x1c (fixed point, /16384, of the view's height range)
    int16_t height_hi;         // +0x1e
};
static_assert(sizeof(TeraResource) == 0x20);

/// A quadtree node (the tscb's area tree)
struct TeraNode {
    uint8_t bits;              // +0x00 (NodeBits)
    uint8_t unk_01;
    uint16_t id;               // +0x02 (the residency bit index)
    uint32_t serial;           // +0x04 (low 30 bits: the scene serial at creation; node_ids.h sorts by them)
    uint32_t path;             // +0x08 (the child indices from the root, base 4; node_ids.h)
    uint32_t resource_mask;    // +0x0c (bit k: resource slot k is present)
    TeraResource** resources;  // +0x10 (packed: the present slots in order)
    TeraNode* parent;          // +0x18
    TeraNode* children[4];     // +0x20
    char name[10];             // +0x40 ("%X%X%08X" of the size's lz, the depth and the path, cut to 10; node_init.h)
    uint8_t name_end;          // +0x4a (0)
    uint8_t name_length;       // +0x4b
    uint32_t name_hash;        // +0x4c (~crc32 of the name's bytes)
    uint8_t unk_50[0x8];       // +0x50 (zeroed at allocation)
};
static_assert(__builtin_offsetof(TeraNode, name) == 0x40);
static_assert(__builtin_offsetof(TeraNode, name_hash) == 0x4c);
static_assert(sizeof(TeraNode) == 0x58);   // the allocation (f_80a36910)

/// A texture descriptor of the scene (scene +0x88[i])
struct TeraDescriptor {
    uint8_t id;                // +0x00
    uint8_t slot;              // +0x01 (the resource slot bit)
    uint16_t texels;           // +0x02 (the tile's texel count)
    uint8_t border;            // +0x04
};

/// The streaming residency (stage +0x418)
struct TeraResidency {
    const uint64_t* bitsets[2];         // +0x000 (two u64 words per 64 node ids; the first is tested by the walk)
    uint8_t unk_010[0x7c - 0x10];
    int32_t list_a_count;               // +0x07c
    TeraDescriptor** list_a;            // +0x080
    uint8_t unk_088[0x10c - 0x88];
    int32_t list_b_count;               // +0x10c
    TeraDescriptor** list_b;            // +0x110
    uint8_t unk_118[0x448 - 0x118];
    uint8_t flags;                      // +0x448 (bit 1: which bitset is current)
};
static_assert(__builtin_offsetof(TeraResidency, list_a) == 0x80);
static_assert(__builtin_offsetof(TeraResidency, list_b) == 0x110);
static_assert(__builtin_offsetof(TeraResidency, flags) == 0x448);

/// The tera scene data (the stage's a1)
struct TeraScene {
    uint32_t flags;                     // +0x00 (SceneFlag)
    uint8_t unk_04[0x3];
    uint8_t max_level;                  // +0x07
    TeraNode* root;                     // +0x08
    uint8_t unk_10[0x8];
    float root_x;                       // +0x18
    float root_z;                       // +0x1c
    float root_size;                    // +0x20
    float world_scale;                  // +0x24
    uint8_t unk_28[0x8];
    float offset_x;                     // +0x30
    uint8_t unk_34[0x4];
    float offset_z;                     // +0x38
    uint8_t unk_3c[0x50 - 0x3c];
    int32_t node_count;                 // +0x50 (the id table's length; node_ids.h)
    uint8_t unk_54[0x4];
    TeraNode** node_table;              // +0x58 (id -> node; node_ids.h)
    int32_t list_count;                 // +0x60 (the nodes of the deepest level's ids, sorted by serial)
    int32_t list_capacity;              // +0x64
    TeraNode** list;                    // +0x68
    uint8_t unk_70[0x8];
    void** views;                       // +0x78 (the tera views [3]: node_ids.cpp tests their +0x10)
    int32_t descriptor_count;           // +0x80
    TeraDescriptor** descriptors;       // +0x88
    uint8_t unk_90[0x1e28 - 0x90];
    uint32_t view_count;                // +0x1e28
    uint8_t unk_1e2c[0x1e48 - 0x1e2c];
    uint16_t level_ends[16];            // +0x1e48 (the id count through level l, cumulative; node_ids.h)
    uint8_t unk_1e68[0x2db1 - 0x1e68];
    uint8_t request_levels;             // +0x2db1 (f_80a34640's level count)
    uint8_t unk_2db2[0x2];
    uint32_t serial;                    // +0x2db4 (the next node serial; tree building)
};
static_assert(__builtin_offsetof(TeraScene, offset_z) == 0x38);
static_assert(__builtin_offsetof(TeraScene, node_table) == 0x58);
static_assert(__builtin_offsetof(TeraScene, list) == 0x68);
static_assert(__builtin_offsetof(TeraScene, views) == 0x78);
static_assert(__builtin_offsetof(TeraScene, descriptors) == 0x88);
static_assert(__builtin_offsetof(TeraScene, view_count) == 0x1e28);
static_assert(__builtin_offsetof(TeraScene, level_ends) == 0x1e48);
static_assert(__builtin_offsetof(TeraScene, request_levels) == 0x2db1);
static_assert(__builtin_offsetof(TeraScene, serial) == 0x2db4);

/// One distance class's range in the view parameters
struct TeraClassRange {
    float start;
    float end;
};

/// The view parameter block (view +0xc; filled by tera_scene_view_setup 0x80a39c40)
struct TeraViewParams {
    uint8_t unk_00[0x4];
    float cull_distance;                // +0x04
    TeraClassRange class_ranges[3];     // +0x08 (read up to index 4 by node_test's promotion, as raw bytes)
    float height_lo;                    // +0x20
    float height_hi;                    // +0x24
    int8_t child_ascend;                // +0x28 (the walk tests a child's ancestor this many levels up)
    uint8_t unk_29;
    int8_t min_level_cap;               // +0x2a
    int8_t max_level_cap;               // +0x2b
    uint8_t unk_2c;
    uint8_t min_class;                  // +0x2d
    uint8_t mode_3d;                    // +0x2e (1: the 3D eye distance with corner heights; bit 0 also gates the
                                        //  cross-level neighbour search and the corner stitching)
};
static_assert(__builtin_offsetof(TeraViewParams, mode_3d) == 0x2e);

/// The view context tera_view_select hands the stage (a2)
struct TeraViewContext {
    TeraViewParams* view;               // +0x00 (view +0xc)
    float eye[3];                       // +0x08
    uint32_t resolution;                // +0x14 ([[view+0x128]] vfunc +0x60)
    uint32_t record_base;               // +0x18 (0: the first record index)
};

/// One LOD range (the stage vfunc +0x28's table: +4 the leaf size, +8 the pairs per level)
struct TeraLodRange {
    float start;
    float end;
};
struct TeraLodRanges {
    uint8_t unk_00[0x4];
    float leaf_size;                    // +0x04
    TeraLodRange levels[16];            // +0x08 (U: the count)
};

// ---- the records ----

struct TeraRecord {
    uint16_t index;                     // +0x00
    uint16_t parent_index;              // +0x02 (the record index of the node whose test pushed this one)
    uint8_t level;                      // +0x04 (decremented after the walk when kHalf)
    uint8_t flags;                      // +0x05 (RecordFlag)
    uint8_t unk_06[0x2];
    float centre[2];                    // +0x08 (x, z)
    float size;                         // +0x10
    float height_min;                   // +0x14
    float height_max;                   // +0x18
    uint8_t unk_1c[0x4];
    uint8_t unk_20[0x8];                // +0x20 (the texture phase writes +0x20 / +0x22 / +0x24)
    uint64_t unk_28;                    // +0x28 (0)
    uint16_t u_half;                    // +0x30 (half float: u0 - scale / 2)
    uint16_t v_half;                    // +0x32
    float uv_scale;                     // +0x34
    TeraNode* node;                     // +0x38 (the texture phase walks it to the first resident ancestor)
    float distance;                     // +0x40
    float far_distance;                 // +0x44 (leaf only: the farthest corner; else 0)
    float corner_heights[4];            // +0x48
    TeraRecord* neighbours[4];          // +0x58 (-z, -x, +x, +z; filled after the walk)
    uint64_t unk_78;                    // +0x78 (0)
};
static_assert(sizeof(TeraRecord) == 0x80);

/// The stage's record pool (stage +0xd0)
struct TeraRecordPool {
    uint32_t capacity;                  // +0x00
    uint8_t unk_04[0x4];
    TeraRecord* records;                // +0x08
};

/// One bucket: up to 32 pages of 128 record pointers
struct TeraBucket {
    TeraRecord** pages[32];             // +0x000
    int32_t page_index;                 // +0x100 (-1 when empty)
    int32_t page_count;                 // +0x104 (the entries in the current page)
};
static_assert(sizeof(TeraBucket) == 0x108);

/// The bucket store: its own page pool at +0 (the pool pointer at +0x10 points back to it)
struct TeraBucketStore {
    uint32_t page_capacity;             // +0x00
    uint8_t unk_04[0x4];
    TeraRecord** pages;                 // +0x08 (0x400 bytes a page)
    TeraBucketStore* pool;              // +0x10
    int32_t pages_used;                 // +0x18
    uint8_t unk_1c[0x4];
    uint32_t bucket_count;              // +0x20 (40)
    uint8_t unk_24[0x4];
    TeraBucket* buckets;                // +0x28
    void* allocator;                    // +0x30
};
static_assert(sizeof(TeraBucketStore) == 0x38);

/// A walk item (0x40 bytes)
struct TeraWorkItem {
    TeraNode* node;                     // +0x00 (the free list's next when recycled)
    TeraNode* ancestor;                 // +0x08 (the texture ancestor; 0 for a real node, found again)
    uint32_t parent_index;              // +0x10
    uint32_t level;                     // +0x14
    float centre[2];                    // +0x18
    float size;                         // +0x20
    float uv[3];                        // +0x24 (u, v, scale within the node)
    float height_uv[3];                 // +0x30 (u, v, size within the ancestor's height data)
};
static_assert(sizeof(TeraWorkItem) == 0x40);

/// A walk list
struct TeraWorkList {
    int32_t count;                      // +0x00
    int32_t capacity;                   // +0x04
    TeraWorkItem** items;               // +0x08
    TeraWorkItem* free_head;            // +0x10
    uint8_t unk_18[0x8];
};
static_assert(sizeof(TeraWorkList) == 0x20);

/// The persistent work state (stage +0xf0)
struct TeraWorkState {
    TeraBucketStore* buckets;           // +0x00
    TeraWorkList lists[2];              // +0x08, +0x28
};

/// The walk's work: the persistent state's parts, or the three heap objects of the kHeapWork path (the engine keeps
/// them in registers / the stack, C: x12 / x28 / x23 and sp+0x18 / +0x20 / x23 at 0x807f796c)
struct TeraWorkParts {
    TeraBucketStore* buckets;
    TeraWorkList* lists[2];
};

/// The Ground stage (a0); only the fields the selection reads
struct TeraGroundStage {
    void** vtable;                      // +0x000 (+0x28: the LOD ranges)
    uint8_t unk_008[0xa0 - 0x8];
    int32_t record_count;               // +0x0a0
    int32_t record_capacity;            // +0x0a4
    TeraRecord** records;               // +0x0a8
    uint8_t unk_0b0[0xd0 - 0xb0];
    TeraRecordPool pool;                // +0x0d0
    uint8_t unk_0e0[0xf0 - 0xe0];
    TeraWorkState* work;                // +0x0f0
    uint8_t unk_0f8[0x404 - 0xf8];
    int32_t extra_count;                // +0x404
    const uint8_t* extra_ids;           // +0x408
    uint8_t unk_410[0x8];
    TeraResidency* residency;           // +0x418
    uint8_t descriptor_id;              // +0x420
    uint8_t unk_421[0x7];
    TeraDescriptor* descriptor;         // +0x428
    uint8_t unk_430[0x4];
    int32_t extra_descriptor_count;     // +0x434
    TeraDescriptor** extra_descriptors; // +0x438
    uint8_t unk_440[0x468 - 0x440];
    uint8_t flags;                      // +0x468 (StageFlag)
};
static_assert(__builtin_offsetof(TeraGroundStage, pool) == 0xd0);
static_assert(__builtin_offsetof(TeraGroundStage, work) == 0xf0);
static_assert(__builtin_offsetof(TeraGroundStage, residency) == 0x418);
static_assert(__builtin_offsetof(TeraGroundStage, descriptor) == 0x428);
static_assert(__builtin_offsetof(TeraGroundStage, extra_descriptors) == 0x438);
static_assert(__builtin_offsetof(TeraGroundStage, flags) == 0x468);

/// The select context on tera_ground_select's stack (CFA - 0xd0)
struct TeraSelectContext {
    uint8_t min_level;                  // +0x00 (real children are pushed below this level)
    uint8_t max_level;                  // +0x01 (deeper nodes are leaves)
    uint8_t range_min_level;            // +0x02 (0: the range test applies from this level on)
    uint8_t unk_03;
    float leaf_size;                    // +0x04
    const TeraLodRange* ranges;         // +0x08
    float cull_distance;                // +0x10
};

/// Where node_test files records (stack, CFA - 0x110)
struct TeraRecordSink {
    TeraRecordPool* pool;               // +0x00 (stage +0xd0)
    int32_t* record_count;              // +0x08 (stage +0xa0)
    TeraBucketStore* buckets;           // +0x10
    int32_t counter;                    // +0x18 (the next record index)
    uint8_t overflow;                   // +0x1c (bit 0: the pool ran full)
};

/// The two walk lists (stack, CFA - 0xf0)
struct TeraWalkLists {
    TeraWorkList* lists[2];             // +0x00
    TeraWorkList* current;              // +0x10 (the list children are pushed to)
    uint8_t classify;                   // +0x18 (SceneFlag::kClassify)
};

/// node_test's first argument (stack, sp + 0x98 in tera_ground_select)
struct TeraNodeTestArgs {
    uint8_t* unk_00;                    // +0x00 (U: a stack byte, unused by node_test)
    TeraGroundStage* stage;             // +0x08
    TeraViewParams* view;               // +0x10
    const float* eye;                   // +0x18
    TeraSelectContext** context_ref;    // +0x20
    TeraSelectContext* context;         // +0x28
    TeraRecordSink* sink;               // +0x30
    TeraScene** scene_ref;              // +0x38
    TeraWalkLists* lists;               // +0x40
};

/// The height samplers' state (node_test's stack, CFA - 0x58)
struct TeraHeightSampler {
    const uint8_t* bounds;              // +0x00 (resource data +0x4d8)
    uint8_t unk_08;                     // +0x08 (0)
    uint8_t unk_09;                     // +0x09 (1)
    uint8_t texel_info;                 // +0x0a (the format table's byte +0xd)
};
struct TeraHeightSamplerBounded {
    TeraHeightSampler* sampler;         // +0x00
    uint32_t* bound_level;              // +0x08
    TeraViewParams* view;               // +0x10
    float* eye_t;                       // +0x18 (the eye height within the view's height range)
};

// ---- engine functions the integration defines ----

/// math_logf 0x83c61db0 (PLT to the sdk's logf 0x85750910): the level bias's natural log, ported in port/math/logf.h
using math::math_logf;
uint32_t nvn_memory_pool_get_flags(NvnMemoryPool* pool);
void nvn_memory_pool_invalidate_mapped_range(NvnMemoryPool* pool, int64_t offset, int64_t size);
/// g_83f47b44 + 21 * format: the texture format table's entry (21 bytes)
const uint8_t* tera_texture_format_info(uint32_t format);
/// tera_height_sample 0x83ab6580: one height sample of bounds level 0, bilinear (terrain/height_sample.cpp)
float tera_height_sample(TeraViewParams* view, TeraHeightSampler* sampler, float u, float v);
/// tera_height_sample_bounded 0x83ab6450: the eye's t clamped by one texel of a coarser bounds level
/// (terrain/height_sample.cpp)
float tera_height_sample_bounded(TeraHeightSamplerBounded* args, float u, float v);
/// The stage vfunc +0x28: the LOD ranges (the engine's: tera_ground_stage_lod_ranges below; hr hands them over)
TeraLodRanges* tera_ground_lod_ranges(TeraGroundStage* stage);
/// Verified against f_807fae10 / f_807fae20 and the vtables 0x84c77a20 / 0x84c77a98 / 0x84c77bc0 by line on 2026-11-27: 0 deviations
/// fixed. The Ground stage's vfunc +0x28 (vtable 0x84c77a20 +0x28 = f_807fae10, 3 instructions, shared with the
/// vtables 0x84c77a98 / 0x84c77bc0): a tail call of the object's vfunc +0x20, for the Ground stage f_807fae20 (2
/// instructions: add x0, x0, #0x18; ret). The ranges are the stage's own block at +0x18 (leaf size +0x1c, the pairs
/// from +0x20; tera_view_set_size 0x80a3a2d0 and tera_scene_view_setup 0x80a39c40 write them). C: tera_ground_select
/// is referenced by the Ground vtable only (0x84c77a60), so the call there always resolves to this.
inline TeraLodRanges* tera_ground_stage_lod_ranges(TeraGroundStage* stage) {
    return reinterpret_cast<TeraLodRanges*>(reinterpret_cast<uint8_t*>(stage) + 0x18);
}
/// g_84cac5c8: the default descriptor
TeraDescriptor* tera_default_descriptor();
/// 0x807f8614..0x807f88c4: the kHeapWork path's allocations (the bucket store with its 40 buckets reset to page
/// index -1, its page pool of max(2 * ceil(pool capacity / 128), 40) pages, the two lists); in work_heap.cpp
TeraWorkParts tera_ground_work_create(TeraGroundStage* stage);
/// 0x807f898c..0x807f8ac4: the kHeapWork path's frees; in work_heap.cpp
void tera_ground_work_destroy(TeraGroundStage* stage, TeraWorkParts work);
/// 0x807f9c78..0x807f9f9c: the corner height stitching from the neighbours (view mode_3d bit 0); in
/// ground_select_post.cpp
void tera_ground_stitch_heights(TeraGroundStage* stage);
/// The neighbour links (0x807f8ad0..0x807f9944) and the leaf textures (0x807f9a54..0x807fa4c8) are
/// ground_select_post.h's tera_ground_link_neighbours_grid / tera_ground_leaf_textures_grid. The out-of-line blocks in this span (and in 0x807f9b14..0x807f9c74) that
/// belong to the ported parts are ported with them: 0x807f9ae0..0x807f9b20 (the decrement's remainder),
/// 0x807f9b9c / 0x807f9c2c..0x807f9c64 / 0x807f9fa4..0x807f9fb8 (descriptor default, round saturation),
/// 0x807f9fbc..0x807fa03c (the flatten's full pages)
/// 0x807fa4cc..0x807fad70: the seam lists (stage +0xb0 / +0xc0, sorted by f_807fae40) and the LOD rows at stage
/// +0x230..+0x3f8, the uniform buffer pointers from the frame parity; in ground_select_post.cpp
void tera_ground_seams_and_rows(TeraGroundStage* stage, TeraScene* scene, TeraViewContext* ctx, uint32_t stage_index,
                                uint32_t frame_parity);

// ---- the port ----

/// 0x807fb000: one node (or virtual quarter) against the eye; files its record; true when the walk stops here
bool tera_ground_node_test(float size, float u0, float v0, float uv_scale, float height_u, float height_v,
                           float height_uv_size, TeraNodeTestArgs* args, TeraNode* node, const float* centre,
                           TeraNode* ancestor, uint32_t parent_index, uint32_t level);

/// 0x807f75e0: the stage's selection for one view; returns StageFlag::kActive's bit
uint8_t tera_ground_select(TeraGroundStage* stage, TeraScene* scene, TeraViewContext* ctx, uint32_t stage_index,
                           uint32_t frame_parity);

}  // namespace hr::port::terrain
