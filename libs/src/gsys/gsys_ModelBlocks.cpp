#include "gsys/gsys_ModelBlocks.h"

#include "nn/g3d/g3d_SkeletonObj.h"

namespace gsys {

namespace {

constexpr u8 SkinnedShapeWorld = 1u << 0;   // ModelUnit::modelFlags: skinned shapes have a world matrix too

}  // namespace

void CalculateModelShapes(ModelUnit& unit, u32 copy) {
    using nn::g3d::ShapeObj;
    for (u32 k = 0; k < unit.shapeCount; ++k) {
        ShapeObj& shape = unit.pShapeEntries[k];
        const nn::g3d::ResShape& resource = *shape.GetResource();
        const bool hasWorld = resource.vertexSkinCount == 0 || (unit.modelFlags & SkinnedShapeWorld);
        if (hasWorld && !shape.IsPerView()) shape.CalculateShape(0, unit.pSkeleton->GetWorldMatrix(resource.boneIndex), copy);
        if ((shape.GetFlags() & ShapeObj::Flag_WeightsMask) == ShapeObj::Flag_WeightsMask) shape.CalculateBlendShape(copy);
    }
}

}  // namespace gsys
