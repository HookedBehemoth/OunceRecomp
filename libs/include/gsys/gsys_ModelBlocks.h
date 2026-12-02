#pragma once

#include "gsys/gsys_ModelUnit.h"
#include "nn/g3d/g3d_ShapeObj.h"

namespace gsys {

/// nn::g3d::ModelObj::CalculateShape (shape_world_write_units): the rigid shapes' world matrices and the blend shapes of
/// a copy
void CalculateModelShapes(ModelUnit& unit, u32 copy);

}  // namespace gsys
