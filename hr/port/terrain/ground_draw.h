// Verified against the ranges listed in ground_draw.cpp by line on 2026-11-27: 1 deviation fixed (see there)
// The Ground stage's patch draws: the per-shape part of draw_deformable_model (0x80435bc0, 7175 instructions) after the
// selection, with its two callees f_8043cf20 (the texture entry) and f_8043d290 (the record block). The NVN binds
// and the draw calls themselves stay with the integration: the port decides which records and seams are drawn, in
// which order, with which mesh, base instance and uniform block, and writes the blocks' words.
//
// What it does (C unless marked): the terrain model's shapes (Terrain.TeraTerrain.bfres). The shape's name (a bfres
// string: the u16 length, then the characters from name[2]) picks the shape kind: NormalNear / NormalMiddle / NormalFar draw the leaf records of distance class
// 0 / 1 / 2, ZOnly draws the class 0 leaves in pass 2 only, DegeneracyY / DegeneracyX draw the seams of the stage's
// z / x seam list. A record or seam is drawn when the view's record mask (tera_view_mask_build 0x8043d720) has its
// bit 2i set (and, for records, bit 2i + 1 clear). Every drawn record gets a texture entry and a uniform block in
// the stage's buffer 0 the first time in a frame; every drawn seam gets a pair of entries and a block in buffer 1.
// Records draw mesh 0 (the full grid) or mesh 1 (the half grid, RecordFlag::kHalf); seams draw mesh 2 / 3 (z) or
// 4 / 5 (x), the half one when either record has kHalf. The base instance is log2(resolution) - half.
//
// Inputs. Pure functions of file data (I): the meshes' index buffers, the shape names, the descriptors' tile
// fractions. Captured state the integration hands over (I): the stage after the selection (records, seam lists,
// the LOD rows and output block at +0x230..+0x3f8, the buffers at +0x120 / +0x1a8 with their frame slot), the
// record mask, the pass byte, the scene's +0x3438 object's +0x21 byte, the resolution, and the residency /
// resource readiness of the nodes (the texture entry walk reads the resources' ready state).
#pragma once

#include <cstdint>
#include <vector>

#include "port/terrain/ground_select.h"
#include "port/terrain/ground_select_post.h"

namespace hr::port::terrain {

// ---- the texture entries and seam pairs (C: f_8043cf20, 0x8043b36c..0x8043b3dc) ----

/// One texture placement: the corner's uv within `node` (half floats), the uv scale, the node (null: none ready)
struct TeraTexturePlacement {
    uint16_t u_half;                   // +0x0
    uint16_t v_half;                   // +0x2
    float uv_scale;                    // +0x4
    TeraNode* node;                    // +0x8
};
static_assert(sizeof(TeraTexturePlacement) == 0x10);

/// A record's texture entry (stage +0x100, 0x60 bytes; the record's +0x78 points at it once made)
struct TeraTextureEntry {
    TeraTexturePlacement main;         // +0x00 (a copy of TeraRecord +0x20..+0x2f)
    TeraTexturePlacement extras[5];    // +0x10 (one per extra descriptor, stage +0x434)
};
static_assert(sizeof(TeraTextureEntry) == 0x60);

/// A seam's entry pair (stage +0x110, 0x10 bytes; the seam's +0x18 points at it once made)
struct TeraSeamPair {
    TeraTextureEntry* first;           // +0x0 (the neighbour for sides kMinusZ / kMinusX, else the record)
    TeraTextureEntry* second;          // +0x8
};
static_assert(sizeof(TeraSeamPair) == 0x10);

/// The stage's draw-time pools (an overlay of TeraGroundStage +0xf8..+0x11f)
struct TeraGroundStageDraw {
    uint8_t unk_000[0xf8];
    uint32_t entry_capacity;           // +0x0f8
    uint8_t unk_0fc[0x4];
    TeraTextureEntry* entries;         // +0x100
    uint32_t pair_capacity;            // +0x108
    uint8_t unk_10c[0x4];
    TeraSeamPair* pairs;               // +0x110
    uint32_t entry_count;              // +0x118 (TeraGroundStagePost::unk_118: reset by the selection)
    uint32_t pair_count;               // +0x11c (TeraGroundStagePost::unk_11c)
};
static_assert(__builtin_offsetof(TeraGroundStageDraw, entries) == 0x100);
static_assert(__builtin_offsetof(TeraGroundStageDraw, pair_count) == 0x11c);

// ---- the shapes (C: 0x80435de0..0x80435fd4, 0x80437344..0x80437a20) ----

enum class ShapeKind : uint8_t {
    kNormalNear,                       // class 0, the LOD0 blend in passes 0 / 3
    kNormalMiddle,                     // class 1
    kNormalFar,                        // class 2
    kZOnly,                            // class 0, pass 2 only
    kSeamZ,                            // "DegeneracyY": the seams at stage +0xb0, meshes 2 / 3
    kSeamX,                            // "DegeneracyX": the seams at stage +0xc0, meshes 4 / 5
};

/// The pass byte (draw context +0x39) values the shapes test
enum class TerrainPass : uint8_t {
    kMain = 0,                         // the occluder of the view entry is used (also kMain2)
    kDepth = 2,                        // the only pass ZOnly draws in
    kMain2 = 3,                        // U: which main pass; treated as kMain everywhere here
    kAltMeshes = 7,                    // the meshes come from [g_84ca7c50] + 0x1b0, the mask's float from [[g_84ca7c50]] + 0x1e0
    kCascade = 8,                      // the sun shadow cascades
};

struct TeraShapeInfo {
    ShapeKind kind;
    uint8_t class_mask;                // bit c: records of distance class c (uStack_3e4)
    bool blend_kind;                   // u27 before the pass test: the Normal kinds (the blend also needs class bit 0)
    const char* rest;                  // the name after the kind word (the "Deformable" search runs on it)
};

/// The scene's +0x3438 object's +0x21 byte
enum class TerrainSceneFlag : uint8_t {
    kPlain = 1u << 0,                  // set: shapes without "Deformable" draw; clear: shapes with it draw
    kCascades = 1u << 1,               // the cascade pass draws terrain at all
};

/// The shape name's kind (the name pointer as the engine holds it, [[[shape+0x68]+8]+8], tera_shape_lookup's name: the
/// u16 length first, the kind starts at name[2]). False: the
/// shape is not terrain (or ZOnly outside pass 2) and draws nothing. Not here (the integration's): every kind also
/// needs the draw args' [[+0x10] + 8] nonzero (0x80435e7c..0x80435e8c), else no draw.
bool tera_shape_parse(const char* name, uint8_t pass, TeraShapeInfo* out);
/// The "Deformable" gate (0x80435e90..0x80435fd4) and the pass gates (0x80435fd4..0x80435ff8). False: no draws.
/// `cascades_disabled`: [[g_84ca7c50]] + 0x1e8 bit 0 (0x80436d5c).
bool tera_shape_gate(const TeraShapeInfo& shape, uint8_t pass, uint8_t scene_flags_21, bool cascades_disabled);

// ---- the meshes ----

struct TeraIndexBuffer {
    uint8_t unk_00[0x8];
    uint32_t index_type;               // +0x08 (NVNindexType)
    uint32_t mode;                     // +0x0c (NVNdrawPrimitive)
    uint8_t unk_10[0x24];
    uint32_t index_size;               // +0x34 (bytes per index)
    uint8_t buffer[0x8];               // +0x38 (the NVNbuffer; U: its size)
};
/// One grid mesh of the meshes table (TeraView +0x128 [6], or [[g_84ca7c50]] + 0x1b0 in pass 7)
struct TeraGridMesh {
    void** vtable;                     // +0x00 (+0x28 / +0x30: draw, default g_84cd9138 / g_84cd9140; +0x40: end;
                                       //  +0x60: the resolution)
    uint8_t unk_08[0x8];
    TeraIndexBuffer* indices;          // +0x10
    uint8_t unk_18[0x4];
    int32_t base_vertex;               // +0x1c
    uint8_t unk_20[0x4];
    uint32_t first_index;              // +0x24
    int32_t index_count;               // +0x28
};

/// How a patch is drawn with a mesh whose draw vfuncs are the defaults (C: 0x80438330..0x804383b8)
enum class PatchDrawCall : uint8_t {
    kNone,                             // index count 0: nothing drawn (the total still adds count - 2)
    kElements,                         // base instance 0, base vertex 0: inline 0xa0050e04 or g_84ca9c50
    kElementsBaseVertex,               // base instance 0: g_84cad920
    kElementsInstanced,                // g_84ca9c48 (mode, type, count, address, base vertex, base instance, 1)
    kMeshVfunc28,                      // the mesh's own vfunc +0x28 (mesh, draw context, base instance) -> count
    kMeshVfunc30,                      // the mesh's own vfunc +0x30 (mesh, draw context, 0, count, 1, 0, base instance)
                                       //  -> count (the context: [sp+0x118], its +0xd8 the command buffer; both
                                       //  results also go into the +0x50 total as result - 2)
};

struct TeraDrawCallArgs {
    PatchDrawCall call;
    uint32_t mode;
    uint32_t index_type;
    int32_t count;
    uint64_t index_address;            // nvnBufferGetAddress(indices + 0x38) + index_size * first_index (32-bit)
    int32_t base_vertex;
    int32_t base_instance;
};

// ---- the draws ----

enum class PatchKind : uint8_t { kRecord, kSeam };

/// One draw, in the engine's order
struct TeraPatchDraw {
    PatchKind kind;
    uint8_t mesh;                      // the meshes table index 0..5
    int32_t base_instance;             // log2(resolution) - half
    TeraRecord* record;
    TeraRecord* neighbour;             // seams only
    const TeraTextureEntry* textures[2];   // record: {entry, null}; seam: {pair first, pair second}
    uint64_t block_address;            // gsys_user1: the GPU address of the record / seam block
    uint32_t block_size;               // the buffer's size (+0x40)
};

struct TeraGroundDraws {
    bool blend;                        // the LOD0 blend state is set around the draws (ctx +0xf0 copy, +0x5c = 3)
    int32_t vertex_total;              // added to the draw context's +0x50: per draw, the index count - 2
    std::vector<TeraPatchDraw> draws;
};

/// The engine's half to float and float to half (the integer forms of f_8043cf20 / f_8043d290)
float tera_half_to_float(uint16_t h);
uint16_t tera_float_to_half(float f);

/// f_8043cf20: a record's texture entry (the record's placement, and per extra descriptor the first ancestor whose
/// resource for it is ready). `entry` may be null when the pool is full (the engine then faults).
void tera_record_texture_entry(TeraGroundStage* stage, TeraTextureEntry* entry, const TeraRecord* record);
/// f_8043d290 (and its inline copy at 0x80438a28..0x80438f3c): the record's texture entry and its block in buffer 0,
/// once per frame (nothing when the record's +0x78 is set)
void tera_record_block_write(TeraGroundStage* stage, TeraRecord* record);
/// 0x8043b36c..0x8043b960: the seam's entry pair and its block in buffer 1, once per frame
void tera_seam_block_write(TeraGroundStage* stage, TeraSeam* seam);
/// The GPU address of block `index` of a buffer this frame (the record, seam and view block binds)
uint64_t tera_uniform_gpu_address(TeraUniformBuffer* buffer, uint32_t index);
/// The draw call of one patch with a mesh (0x804382f8..0x804383bc and 0x8043944c..0x8043960c; the seams' copy
/// 0x8043b208..0x8043b2c8, 0x8043bd58..0x8043bdb0)
TeraDrawCallArgs tera_patch_draw_call(TeraGridMesh* mesh, int32_t base_instance);

/// The draws of one shape: the record loop (0x804368b0..0x804380e8) or the seam loop (0x80436af0..0x8043ad28).
/// `mask` is the view's record mask (two bits per record index), `resolution` the mesh 0 vfunc +0x60 value,
/// `meshes` the six-entry meshes table (for the index counts).
TeraGroundDraws tera_ground_draws(TeraGroundStage* stage, const TeraShapeInfo& shape, uint8_t pass,
                                  const uint64_t* mask, uint32_t resolution, TeraGridMesh* const meshes[6]);

// ---- engine functions the integration defines ----

/// pfn g_84ca9c40: nvnBufferGetAddress
uint64_t nvn_buffer_get_address(const void* buffer);
/// Whether the mesh's vfunc at `offset` (0x28 or 0x30) is the default grid draw (g_84cd9138 / g_84cd9140)
bool tera_mesh_vfunc_is_default(const TeraGridMesh* mesh, uint32_t offset);

}  // namespace hr::port::terrain
