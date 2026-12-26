#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace nn::vfx {
struct InitContext;
class ModuleResource;
}  // namespace nn::vfx

namespace gsys {

/// gsys' bone emission module resource (custom module 5; its modules' vtable g_84b39e50; gsys_VfxBoneEmission.cpp).
/// Its particles start on bones of the set's actor's models (BoneIndex0..7), one model after the other, and follow
/// them when the resource says so
nn::vfx::ModuleResource* CreateVfxBoneEmissionResource(nn::vfx::InitContext* pContext);

struct ModelUnit;

/// A bone of a model group: the unit's (skeleton's) index and the bone's
struct VfxBoneHandle {
    u16 skeleton = 0;
    s16 bone = 0;     // -1: none
    u32 reserved04 = 0;
};
static_assert(sizeof(VfxBoneHandle) == 8);

/// A model of an actor's (its model unit's +0x1d0 entries): a group of model units (gsys::CreateModelGroup's class), as the
/// bone emission asks it
struct GUEST_CLASS(vt_model_group) VfxBoneModel {
    /// f_80120b30: whether the handle names a bone
    GUEST_VIRTUAL(0x0) bool IsBoneValid(const VfxBoneHandle* pHandle) const;
    /// f_80120a70: the bone's world matrix from its unit (true)
    GUEST_VIRTUAL(0x8) bool CalcBoneMatrix(nn::util::MatrixRowMajor4x3f* pOut, const VfxBoneHandle* pHandle) const;

    u8 reserved00[0x28];
    ModelUnit* const* const* ppUnits;   // +0x28: by the skeleton's index, each first word the unit
};
static_assert(NN_OFFSETOF(VfxBoneModel, ppUnits) == 0x28);

}  // namespace gsys
