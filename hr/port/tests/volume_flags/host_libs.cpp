// Compares gsys::GraphicsVolume::ReadParams (libs/src/gsys/gsys_VolumeFlags.cpp) with the engine's 0x80b021e0 from emu.py,
// in place; every word exactly (the floats are copies).
// Build and run: LIBS=1 hr/port/tests/run.sh volume_flags [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_VolumeFlags.h"

using namespace arena;

namespace agl::utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId& type) {
    const uint32_t kind = &type == &gsys::VolumeParamTypeId ? 1 : &type == &gsys::VolumeRangeParamTypeId ? 2 : 0;
    if (kind == 0) fail("the type");
    return at<uint32_t>(u(pObject) + 8) == kind ? pObject : nullptr;
}
}  // namespace agl::utl
namespace gsys {
void VolumeLight::ReadBase(const VolumeLightParam& param) { next(1, {u(this), u(&param)}); }
// (not reached)
u64 GameBancParam::GetNameHashSeed() const { return 0; }
bool ResourceReleaseFilter::Accepts(const GameBancParamResource* pResource) const {
    next(2, {u(this), u(pResource)});
    return false;
}
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        at<gsys::GraphicsVolume>(k.a[0]).ReadParams(at<gsys::ResourceReleaseQueue*>(kData + 0x10));
    });
}
