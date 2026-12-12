#pragma once

#include "gsys/gsys_ModelViews.h"
#include "nn/g3d/g3d_ShapeObj.h"

namespace gsys {

/// An instance at the origin, in every view (model_instance_construct; its vtable is the engine's)
void ConstructModelInstance(ModelInstance* pInstance);

// ---- World matrix & ring copies ---------------------------------------------

/// SetModelWorldMatrixFull's flags: the instance's translation goes into the offset member, not into the matrix
constexpr u32 WorldMatrixSplitOffset = 1u << 0;

/// The instance's world matrix (its rows scaled, then the model's 3x4 matrix) and its world sphere (the center through
/// the scaled rows, the radius by the largest scale), into the ring's next copy: the matrix, the offset and the
/// translation members (the identity and zeros for a ModelInstanceFlag::kIdentity instance)
GUEST_REPLACE(model_world_matrix_set_full) void SetModelWorldMatrixFull(f32 radius, ModelInstance& instance,
                                                                        const f32* pCenter, const f32* pModelMtx, u32 flags);
/// The instance's next copy becomes the current one, its members from the newest copies (an identity instance's
/// matrix members written)
void AdvanceInstanceCopy(ModelInstance& instance, const nn::g3d::ShapeMemberTable& table);
void RefreshRingCopies(ModelInstance& instance, const nn::g3d::ShapeMemberTable& table);

// ---- The LOD and seed rows --------------------------------------------------

struct LodSeedPlacement {
    static constexpr u32 Flag_Written = 0x100000u;

    u32 flags = 0;
    u32 row5[3] = {};
    const ActorInfoValues* pBounds = nullptr;
    nn::g3d::LodSeedUnit* pUnit = nullptr;
    f32 generalInstanceParams[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    f32 lodStartDistCoef = 1.0f;
    f32 lodMaxLevelDistScale = 1.0f;
    s32 waterFogType = 0;
};

struct LodSeedEntry {
    ModelInstance* pInstance = nullptr;
    LodSeedPlacement* pPlacement = nullptr;
    u32 word18 = 0;
};

struct LodSeedList {
    s32 count = 0;
    LodSeedEntry* pEntries = nullptr;
};

void WriteShapeBlockLodSeed(LodSeedList& list, const nn::g3d::ShapeMemberTable& table);

}  // namespace gsys
