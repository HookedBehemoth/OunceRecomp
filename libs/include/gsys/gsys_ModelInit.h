#pragma once

#include "agl/agl_TexResMgr.h"
#include "agl/agl_TextureData.h"
#include "gsys/gsys_ModelAnims.h"
#include "gsys/gsys_ModelItems.h"
#include "gsys/gsys_ModelOptions.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_ShapeCull.h"
#include "nn/g3d/g3d_ModelObj.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_OffsetList.h"

namespace gsys {

struct RenderPipelineManager;

// ---- Making a model unit (model_unit_init) ----------------------------------

/// The one piece of memory a unit's parts are cut from, in order (the game's class: model_unit_init makes it)
struct GUEST_CLASS(vt_model_init_heap) ModelInitHeap {
    /// size bytes at the next multiple of the alignment, devirtualized as the game does it
    GUEST_VIRTUAL_DEFAULT(0x0, model_init_heap_alloc, AllocOwn) void* Alloc(u64 size, s32 alignment);
    /// The class's own: model_init_heap_alloc
    GUEST_REPLACE(model_init_heap_alloc) void* AllocOwn(u64 size, s32 alignment);

    const void* pVtable = engine::pModelInitHeapVtable;   // +0x00
    u8* pBase = nullptr;    // +0x08
    u64 used = 0;           // +0x10
    u64 size = 0;           // +0x18
};
static_assert(sizeof(ModelInitHeap) == 0x20);

/// The material set, empty (material_set_ctor): its records, its views' lists
void InitMaterialSet(PassMaterialSet& set, s32 materials, s32 shapes, s32 views, ModelInitHeap& heap);

/// What the unit's making cuts its parts from, as model_unit_init passes it
struct ModelInitAlloc {
    ModelInitHeap* pHeap = nullptr;            // +0x00
    SetupAllocContext* pContext = nullptr;     // +0x08
};

/// The unit's views' LOD blocks, its list of visible shapes and its material set (each material at full alpha, its
/// flags from its shading, translucent in every view), its count of drawn items
GUEST_REPLACE(material_set_build) void BuildMaterialSet(ModelUnit* pUnit, const ModelInitAlloc* pAlloc);
/// The material's state bits and view flags from its shading's options, its own setup (SetupMaterial), its shapes'
/// items bound again, the instance listener told
GUEST_REPLACE(model_shape_flags_from_material) void SetupMaterialFlags(ModelUnit* pUnit, s32 material,
                                                                       SetupAllocContext* pContext);

/// A sampler's texture, told of when its texels change (a unit's MaterialTextures' refs: the listener's user the
/// pipeline manager's, its argument the material's MaterialTextures)
struct MaterialTextureRef : agl::TextureListener {
    const agl::TexFileData* pTexture = nullptr;   // +0x20: or null
};
static_assert(sizeof(MaterialTextureRef) == 0x28);

/// The places of a unit's parts in its one piece of memory
struct ModelInitLayout {
    ModelInitLayout(const nn::g3d::ResModel& res, s32 viewCount, usize modelSize);

    usize items = 0;         // the shapes' items, behind the model object
    usize copyRecords = 0;
    usize textureRefs = 0;
    usize textures = 0;      // a MaterialTextures per material
    usize fixedSize = 0;     // up to here
    usize size = 0;          // with the material set's parts
};

/// A shape's blocks as model_unit_init hands them to their writer (on its stack)
struct ShapeBlocksRef {
    const nn::g3d::ShapeObj* pShape = nullptr;   // +0x00
    ShapeCopyRecord* pRecord = nullptr;          // +0x08
    const u16* pRing = nullptr;                  // +0x10: the unit's ring (its copy count)
};
static_assert(sizeof(ShapeBlocksRef) == 0x18);

/// Every copy (in every view) of the shape's block at the origin (WriteShapeBlockDefaults), none out of date
GUEST_REPLACE(shape_blocks_init) void InitShapeBlocks(const ShapeBlocksRef& ref, s32 skinCount, s32 index, u32 serial);

/// The unit made of the record's model: its model object and its blocks' GPU memory, its materials' blocks and
/// textures, its shapes' blocks and items, its material set, its animations and its place, listed in its model's units
GUEST_REPLACE(model_unit_init) void InitModelUnit(ModelUnit* pUnit, const ModelInitRecord* pRecord, SetupAllocContext* pContext);

/// The engine's model unit constructor's work on the memory (inlined where a unit is made: model_group_setup, the
/// pipeline's build): its tables, its sphere its own, its serial, everything else zero
void ConstructModelUnit(ModelUnit* pUnit);

/// A texture of the model made anew: every copy of its blocks out of date, and of its shapes' of the material
/// (RenderPipelineManager::textureUser's method)
GUEST_REPLACE(model_texture_changed) void OnModelTextureChanged(RenderPipelineManager* pManager, const agl::TexData& texture,
                                                                const MaterialTextures& textures);

/// The model's animations made, put on the unit and shown at their first frame (the game's)
GUEST_CALL(model_autoplay_anim_bind) void BindModelAutoAnimsOfGame(AnimController* pController, const ModelAutoAnims* pAnims,
                                                                   ModelUnit* pUnit, sead::Heap* pAllocator);
/// The item's per-view submesh runs, one per view of its unit (the game's)
GUEST_CALL(shape_item_view_lists_alloc) void AllocShapeItemViewListsOfGame(ShapeListItem* pItem, sead::Heap* pAllocator);

}  // namespace gsys
