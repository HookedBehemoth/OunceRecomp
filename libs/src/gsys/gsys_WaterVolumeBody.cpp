#include <cfloat>

#include "game/game_ActorModelFade.h"
#include "gsys/gsys_Water.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_Math.h"

// A water volume's place from its physics body

namespace gsys {

namespace {

struct Box {
    nn::util::Float3 center;
    nn::util::Float3 size;
};

/// The unit cube to the box under the matrix (rounded as the engine's, which has the zeros of the size's matrix in it)
nn::util::MatrixRowMajor4x3f CalcBoxMatrix(const Box& box, const nn::util::Float3 (&rows)[3], const nn::util::Float3& translation) {
    nn::util::MatrixRowMajor4x3f out;
    const f32 base[3] = {translation.x, translation.y, translation.z};
    for (s32 i = 0; i < 3; ++i) {
        const nn::util::Float3& row = rows[i];
        out.m[i][0] = nn::util::math::fma(box.size.x, row.x, 0.0f);
        out.m[i][1] = nn::util::math::fma(box.size.y, row.y, 0.0f);
        out.m[i][2] = nn::util::math::fma(box.size.z, row.z, 0.0f);
        f32 moved = nn::util::math::fma(box.center.x, row.x, base[i]);
        moved = nn::util::math::fma(box.center.y, row.y, moved);
        out.m[i][3] = nn::util::math::fma(box.center.z, row.z, moved);
    }
    return out;
}

}  // namespace

bool WaterVolumeItem::SetFromBody(PhysicsBody& body) {
    nn::os::LockMutex(&body.mutex);
    const PhysicsShape& shape = *body.pShape;
    nn::os::UnlockMutex(&body.mutex);
    const s32 kind = shape.GetKind();
    if (kind != PhysicsShape::Kind_WaterA && kind != PhysicsShape::Kind_WaterB) return false;
    sead::BoundBox3f bounds;
    bounds.min = {FLT_MAX, FLT_MAX, FLT_MAX};
    bounds.max = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
    shape.CalcBox(&bounds);

    const bool isActorSize = NN_UTIL_HAS_ANY(flags, WaterVolumeItemFlag::SizeFromModel);
    if (isActorSize && pModelActor != nullptr) {   // the actor's box, as high as the shape
        bounds.min.x = pModelActor->boundsMin.x;
        bounds.min.z = pModelActor->boundsMin.z;
        bounds.max.x = pModelActor->boundsMax.x;
        bounds.max.z = pModelActor->boundsMax.z;
    }
    Box box;
    box.center = {(bounds.max.x + bounds.min.x) * 0.5f, (bounds.max.y + bounds.min.y) * 0.5f,
                  (bounds.max.z + bounds.min.z) * 0.5f};
    box.size = {bounds.max.x - bounds.min.x, bounds.max.y - bounds.min.y, bounds.max.z - bounds.min.z};
    if (!isActorSize) {
        const auto& m = body.matrix.m;
        const nn::util::Float3 rows[3] = {{m[0][0], m[0][1], m[0][2]}, {m[1][0], m[1][1], m[1][2]}, {m[2][0], m[2][1], m[2][2]}};
        world = CalcBoxMatrix(box, rows, {m[0][3], m[1][3], m[2][3]});
    } else if (pModelActor != nullptr) {
        world = CalcBoxMatrix(box, pModelActor->rotation, pModelActor->position);
    }
    // (an actor's volume of the actor's size keeps its matrix; the engine's radius is then what the registers held)
    sphere.x = world.m[0][3];
    sphere.y = world.m[1][3];
    sphere.z = world.m[2][3];
    shapeKind = kind;
    f32 length = nn::util::math::fma(box.size.y, box.size.y, box.size.x * box.size.x);
    length = nn::util::math::fma(box.size.z, box.size.z, length);
    sphere.w = nn::util::math::sqrt(length);
    return true;
}

}  // namespace gsys
