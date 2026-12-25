#include <cfloat>

#include "gsys/gsys_ModelComponent.h"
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
nn::util::MatrixRowMajor4x3f CalcBoxMatrix(const Box& box, const f32 (&rows)[3][3], const nn::util::Float3& translation) {
    nn::util::MatrixRowMajor4x3f out;
    const f32 base[3] = {translation.x, translation.y, translation.z};
    for (s32 i = 0; i < 3; ++i) {
        const f32* pRow = rows[i];
        out.m[i][0] = nn::util::math::fma(box.size.x, pRow[0], 0.0f);
        out.m[i][1] = nn::util::math::fma(box.size.y, pRow[1], 0.0f);
        out.m[i][2] = nn::util::math::fma(box.size.z, pRow[2], 0.0f);
        f32 moved = nn::util::math::fma(box.center.x, pRow[0], base[i]);
        moved = nn::util::math::fma(box.center.y, pRow[1], moved);
        out.m[i][3] = nn::util::math::fma(box.center.z, pRow[2], moved);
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

    const auto* pActor = static_cast<const ModelActor*>(pModelUnit);
    const bool isActorSize = NN_UTIL_HAS_ANY(flags, WaterVolumeItemFlag::SizeFromModel);
    if (isActorSize && pActor != nullptr) {   // the actor's box, as high as the shape
        bounds.min.x = pActor->boxMin[0];
        bounds.min.z = pActor->boxMin[2];
        bounds.max.x = pActor->boxMax[0];
        bounds.max.z = pActor->boxMax[2];
    }
    Box box;
    box.center = {(bounds.max.x + bounds.min.x) * 0.5f, (bounds.max.y + bounds.min.y) * 0.5f,
                  (bounds.max.z + bounds.min.z) * 0.5f};
    box.size = {bounds.max.x - bounds.min.x, bounds.max.y - bounds.min.y, bounds.max.z - bounds.min.z};
    if (!isActorSize) {
        const auto& m = body.matrix.m;
        const f32 rows[3][3] = {{m[0][0], m[0][1], m[0][2]}, {m[1][0], m[1][1], m[1][2]}, {m[2][0], m[2][1], m[2][2]}};
        world = CalcBoxMatrix(box, rows, {m[0][3], m[1][3], m[2][3]});
    } else if (pActor != nullptr) {
        world = CalcBoxMatrix(box, pActor->rows, {pActor->translation[0], pActor->translation[1], pActor->translation[2]});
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
