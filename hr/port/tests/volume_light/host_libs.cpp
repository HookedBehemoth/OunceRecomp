// Compares gsys::VolumeLight::ReadBase (libs/src/gsys/gsys_VolumeLight.cpp) with the engine's f_80b02db0 from emu.py, in
// place.
// Coverage 457 / 633 (unreached: the one-time type set-up of each value). Seven planted bugs noticed. Limit: angles
// within -500 to 900 degrees.
// Build and run: LIBS=1 hr/port/tests/run.sh volume_light [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_VolumeFlags.h"

using namespace arena;

namespace agl::utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId&) { return at<const void*>(u(pObject) + 8); }
}  // namespace agl::utl

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) { at<gsys::VolumeLight>(k.a[0]).ReadBase(at<gsys::VolumeLightParam>(k.a[1])); });
}
