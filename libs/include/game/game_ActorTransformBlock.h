#pragma once

#include "agl/agl_DrawContext.h"
#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace game {

/// An actor model's own uniform block of a transform (actor_model_calc's and its helpers'); the class that holds it is
/// not known
struct ActorTransformBlock {
    u8 reserved00[8];
    s32 mode;                      // +0x08: 0 or not: the block's last row
    s32 kind;                      // +0x0c: its shape's kind (3: scaled)
    agl::UniformBlock block;       // +0x10
    s16 copyValues[2];             // +0x98: a value (/ 255) for each copy of the block (the frame's slot)
    f32 coverage;                  // +0x9c: of the model on screen (the visibility fade's)
};
static_assert(NN_OFFSETOF(ActorTransformBlock, block) == 0x10);
static_assert(NN_OFFSETOF(ActorTransformBlock, copyValues) == 0x98);
static_assert(NN_OFFSETOF(ActorTransformBlock, coverage) == 0x9c);

/// The block's current copy: the matrix times the rotation of the Euler angles (z.y.x; columns 0 and 2 scaled by
/// 2 * radius, column 1 by height) with the translation in column 3, then the copy's value / 255 and the mode's row;
/// flushed (actor_transform_block_write)
GUEST_REPLACE(actor_transform_block_write) void WriteActorTransformBlock(ActorTransformBlock& owner,
                                                                          const nn::util::MatrixRowMajor4x3f& matrix,
                                                                          const nn::util::Float3& translation,
                                                                          const nn::util::Float3& angles, f32 height,
                                                                          f32 radius);
/// The same with a scale (column 0 by x, 1 and 2 by 2 * y and 2 * z) (actor_transform_block_write_scaled)
GUEST_REPLACE(actor_transform_block_write_scaled) void WriteActorTransformBlockScaled(ActorTransformBlock& owner,
                                                                                      const nn::util::MatrixRowMajor4x3f& matrix,
                                                                                      const nn::util::Float3& translation,
                                                                                      const nn::util::Float3& angles,
                                                                                      const nn::util::Float3& scale);

}  // namespace game
