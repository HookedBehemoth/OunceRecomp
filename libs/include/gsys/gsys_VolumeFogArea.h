// An actor's volume fog area.
#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_Env.h"
#include "nn/util/util_MathTypes.h"
#include "settings/VolumeFogCommonParam.h"

namespace gsys {

using game::gfx::VolumeFogCommonParam;

/// The component of an actor that has a fog area
struct VolumeFogArea {
    u8 reserved00[0x4c] = {};
    f32 height = 0.0f;               // +0x4c

    /// volume_fog_area_set_fill: the fog record of the area's parameters
    void FillRecord(EnvFogRecord& record, const VolumeFogCommonParam& param) const;
};
static_assert(NN_OFFSETOF(VolumeFogArea, height) == 0x4c);

}  // namespace gsys
