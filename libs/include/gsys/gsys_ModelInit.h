#pragma once

#include "agl/agl_TexResMgr.h"
#include "gsys/gsys_ModelItems.h"
#include "gsys/gsys_ModelOptions.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_ShapeCull.h"
#include "nn/g3d/g3d_ModelObj.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_OffsetList.h"

namespace gsys {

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

/// The material's state bits and view flags, from its shading's options; its shapes' items are bound again
/// (model_shape_flags_from_material)
void SetupMaterialFlags(ModelSetupUnit& unit, s32 material, SetupAllocContext* pCtx);
/// The unit's +0x2d0: the material's flags and state class from its shading. (Two classes of units do more first.)
void SetupMaterialStateClass(PassUnit& unit, s32 material);

/// What the unit's making cuts its parts from, as model_unit_init passes it
struct ModelInitAlloc {
    ModelInitHeap* pHeap = nullptr;            // +0x00
    SetupAllocContext* pContext = nullptr;     // +0x08
};

/// The unit's views' LOD blocks, its list of visible shapes and its material set (each material at full alpha, its
/// flags from its shading, translucent in every view), its count of drawn items
GUEST_REPLACE(material_set_build) void BuildMaterialSet(ModelUnit* pUnit, const ModelInitAlloc* pAlloc);
/// The material's state bits and view flags from its shading's options, its shapes' items bound again (the game's)
GUEST_CALL(model_shape_flags_from_material) void SetupMaterialFlagsOfGame(ModelUnit* pUnit, s32 material,
                                                                           SetupAllocContext* pContext);

/// A sampler's texture, told of when its texels change
struct MaterialTextureRef {
    sead::ListNode node{};                        // +0x00: in the texture's list
    const void* pTarget = nullptr;                // +0x10: see ModelInitEnv
    MaterialTextures* pOwner = nullptr;           // +0x18
    const agl::BoundTexture* pTexture = nullptr;  // +0x20: or null
};
static_assert(sizeof(MaterialTextureRef) == 0x28);

/// The streamed textures' records: one piece of memory, with a spare record at one of its ends
struct TextureRecordHeap {
    virtual bool Contains(const agl::BoundTexture* pTexture) const;   // +0xa0

    static constexpr u64 RecordSize = 0xe0;
    static constexpr s32 SpareFirst = 1;
    const u8* pRecords = nullptr;   // +0x28
    u64 size = 0;                   // +0x30
    s32 spare = 0;                  // +0x80
};

/// The texture manager, as far as a model needs it
class ModelTextureManager {
public:
    virtual ~ModelTextureManager() = default;
    /// The ref gets a texture's texels while it is linked (texres_acquire, not ported)
    virtual void Acquire(const agl::BoundTexture& texture, const agl::TexNameKey& key, MaterialTextureRef& ref) = 0;

    const TextureRecordHeap* pRecords = nullptr;   // +0x38
};

/// A model file as it was loaded, with its units
struct ModelFileUnits {
    nn::os::MutexType mutex;             // +0x3f8
    sead::OffsetList<ModelUnit> units;   // +0x418
};

/// What a unit's making needs from around it
class ModelInitEnv {
public:
    virtual ~ModelInitEnv() = default;
    /// The GPU memory of the model's uniform blocks (not ported)
    virtual void MakeBlocks(ModelSetupUnit& unit, nn::g3d::ModelObj& obj, SetupAllocContext* pCtx) = 0;
    /// The unit's own animations, from its file: whether there are any (file +0x3c8), and their making
    virtual bool HasAutoAnims() const = 0;
    virtual AnimController* MakeAutoAnims(ModelSetupUnit& unit, SetupAllocContext* pCtx) = 0;

    ModelTextureManager* pTextures = nullptr;   // or null
    const void* pTextureTarget = nullptr;       // the scene's, told of a change of a texture
    ModelFileUnits* pFile = nullptr;            // the unit's
};

/// A unit as its making sees it, the one object
struct ModelInitUnit {
    ModelSetupUnit setup;
    nn::g3d::ModelObj& obj;   // its part +0xd8
    ModelUnit& cull;
};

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

/// model_unit_init: makes the unit of the record's model file
void InitModelUnit(ModelInitUnit& unit, const ModelInitRecord& record, ModelInitEnv& env, SetupAllocContext* pCtx);

}  // namespace gsys
