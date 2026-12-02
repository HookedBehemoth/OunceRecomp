// Compares gsys::VolumeFogArea::FillRecord (libs/src/gsys/gsys_VolumeFogArea.cpp) with the engine's volume_fog_area_set_fill
// from emu.py, in place.
// Coverage 592 / 812 (unreached: the one-time type set-up of each value). Seven planted bugs noticed.
// Build and run: LIBS=1 hr/port/tests/run.sh volume_fog_area [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_VolumeFogArea.h"

using namespace arena;

namespace agl::utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId&) { return at<const void*>(u(pObject) + 8); }
}  // namespace agl::utl

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        at<gsys::VolumeFogArea>(k.a[0]).FillRecord(at<gsys::EnvFogRecord>(k.a[1]), at<gsys::VolumeFogAreaParam>(k.a[2]));
    });
}
