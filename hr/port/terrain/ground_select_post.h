// Verified against 0x807f8ad0 .. 0x807f9944, 0x807f9a54 .. 0x807fad70, 0x807fae40 .. 0x807faff4 by line on 2026-11-27: 2 deviations fixed; work parts edit checked on 2026-11-27: 0 deviations
//   (see ground_select_post.cpp)
// The Ground stage's selection after the walk: the parts of tera_ground_select (0x807f75e0..0x807fad78) that
// ground_select.cpp leaves as externs, and the seam list sort f_807fae40 (0x807fae40..0x807faff8) right after it.
// Same unit as terrain/ground_select.{h,cpp}: the Ground stage class of TeraTerrain (I). The code is in
// terrain/ground_select_post.cpp; this header only adds the types and engine functions those parts need (the types of
// ground_select.h are reused).
#pragma once

#include <cstdint>

#include "port/terrain/ground_select.h"

namespace hr::port::terrain {

// ---- the neighbour grid (C: 0x807f8ad0..0x807f9944) ----

/// One level of the neighbour grid (0x3220 bytes): the level's leaf records on a regular grid of their own size
struct TeraNeighbourLevel {
    TeraRecord* cells[0x640];          // +0x0000 (row-major, width x height; the clear caps at 0x640 cells, the fill
                                       //  does not check)
    float min_x;                       // +0x3200 (the leaf centres' extent)
    float min_z;                       // +0x3204
    float max_x;                       // +0x3208
    float max_z;                       // +0x320c
    float cell_size;                   // +0x3210 (the first leaf's size)
    uint32_t level;                    // +0x3214
    int32_t width;                     // +0x3218 (0: the level has no leaves)
    int32_t height;                    // +0x321c
};
static_assert(sizeof(TeraNeighbourLevel) == 0x3220);
static_assert(__builtin_offsetof(TeraNeighbourLevel, min_x) == 0x3200);
static_assert(__builtin_offsetof(TeraNeighbourLevel, width) == 0x3218);

/// The grid header: in the work state at +0x48, or heap-allocated per call with StageFlag::kHeapWork
struct TeraNeighbourGrid {
    uint32_t level_count;              // +0x00 (16 once the levels are allocated)
    uint8_t unk_04[0x4];
    TeraNeighbourLevel* levels;        // +0x08 (16 levels, 0x32200 bytes)
};
static_assert(sizeof(TeraNeighbourGrid) == 0x10);

/// TeraRecord::neighbours' index (C: the links at 0x807f9518.. and the stitch's edges)
enum class NeighbourSide : uint32_t {
    kMinusZ = 0,                       // +0x58
    kMinusX = 1,                       // +0x60
    kPlusX = 2,                        // +0x68
    kPlusZ = 3,                        // +0x70
};

/// The record's texture placement (TeraRecord +0x20..+0x2f, written by the texture phase; ground_select.h keeps the
/// bytes as unk_20 / unk_28)
struct TeraRecordTexture {
    uint16_t u_half;                   // +0x20 (half float: the corner's u within `node`)
    uint16_t v_half;                   // +0x22
    float uv_scale;                    // +0x24
    TeraNode* node;                    // +0x28 (the first ancestor whose resource for the stage's descriptor is ready)
};
static_assert(sizeof(TeraRecordTexture) == 0x10);
static_assert(__builtin_offsetof(TeraRecord, unk_20) == 0x20);

// ---- the seams (C: 0x807fa4cc..0x807faa20) ----

/// One seam (0x20 bytes): a leaf record and a neighbour whose textures do not line up
struct TeraSeam {
    NeighbourSide side;                // +0x00 (the neighbour's slot in the record)
    uint16_t index;                    // +0x04 (the seams emitted before it in this call, both lists)
    uint8_t unk_06[0x2];
    TeraRecord* record;                // +0x08 (the sort key, then the neighbour)
    TeraRecord* neighbour;             // +0x10
    uint64_t unk_18;                   // +0x18 (0)
};
static_assert(sizeof(TeraSeam) == 0x20);

/// A seam list (stage +0xb0: the z sides, +0xc0: the x sides)
struct TeraSeamList {
    int32_t count;                     // +0x00
    int32_t capacity;                  // +0x04
    TeraSeam** items;                  // +0x08
};

/// The seam pool (stage +0xe0); a seam's slot is the seam index plus the view's record base
struct TeraSeamPool {
    uint32_t capacity;                 // +0x00
    uint8_t unk_04[0x4];
    TeraSeam* seams;                   // +0x08
};

// ---- the stage's output block (C: 0x807faa24..0x807fad40) ----

/// One LOD row (stage +0x230 + 16k)
struct TeraLodRow {
    float start;                       // +0x0
    float end;                         // +0x4
    float inv_span;                    // +0x8 (1 / (end - start))
    float start_over_span;             // +0xc (fma(span, 0, start) / span)
};

/// One descriptor's tile fractions (stage +0x398 + 16k: k = 0 the stage's descriptor, 1.. the extras)
struct TeraTileFractions {
    float inner[2];                    // +0x0 (texels / (texels + 2 border), twice)
    float border[2];                   // +0x8 (border / (texels + 2 border), twice)
};

struct TeraGpuMemoryBlock {
    uint8_t unk_000[0x100];
    uint64_t address;                  // +0x100 (I: the block's CPU address, added to the buffer's offset)
};
struct TeraGpuMemory {
    uint8_t unk_00[0x10];
    TeraGpuMemoryBlock* block;         // +0x10
};

/// A per-frame ring buffer object (stage +0x120 and +0x1a8, 0x88 bytes; I: the uniform buffers the patches draw with)
struct TeraUniformBuffer {
    void** vtable;                     // +0x00 (+0x28: tera_uniform_buffer_alignment)
    uint8_t unk_08[0x10];
    uint64_t current;                  // +0x18 (the frame's copy: base + aligned size * copy index + memory address)
    uint64_t base;                     // +0x20
    uint8_t unk_28[0x10];
    TeraGpuMemory* memory;             // +0x38
    uint32_t size;                     // +0x40
    uint8_t unk_44[0x4];
    uint16_t copies;                   // +0x48 (U: the copies per frame slot)
    uint8_t slot_bits;                 // +0x4a (bits 4..7: the frame slot; bits 0..3 kept)
    uint8_t unk_4b[0x80 - 0x4b];
    uint64_t gpu_base;                 // +0x80 (I: the GPU address the binds add the same offset to; C: draw_deformable_model
                                       //  0x80438150, 0x8043ad98 read it for the record / seam block binds)
};
static_assert(sizeof(TeraUniformBuffer) == 0x88);

/// The stage's fields past +0xb0 that the post-walk phases write (an overlay of TeraGroundStage: ground_select.h
/// keeps these bytes as unk_ arrays)
struct TeraGroundStagePost {
    uint8_t unk_000[0xb0];
    TeraSeamList seams_z;              // +0x0b0 (sides kMinusZ / kPlusZ)
    TeraSeamList seams_x;              // +0x0c0 (sides kMinusX / kPlusX)
    uint8_t unk_0d0[0x10];             // (TeraGroundStage::pool)
    TeraSeamPool seam_pool;            // +0x0e0
    uint8_t unk_0f0[0x118 - 0xf0];
    uint32_t unk_118;                  // +0x118 (swapped to 0; U)
    uint32_t unk_11c;                  // +0x11c (swapped to 0; U)
    TeraUniformBuffer buffers[2];      // +0x120, +0x1a8
    TeraLodRow lod_rows[16];           // +0x230 (row 0: the first range's end and 4x it; row k: the range k - 1)
    uint64_t unk_330;                  // +0x330 (0)
    float class0_scale;                // +0x338 (1 / (end - start) of the view's class range 0)
    float class0_bias;                 // +0x33c (-start * scale)
    uint64_t unk_340;                  // +0x340 (0)
    float class1_scale;                // +0x348
    float class1_bias;                 // +0x34c
    uint64_t unk_350;                  // +0x350 (0)
    float class2_scale;                // +0x358
    float class2_bias;                 // +0x35c
    float tile_size;                   // +0x360 (texels + 2 border of the stage's descriptor)
    float inv_tile_size;               // +0x364
    float one_minus_inv_tile_size;     // +0x368
    float half_texel;                  // +0x36c (0.5 / tile size)
    float world_size;                  // +0x370 (the root size times the world scale)
    uint32_t stage_index;              // +0x374
    float resolution;                  // +0x378 (the view context's resolution)
    float resolution_half;             // +0x37c
    float inv_resolution;              // +0x380
    float two_over_resolution;         // +0x384
    float half_resolution;             // +0x388 (resolution >> 1)
    float half_resolution_half;        // +0x38c
    float inv_half_resolution;         // +0x390
    float two_over_half_resolution;    // +0x394
    TeraTileFractions tile_fractions[6];   // +0x398 (U: room for 5 extras)
    uint32_t extra_count;              // +0x3f8 (the extra descriptor count)
};
static_assert(__builtin_offsetof(TeraGroundStagePost, seams_z) == 0xb0);
static_assert(__builtin_offsetof(TeraGroundStagePost, seam_pool) == 0xe0);
static_assert(__builtin_offsetof(TeraGroundStagePost, unk_118) == 0x118);
static_assert(__builtin_offsetof(TeraGroundStagePost, buffers) == 0x120);
static_assert(__builtin_offsetof(TeraGroundStagePost, lod_rows) == 0x230);
static_assert(__builtin_offsetof(TeraGroundStagePost, class0_scale) == 0x338);
static_assert(__builtin_offsetof(TeraGroundStagePost, tile_size) == 0x360);
static_assert(__builtin_offsetof(TeraGroundStagePost, two_over_half_resolution) == 0x394);
static_assert(__builtin_offsetof(TeraGroundStagePost, tile_fractions) == 0x398);
static_assert(__builtin_offsetof(TeraGroundStagePost, extra_count) == 0x3f8);

// ---- engine functions the integration defines ----

struct TeraHeap;          // opaque: the engine's heap object (vtable at +0)
struct TeraHeapManager {  // the object behind g_84c9dff0
    uint8_t unk_00[0x8];
    TeraHeap* root_heap;  // +0x08 (the fallback when the thread has no current heap)
};

/// [g_84c9dff0]: the heap manager (null: allocations go to heap_aligned_alloc)
TeraHeapManager* tera_heap_manager();
/// [[g_84c9f1e8] + 0x20]: the heap the stage allocates from (null: the thread's current heap)
TeraHeap* tera_heap_override();
/// [[g_84cb4890] + 0x48]: the TLS slot of the thread's heap state (its +0x88: the current heap)
uint32_t tera_heap_tls_slot();
/// os_get_tls_value 0x851095f0 (nn::os::GetTlsValue)
uint64_t os_get_tls_value(uint32_t slot);
/// heap_aligned_alloc 0x8005eca0 (aligned_alloc)
void* heap_aligned_alloc(uint64_t align, uint64_t size);
/// The heap's vfunc +0x30: an allocation
void* tera_heap_alloc(TeraHeap* heap, uint64_t size, uint64_t align);
/// The heap's vfunc +0x38: frees an object (U: the difference to heap_free_in)
void tera_heap_free_object(TeraHeap* heap, void* p);
/// f_805034e0 (heap_free_in): frees p in heap (null: the owner is looked up)
void heap_free_in(void* p, TeraHeap* heap);
/// The buffer's vfunc +0x28: called twice, the first result rounds the size up, the second masks it (I: the
/// alignment both times)
uint32_t tera_uniform_buffer_alignment(TeraUniformBuffer* buffer);

// ---- the port (terrain/ground_select_post.cpp) ----

/// 0x807f8ad0..0x807f9944: tera_ground_link_neighbours with the grid it builds returned (the heap grid is freed by
/// tera_ground_leaf_textures_grid, so the declared tera_ground_link_neighbours(stage, ctx) cannot carry it)
TeraNeighbourGrid* tera_ground_link_neighbours_grid(TeraGroundStage* stage, TeraViewContext* ctx);
/// 0x807f9a54..0x807fa4c8: tera_ground_leaf_textures with the grid to free (kHeapWork) as a parameter
void tera_ground_leaf_textures_grid(TeraGroundStage* stage, TeraNeighbourGrid* grid);
/// f_807fae40: the seam list sorted (a heap sort, descending by record, then neighbour)
void tera_seam_list_sort(int32_t count, TeraSeam** items);

}  // namespace hr::port::terrain
