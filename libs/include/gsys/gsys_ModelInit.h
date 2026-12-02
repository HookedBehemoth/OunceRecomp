#pragma once

#include "gsys/gsys_ModelItems.h"
#include "gsys/gsys_ModelOptions.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_ModelViews.h"

namespace gsys {

// ---- Making a model unit (model_unit_init) ----------------------------------

/// The one piece of memory a unit's parts are cut from, in order
struct ModelInitHeap {
    virtual void* Alloc(u64 size, s32 alignment);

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

/// The unit's views' LOD blocks, its list of visible shapes and its material set (material_set_build)
void BuildModelMaterialSet(ModelSetupUnit& unit, ModelInitHeap& heap, SetupAllocContext* pCtx);

}  // namespace gsys
