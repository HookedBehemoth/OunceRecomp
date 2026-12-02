// Compares gsys::UpdateShadowBoxes (libs/src/gsys/gsys_ShadowBoxes.cpp) with the engine's f_80492e10 from emu.py, in place.
// Build and run: LIBS=1 hr/port/tests/run.sh shadow_boxes [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_Env.h"

using namespace arena;

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        gsys::UpdateShadowBoxes(&at<gsys::RmShadowBoxList>(k.a[0]), &at<gsys::RmModelScene>(k.a[1]), &at<gsys::EnvView>(k.a[2]));
    });
}
