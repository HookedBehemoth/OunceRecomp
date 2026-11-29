#pragma once

#include "nn/types.h"
#include "tera/tera_GridMesh.h"
#include "tera/tera_Height.h"
#include "tera/tera_Node.h"

namespace tera {

// ---- Shapes & Passes ----

enum class ShapeKind : u8 {
    kNormalNear,
    kNormalMiddle,
    kNormalFar,
    kZOnly,
    kSeamZ,
    kSeamX,
};

struct ShapeInfo {
    ShapeKind kind;
    u8 class_mask;
    bool blend_kind;
    const char* rest;
};

enum class TerrainSceneFlag : u8 {
    kPlain = 1u << 0,
    kCascades = 1u << 1,
};

/// Parses a bfres terrain shape name (u16 length prefix followed by ASCII name)
/// into its ShapeKind and distance class mask. Returns false if non-terrain or
/// inactive for the given pass.
bool ShapeParse(const char* name, u8 pass, ShapeInfo* out);

/// Evaluates the deformable and cascade scene gates for a parsed terrain shape.
bool ShapeGate(const ShapeInfo& shape, u8 pass, u8 sceneFlags21, bool cascadesDisabled);

// ---- GPU Uniform Block Layouts ----

struct TextureUvBlock {
    f32 uv_scale;
    f32 tile_world_size;
    f32 u_offset;
    f32 v_offset;
};
static_assert(sizeof(TextureUvBlock) == 0x10);

struct PatchInverseBlock {
    f32 inv_size_x;
    f32 inv_size_z;
    f32 origin_u;
    f32 origin_v;
};
static_assert(sizeof(PatchInverseBlock) == 0x10);

struct RecordUniformBlock {
    f32 size[2];                     // +0x00
    f32 min_corner[2];               // +0x08
    f32 level;                       // +0x10
    f32 stage_index;                 // +0x14
    f32 lod_inv_span;                // +0x18
    f32 lod_start_over_span;         // +0x1c
    ResolutionParams resolution;     // +0x20
    f32 corner_heights[4];           // +0x30
    f32 inv_tile_size;               // +0x40
    f32 pad_44;                      // +0x44
    f32 class_scale;                 // +0x48
    f32 class_bias;                  // +0x4c
    PatchInverseBlock inverse;       // +0x50
    TextureUvBlock main_texture;     // +0x60
    TextureUvBlock extra_textures[5]; // +0x70
};
static_assert(sizeof(RecordUniformBlock) == 0xc0);
static_assert(NN_OFFSETOF(RecordUniformBlock, resolution) == 0x20);
static_assert(NN_OFFSETOF(RecordUniformBlock, corner_heights) == 0x30);
static_assert(NN_OFFSETOF(RecordUniformBlock, inv_tile_size) == 0x40);
static_assert(NN_OFFSETOF(RecordUniformBlock, inverse) == 0x50);
static_assert(NN_OFFSETOF(RecordUniformBlock, main_texture) == 0x60);
static_assert(NN_OFFSETOF(RecordUniformBlock, extra_textures) == 0x70);

struct SeamUniformBlock {
    f32 size[2];                            // +0x00
    f32 min_corner[2];                      // +0x08
    f32 level;                              // +0x10
    f32 stage_index;                        // +0x14
    f32 lod_inv_span;                       // +0x18
    f32 lod_start_over_span;                // +0x1c
    ResolutionParams resolution;            // +0x20
    f32 edge_heights[4];                    // +0x30
    f32 inv_tile_size;                      // +0x40
    f32 pad_44;                             // +0x44
    f32 class_scale;                        // +0x48
    f32 class_bias;                         // +0x4c
    PatchInverseBlock first_inverse;        // +0x50
    TextureUvBlock first_main_texture;      // +0x60
    TextureUvBlock first_extra_textures[5]; // +0x70
    PatchInverseBlock second_inverse;       // +0xc0
    TextureUvBlock second_main_texture;     // +0xd0
    TextureUvBlock second_extra_textures[5]; // +0xe0
};
static_assert(sizeof(SeamUniformBlock) == 0x130);
static_assert(NN_OFFSETOF(SeamUniformBlock, first_inverse) == 0x50);
static_assert(NN_OFFSETOF(SeamUniformBlock, second_inverse) == 0xc0);
static_assert(NN_OFFSETOF(SeamUniformBlock, second_main_texture) == 0xd0);
static_assert(NN_OFFSETOF(SeamUniformBlock, second_extra_textures) == 0xe0);

// ---- Meshes & Patch Draws ----

struct IndexBuffer {
    u8 unk_00[0x8];
    u32 index_type;
    u32 mode;
    u8 unk_10[0x24];
    u32 index_size;
    u8 buffer[0x8];

    u64 GetBufferAddress() const;
};
static_assert(NN_OFFSETOF(IndexBuffer, index_type) == 0x08);
static_assert(NN_OFFSETOF(IndexBuffer, mode) == 0x0c);
static_assert(NN_OFFSETOF(IndexBuffer, index_size) == 0x34);
static_assert(NN_OFFSETOF(IndexBuffer, buffer) == 0x38);

struct GridMesh {
    void** vtable;
    u8 unk_08[0x8];
    IndexBuffer* indices;
    u8 unk_18[0x4];
    s32 base_vertex;
    u8 unk_20[0x4];
    u32 first_index;
    s32 index_count;

    bool IsDrawVfuncDefault(u32 offset) const;
};
static_assert(NN_OFFSETOF(GridMesh, indices) == 0x10);
static_assert(NN_OFFSETOF(GridMesh, base_vertex) == 0x1c);
static_assert(NN_OFFSETOF(GridMesh, first_index) == 0x24);
static_assert(NN_OFFSETOF(GridMesh, index_count) == 0x28);

enum class PatchDrawCall : u8 {
    kNone,
    kElements,
    kElementsBaseVertex,
    kElementsInstanced,
    kMeshVfunc28,
    kMeshVfunc30,
};

struct DrawCallArgs {
    PatchDrawCall call;
    u32 mode;
    u32 index_type;
    s32 count;
    u64 index_address;
    s32 base_vertex;
    s32 base_instance;
};

enum class PatchKind : u8 { kRecord, kSeam };

struct PatchDraw {
    PatchKind kind;
    u8 mesh;
    s32 base_instance;
    Record* record;
    Record* neighbour;
    const TextureEntry* textures[2];
    u64 block_address;
    u32 block_size;
};

struct GroundDrawsResult {
    bool blend;
    s32 vertex_total;
    u32 draw_count;
};

void RecordTextureEntry(GroundStage* stage, TextureEntry* entry, const Record* record);
void RecordBlockWrite(GroundStage* stage, Record* record);
void SeamBlockWrite(GroundStage* stage, Seam* seam);
u64 UniformGpuAddress(UniformBuffer* buffer, u32 index);
DrawCallArgs MakePatchDrawCall(GridMesh* mesh, s32 baseInstance);

/// Emits all visible patch or seam draws for a single terrain shape, writing
/// per-record and per-seam GPU uniform blocks on first use in the frame.
GroundDrawsResult BuildGroundDraws(GroundStage* stage, const ShapeInfo& shape, u8 pass, const u64* mask,
                                   u32 resolution, GridMesh* const meshes[6], PatchDraw* outDraws, u32 maxDraws);

}  // namespace tera
