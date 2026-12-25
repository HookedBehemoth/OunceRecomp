#pragma once

#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_ModelUnit.h"
#include "engine/engine_Boundary.h"

// The foliage's drawers, on the game's objects: what their shapes' delegates call
namespace gsys {

enum class FoliageDrawerKind : u32 {
    Leaf,
    LeafNear,
    Blade,
    Stalk,
    Ornament,           // the impostors of the ornaments and of the low trees (their leaves, their branches)
    LowTreeShootLeaf,
    LowTree,
    Moss,
    Frost,
    Turf,
    Turf1,
    Flower,
    Stone,
    Forest,
    SystemWait,         // these two draw nothing: the GPU waits
    SystemWait2,
};

/// A draw of a delegate's shape (gsys_RenderJob.cpp ItemDraw)
struct FoliageShapeDraw {
    JobContext* pContext = nullptr;          // +0x00
    const SetupShapeItem* pItem = nullptr;   // +0x08
    const MeshDrawProgram* pSlot = nullptr;  // +0x10
};
static_assert(NN_OFFSETOF(FoliageShapeDraw, pSlot) == 0x10);

struct FoliageDrawer {
    const void* pVirtuals = nullptr;
    FoliageDrawerKind kind{};                    // +0x08
    u8 flags = 0;                                // +0x0c: FoliageMeshDrawerFlag
    u8 reserved0d[0x18 - 0x0d] = {};
    FoliageCullContext* pCullContext = nullptr;  // +0x18
    const FoliageMeshDrawSettings* pSettings = nullptr;   // +0x20

    /// The draw for the context's view, unless the drawer, the foliage system, the scene or the view has drawing off, or
    /// the shape is not the drawer's (draw_delegate_gate_slot58)
    void DrawShape(const FoliageShapeDraw& record) const;
    /// The kind's draw for a culling view: its class's virtual +0x58, one of those below
    void Draw(const FoliageShapeDraw& record, u32 viewIndex) const;

    GUEST_REPLACE(foliage_leaf_draw) void DrawLeaf(const FoliageShapeDraw& record, u32 viewIndex) const;
    GUEST_REPLACE(foliage_draw_leaf_near) void DrawLeafNear(const FoliageShapeDraw& record, u32 viewIndex) const;
    GUEST_REPLACE(foliage_blade_draw) void DrawBlade(const FoliageShapeDraw& record, u32 viewIndex) const;
    GUEST_REPLACE(foliage_draw_stalk) void DrawStalk(const FoliageShapeDraw& record, u32 viewIndex) const;
    GUEST_REPLACE(foliage_ornament_impostor_draw) void DrawOrnament(const FoliageShapeDraw& record, u32 viewIndex) const;
    GUEST_REPLACE(foliage_low_tree_shootleaf_impostor_draw)
    void DrawLowTreeShootLeaf(const FoliageShapeDraw& record, u32 viewIndex) const;
    GUEST_REPLACE(foliage_low_tree_impostor_draw) void DrawLowTree(const FoliageShapeDraw& record, u32 viewIndex) const;
    GUEST_REPLACE(foliage_moss_draw) void DrawMoss(const FoliageShapeDraw& record, u32 viewIndex) const;
    GUEST_REPLACE(foliage_frost_draw) void DrawFrost(const FoliageShapeDraw& record, u32 viewIndex) const;
    GUEST_REPLACE(foliage_flower_draw) void DrawFlower(const FoliageShapeDraw& record, u32 viewIndex) const;
    GUEST_REPLACE(foliage_stone_draw) void DrawStone(const FoliageShapeDraw& record, u32 viewIndex) const;
    GUEST_REPLACE(foliage_forest_draw) void DrawForest(const FoliageShapeDraw& record, u32 viewIndex) const;
    /// The two that draw nothing: before the depth's draws the GPU waits for the culling's and the placement's lists
    GUEST_REPLACE(foliage_culling_wait_draw) void WaitForCulling(const FoliageShapeDraw& record, u32 viewIndex) const;
    GUEST_REPLACE(foliage_placement_wait_draw) void WaitForPlacement(const FoliageShapeDraw& record, u32 viewIndex) const;
};
static_assert(NN_OFFSETOF(FoliageDrawer, kind) == 0x08);
static_assert(NN_OFFSETOF(FoliageDrawer, flags) == 0x0c);
static_assert(NN_OFFSETOF(FoliageDrawer, pCullContext) == 0x18);
static_assert(NN_OFFSETOF(FoliageDrawer, pSettings) == 0x20);

struct FoliageTurfDrawer : FoliageDrawer {
    u8 reserved28[0xa0 - 0x28] = {};
    u32 tiledCache = 0;                          // +0xa0: the main pass draws with the tiled cache
    u32 reserveda4 = 0;
    u32 tileWidth = 0;                           // +0xa8
    u32 tileHeight = 0;                          // +0xac

    GUEST_REPLACE(foliage_turf_draw) void DrawTurf(const FoliageShapeDraw& record, u32 viewIndex) const;
    GUEST_REPLACE(foliage_turf1_draw) void DrawTurf1(const FoliageShapeDraw& record, u32 viewIndex) const;
};
static_assert(NN_OFFSETOF(FoliageTurfDrawer, tiledCache) == 0xa0);
static_assert(NN_OFFSETOF(FoliageTurfDrawer, tileHeight) == 0xac);

// The drawers' binds of a program's blocks by the block's name (the shader's index of it), each block's current copy
GUEST_REPLACE(foliage_mesh_uniform_bind)
void BindMeshUniformBlock(agl::DrawHolder& holder, const FoliageShapeDraw& record, s32 name, const agl::UniformBlock& block,
                          s32 element);
/// (a list: its current block)
GUEST_REPLACE(foliage_mesh_storage_list_bind)
void BindMeshStorageBlockList(agl::DrawHolder& holder, const FoliageShapeDraw& record, s32 name, const StorageBlockList& list,
                              s32 element);
GUEST_REPLACE(foliage_mesh_storage_bind)
void BindMeshStorageBlock(agl::DrawHolder& holder, const FoliageShapeDraw& record, s32 name,
                          const agl::ShaderStorageBlock& block, s32 element);
/// The shape item's blocks and the material's two scene textures, of the context's view
GUEST_REPLACE(foliage_mesh_item_bind) void BindMeshItem(agl::DrawHolder& holder, const FoliageShapeDraw& record);
/// The material's textures that the pass's program slot reads
GUEST_REPLACE(foliage_mesh_textures_bind) void BindMeshTextures(agl::DrawHolder& holder, const FoliageShapeDraw& record);
/// The meshes as many as the indirect arguments in the list's current block say (arguments: which 16 bytes), when the
/// settings draw indirect
GUEST_REPLACE(foliage_mesh_tasks_draw)
void DrawMeshTasks(agl::DrawHolder& holder, const FoliageMeshDrawSettings& settings, const StorageBlockList& list,
                   u32 arguments);

}  // namespace gsys
