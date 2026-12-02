// Compares gsys::PackVolumeFogRecord and PackVolumeFogSet (libs/src/gsys/gsys_VolumeFogPack.cpp) with the engine's
// volume_fog_record_pack and volume_fog_set_pack from emu.py.
// Coverage 191 / 191. Nine planted bugs noticed. Limit: powf is a stand-in.
// Build and run: LIBS=1 hr/port/tests/run.sh volume_fog_pack [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_VolumeFog.h"

using namespace arena;

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        if (k.kind == 0) {
            gsys::PackVolumeFogRecord(at<gsys::VolumeFogRecord>(k.a[0]), &at<gsys::VolumeFogRecordBlock>(k.a[1]));
        } else {
            gsys::PackVolumeFogSet(at<gsys::EnvFogRecord>(k.a[0]), &at<gsys::VolumeFogSetBlock>(k.a[1]));
        }
    });
}
