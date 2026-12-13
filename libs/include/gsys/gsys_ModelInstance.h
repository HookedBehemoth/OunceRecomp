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
/// An instance's element of its uniform block and its members' dirty bits, as the ring writers take them (their
/// callers' local)
struct InstanceRingRef {
    const agl::UniformBlock* pBlock = nullptr;   // +0x00: ModelInstance::pUniformBlock
    s32 element = 0;                             // +0x08: the instance's element of copy 0
    u64* pOutdated = nullptr;                    // +0x10: ModelInstance::outdated
};
static_assert(sizeof(InstanceRingRef) == 0x18);

/// Member `member` of the element's copy `copy` from value, its pool's cache written back, then the member current in
/// that copy and out of date in the others: a matrix of 0x30 bytes (a row member, 14..21, at member 14's offset + 0x30
/// each), the element flushed as the block flushes one; a vector of 12 bytes (a row 12 each), flushed through the place
GUEST_REPLACE(instance_ring_matrix_write) void WriteRingMatrix(const InstanceRingRef& ref, u32 member,
                                                               const nn::util::MatrixRowMajor4x3f& value, u32 copy);
GUEST_REPLACE(instance_ring_vector_write) void WriteRingVector(const InstanceRingRef& ref, u32 member,
                                                               const nn::util::Float3& value, u32 copy);

/// The instance's next copy becomes the current one with the world matrix given (null: none), its offset (the
/// instance's translation when split off, else zeros) and its translation, or the identity and zeros for an identity
/// instance; then its members from the newest copies (instance_world_matrix_write)
GUEST_REPLACE(instance_world_matrix_write) void WriteInstanceWorldMatrix(ModelInstance& instance,
                                                                         const nn::util::MatrixRowMajor4x3f* pWorld);
/// The instance's next copy becomes the current one, its members from the newest copies (an identity instance's
/// matrix members written)
void AdvanceInstanceCopy(ModelInstance& instance, const nn::g3d::ShapeMemberTable& table);
void RefreshRingCopies(ModelInstance& instance, const nn::g3d::ShapeMemberTable& table);

// ---- The LOD and seed rows --------------------------------------------------

/// A placement's instance in the LOD and seed list
struct LodSeedEntry {
    u8 reserved00[8] = {};
    ModelInstance* pInstance = nullptr;   // +0x08: its resource is the placement (LodInstanceResource)
    u8 reserved10[8] = {};
    u32 id = 0;                           // +0x18: row 6's first word
    u8 reserved1c[4] = {};
};
static_assert(sizeof(LodSeedEntry) == 0x20);
static_assert(NN_OFFSETOF(LodSeedEntry, id) == 0x18);

/// The placements whose shape blocks get their LOD values and seed (this frame's)
struct LodSeedList {
    u32 count = 0;
    u8 reserved04[4] = {};
    LodSeedEntry* pEntries = nullptr;     // +0x08
};
static_assert(NN_OFFSETOF(LodSeedList, pEntries) == 0x08);

/// Each placement's seed (its hash scaled to 0..1) and rows (the scale, the bounds, the GameModelController's general
/// instance parameters, the position with the water fog type, the id) into its instance's next copy, or, once its
/// model is ready and has no instance set, into every shape block of the model; the model's info gets the controller's
/// LOD coefficients. Then the placement is marked written
GUEST_REPLACE(shape_block_lod_seed_write) void WriteShapeBlockLodSeed(LodSeedList& list);

}  // namespace gsys
