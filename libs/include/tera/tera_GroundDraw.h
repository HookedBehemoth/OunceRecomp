#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_TextureSampling.h"
#include "nn/g3d/g3d_ShapeObj.h"
#include "nn/types.h"
#include "tera/tera_GridMesh.h"
#include "tera/tera_Height.h"
#include "tera/tera_Node.h"

namespace gsys {
struct ModelView;
}  // namespace gsys

namespace tera {

struct System;
struct TargetSet;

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
bool ShapeParse(const char* name, TerrainPass pass, ShapeInfo* out);

/// Evaluates the deformable and cascade scene gates for a parsed terrain shape.
bool ShapeGate(const ShapeInfo& shape, TerrainPass pass, u8 sceneFlags21, bool cascadesDisabled);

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
    f32 unk_44;                      // +0x44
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
    f32 unk_44;                             // +0x44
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

// ---- Patch Draws ----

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

/// The records and seams a shape draws: the leaves of its classes the mask shows (a seam's both records)
bool IsRecordDrawn(const Record& record, const ShapeInfo& shape, RecordMask mask);
bool IsSeamDrawn(const Seam& seam, RecordMask mask);

// ---- The Drawer ----

/// A pass's shading program as the drawer reads it: its samplers and the resource's sampler ids
struct ProgramSampler {
    u32 location;      // +0x00
    u8 unk_04[0xc];
    u8 texture_slot;   // +0x10
    u8 unk_11[0x7];
};
static_assert(sizeof(ProgramSampler) == 0x18);

struct ProgramResource {
    u8 unk_00[0x90];
    const nn::gfx::DescriptorSlot* sampler_ids;   // +0x90: by texture slot
};
static_assert(NN_OFFSETOF(ProgramResource, sampler_ids) == 0x90);

struct ShapeProgram {
    const ProgramResource* resource;   // +0x000
    ProgramSampler samplers[32];       // +0x008
    u8 sampler_count;                  // +0x308
};
static_assert(NN_OFFSETOF(ShapeProgram, sampler_count) == 0x308);

struct ShapeMaterial {
    u8 unk_00[0x50];
    const MaterialTexture* const* textures;   // +0x50: by texture slot
    u8 unk_58[0x80 - 0x58];
};
static_assert(sizeof(ShapeMaterial) == 0x80);

struct TerrainModel {
    u8 unk_000[0x108];
    const ShapeMaterial* materials;                 // +0x108
    const ShapeMaterial* const* material_overrides; // +0x110: null: the model's own
};
static_assert(NN_OFFSETOF(TerrainModel, materials) == 0x108);

struct ShapeUnit {
    u8 unk_00[0x8];
    const TerrainModel* model;            // +0x08
    u8 unk_10[0xa];
    u16 material_index;                   // +0x1a
    u8 unk_1c[0x68 - 0x1c];
    const agl::ShapeResource* resource;   // +0x68

    const ShapeMaterial& GetMaterial() const {
        if (model->material_overrides != nullptr) return *model->material_overrides[material_index];
        return model->materials[material_index];
    }
    const char* GetName() const { return static_cast<const char*>(static_cast<const nn::g3d::ResShape*>(resource->pFshp)->pName); }
};
static_assert(NN_OFFSETOF(ShapeUnit, material_index) == 0x1a);
static_assert(NN_OFFSETOF(ShapeUnit, resource) == 0x68);

/// The shape's block locations; a block b's is words[b + 1]
struct LocationTable {
    const u32* words;

    u32 GetBlockLocation(s32 block) const { return words[block + 1]; }
};

struct ShapeLocations {
    u8 unk_00[0x8];
    const LocationTable* table;   // +0x08
};

struct DrawArgs {
    agl::DrawContext* ctx;
    const ShapeUnit* shape;
    const ShapeLocations* locations;
};

/// The texture slots of one of the drawer's materials (-1: none)
struct MaterialTextureSlots {
    s32 ground;          // the patch's own node
    s32 ground_second;   // a seam's second patch's node
    s32 extra0;
    s32 extra1;
    s32 unk4;
    s32 unk5;
    s32 extra2;
    s32 extra3;
    s32 extra4;
};
static_assert(sizeof(MaterialTextureSlots) == 0x24);

/// The drawer's unit: the terrain materials it knows by index and what they bind
struct DrawerUnit : SceneView {
    static constexpr u32 kMaterialCount = 8;

    static constexpr u32 kColorCount = 127;

    u8 unk_590[0x9a8 - sizeof(SceneView)];
    u32 color_bake_step;                                  // +0x9a8: two a material (drawn, then read back); done at (count + 1) * 2
    u8 unk_9ac[0x9b0 - 0x9ac];
    agl::TextureData color_bake_texture;                  // +0x9b0: a material's colour drawn into it, read back by the CPU
    nn::util::Float4 material_colors[kColorCount];        // +0xa70
    u8 colors_changed;                                    // +0x1260

    /// One step of the material colours' bake (its virtual +0x88): a material's colour drawn from the materials'
    /// texture at its layer into color_bake_texture, the step after read back from it into material_colors; whether the
    /// colours changed (once all are baked)
    GUEST_REPLACE(tera_material_colors_bake) bool BakeMaterialColors(agl::DrawHolder& holder);
    u8 unk_1261[0x3];
    u32 material_indices[kMaterialCount];                 // +0x1264
    MaterialTextureSlots texture_slots[kMaterialCount];   // +0x1284
    s32 view_block;                                       // +0x13a4
    s32 patch_block;                                      // +0x13a8

    /// The view as a drawer unit, else null (the view's run-time cast)
    static DrawerUnit* CastFrom(const SceneView* view);
};
static_assert(NN_OFFSETOF(DrawerUnit, color_bake_texture) == 0x9b0);
static_assert(NN_OFFSETOF(DrawerUnit, material_colors) == 0xa70);
static_assert(NN_OFFSETOF(DrawerUnit, material_indices) == 0x1264);
static_assert(NN_OFFSETOF(DrawerUnit, texture_slots) == 0x1284);
static_assert(NN_OFFSETOF(DrawerUnit, view_block) == 0x13a4);

// The terrain view a view slot draws
struct ViewSlotEntry {
    static constexpr u8 Flag_WritesViewFrame = 1u << 1;   // the frame step writes the terrain view's block

    s8 view;   // -1: none
    u8 flags;
};
static_assert(sizeof(ViewSlotEntry) == 0x2);

/// The values a view's cascade block takes each frame (0x110 bytes)
struct CascadeBlockValues {
    u8 unk_000[0x8];
    f32 matrix_a[4][4];             // +0x08
    f32 matrix_b[3][4];             // +0x48
    u8 unk_078[0x90 - 0x78];
    f32 matrix_c[4][4];             // +0x90
    f32 matrix_d[3][4];             // +0xd0
    f32 unk_100;                    // +0x100
    u8 unk_104[0x4];
    agl::UniformBlock* block;       // +0x108
};
static_assert(NN_OFFSETOF(CascadeBlockValues, matrix_c) == 0x90);
static_assert(NN_OFFSETOF(CascadeBlockValues, block) == 0x108);
static_assert(sizeof(CascadeBlockValues) == 0x110);

/// What picks a view's camera for the cascade blocks
struct CameraChoice {
    u8 unk_00[0x22];
    u8 camera;   // +0x22: the view's camera slot
};

/// The terrain's graphics: a model of the scene (vt_stub_model_c, gsys::EmptyStubModelC) with the frame's blocks
struct GraphicsConfig {
    static constexpr u8 Flag_WriteFrameBlock = 1u << 2;   // the frame block is written at the next frame

    u8 unk_000[0x38];
    const CameraChoice* camera_choice;   // +0x038
    u8 unk_040[0x138 - 0x40];
    const CascadeSystem* cascades;   // +0x138
    u8 unk_140[0x150 - 0x140];
    u32 view_slot_count;             // +0x150
    u8 unk_154[0x4];
    const ViewSlotEntry* view_slots; // +0x158
    u32 cascade_block_count;         // +0x160
    u8 unk_164[0x4];
    CascadeBlockValues* cascade_blocks;   // +0x168: one a view
    sead::OffsetList<Scene> scenes;       // +0x170
    nn::os::ReaderWriterLockType scenes_lock;   // +0x188
    agl::UniformBlock frame_block;   // +0x1b8
    u8 workers;                      // +0x240
    u8 unk_241;
    u8 block_copy;                   // +0x242: the frame's copy of the blocks
    u8 unk_243[0x25c - 0x243];
    u8 flags;                        // +0x25c: bit 0: the terrain draws

    /// The frame's blocks: each view's cascade block, the frame block, and the scenes' view blocks (vt_stub_model_c's
    /// +0x2a8). Nothing unless the cascades are the config's and the system draws
    GUEST_REPLACE(tera_graphics_frame_blocks) void WriteFrameBlocks(const CascadeSystem* pCascades,
                                                                   const gsys::ModelView* pViews, u32 viewCount);

private:
    void WriteFrameBlock(const System& system);
};
static_assert(NN_OFFSETOF(GraphicsConfig, camera_choice) == 0x38);
static_assert(NN_OFFSETOF(GraphicsConfig, cascade_blocks) == 0x168);
static_assert(NN_OFFSETOF(GraphicsConfig, scenes) == 0x170);
static_assert(NN_OFFSETOF(GraphicsConfig, scenes_lock) == 0x188);
static_assert(NN_OFFSETOF(GraphicsConfig, frame_block) == 0x1b8);
static_assert(NN_OFFSETOF(GraphicsConfig, block_copy) == 0x242);
static_assert(NN_OFFSETOF(GraphicsConfig, view_slots) == 0x158);
static_assert(NN_OFFSETOF(GraphicsConfig, workers) == 0x240);
static_assert(NN_OFFSETOF(GraphicsConfig, flags) == 0x25c);

struct DrawOverride {
    static constexpr u32 Flag_Unk24 = 1u << 24;
    static constexpr u32 Flag_Unk25 = 1u << 25;
    // mode: bit 0 the frame block is written each frame; bits 1..3 its second value's, 4..7 its four switches
    static constexpr u32 Mode_WriteFrameBlock = 1u << 0;

    u8 unk_00[0x10];
    u32 flags;   // +0x10: bit 0: the terrain does not draw
    u8 unk_14;   // +0x14: bit 0: the frame block's first value follows the system's flags
    u8 unk_15[0x4c - 0x15];
    f32 cascade_values[3];   // +0x4c: the cascade blocks' fifth member
    u32 mode;    // +0x58
};
static_assert(NN_OFFSETOF(DrawOverride, cascade_values) == 0x4c);
static_assert(NN_OFFSETOF(DrawOverride, mode) == 0x58);

struct DrawGlobals {
    /// The graphics system's programs
    struct Programs {
        u8 unk_000[0x718];
        const agl::ShaderProgram* bake;         // +0x718: the third one-time draw's
        const agl::ShaderProgram* color_bake;   // +0x720: the material colours' bake (its variation of options 0 and 1)
        u8 unk_728[0x750 - 0x728];
        const agl::ShaderProgram* normal_map;   // +0x750
        u8 unk_758[0x2bc8 - 0x758];
        agl::TextureSamplerData bake_target_a;  // +0x2bc8: its two layers drawn
        agl::TextureSamplerData bake_target_b;  // +0x2cc0: the same

        /// The third of the one-time draws (f_806836e0's bit 2): the system's +0x18 texture through the program and the
        /// screen quad into both layers of the two targets, constant 2 zero then one for the first, (0.5, 0.5, 0, 0) for
        /// the second (tera_programs_bake_c)
        GUEST_REPLACE(tera_programs_bake_c) void DrawBake(agl::DrawHolder& holder) const;
    };
    static constexpr u32 Flag_NoNormalMapLevels = 1u << 0;   // a normal map that is not compressed keeps its first level only

    u8 unk_000[0x68];
    const GraphicsConfig* config;       // +0x068
    u8 unk_070[0x8];
    const Programs* programs;           // +0x078
    u8 unk_080[0x90 - 0x80];
    u8 busy;                            // +0x090
    u8 unk_091[0x1c0 - 0x91];
    u32 target_set_count;               // +0x1c0
    u8 unk_1c4[0x4];
    TargetSet* target_sets;             // +0x1c8: one for each core
    u8 unk_1d0[0x200 - 0x1d0];
    u32 draw_off;                       // +0x200
    u8 unk_204[0xa40 - 0x204];
    const DrawOverride* draw_override;  // +0xa40
    u8 unk_a48[0xaa8 - 0xa48];
    u32 flags;                          // +0xaa8

    bool IsTerrainDrawn() const;
    /// The worker's targets end: the holder's target popped, the textures drawn into waited for, the stand-ins
    /// compressed into their textures and given back, the slots emptied
    GUEST_REPLACE(tera_targets_end) void EndTargets(agl::DrawHolder& holder);
    /// The worker's slot shows the texture's layer and level (flags 1: the targets begun; 2: kept apart)
    GUEST_CALL(tera_targets_set) void SetTarget(agl::DrawHolder& holder, const agl::TextureData* pTexture, u32 level, u32 layer,
                                                u32 slot, u32 flags);
    static const DrawGlobals* GetInstance();
    static DrawGlobals& Get();
};
static_assert(NN_OFFSETOF(DrawGlobals, busy) == 0x90);
static_assert(NN_OFFSETOF(DrawGlobals::Programs, bake) == 0x718);
static_assert(NN_OFFSETOF(DrawGlobals::Programs, color_bake) == 0x720);
static_assert(NN_OFFSETOF(DrawGlobals::Programs, normal_map) == 0x750);
static_assert(NN_OFFSETOF(DrawGlobals::Programs, bake_target_a) == 0x2bc8);
static_assert(NN_OFFSETOF(DrawGlobals::Programs, bake_target_b) == 0x2cc0);
static_assert(NN_OFFSETOF(DrawGlobals, target_set_count) == 0x1c0);
static_assert(NN_OFFSETOF(DrawGlobals, target_sets) == 0x1c8);
static_assert(NN_OFFSETOF(DrawGlobals, draw_off) == 0x200);
static_assert(NN_OFFSETOF(DrawGlobals, draw_override) == 0xa40);
static_assert(NN_OFFSETOF(DrawGlobals, flags) == 0xaa8);

/// The terrain's manager: what the environment cubes' pass draws with
struct TerrainManager {
    u8 unk_000[0x1b0];
    GridMesh* cube_meshes[6];   // +0x1b0
    f32 cube_far;               // +0x1e0
    u8 unk_1e4[0x4];
    bool cascades_disabled;     // +0x1e8 (bit 0)

    static const TerrainManager* GetInstance();
};
static_assert(NN_OFFSETOF(TerrainManager, cube_far) == 0x1e0);
static_assert(NN_OFFSETOF(TerrainManager, cascades_disabled) == 0x1e8);
/// The engine's terrain manager
__attribute__((weak)) extern const TerrainManager* const s_pTerrainManager;

/// The ids of the descriptors whose textures go to the extra slots 2, 3 and 4
extern u8 g_ExtraDescriptorIds[3];

/// Emits all visible patch or seam draws for a single terrain shape, writing
/// per-record and per-seam GPU uniform blocks on first use in the frame.
GroundDrawsResult BuildGroundDraws(GroundStage* stage, const ShapeInfo& shape, TerrainPass pass, const u64* mask,
                                   u32 resolution, GridMesh* const meshes[6], PatchDraw* outDraws, u32 maxDraws);

}  // namespace tera
