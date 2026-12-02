// The libs side of a pre-actor type's loaded model: gsys::ResourceSlot::GetReadyUnit (gsys_ModelViews.cpp) on emu.py's cases
// (arena.h). The result is compared exactly.
#include "port/tests/arena.h"

#include "gsys/gsys_ModelUnit.h"
#include "sead/sead_Buffer.h"

using namespace arena;

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        auto& slots = at<sead::Buffer<gsys::ResourceSlot>>(k.a[0] + 0xb0);
        gsys::LodGlobals globals;
        globals.loaderTlsLow = k.a[2], globals.loaderTlsHigh = k.a[3], globals.currentTls = k.a[4];
        if (u(slots.get(static_cast<s32>(k.a[1])).GetReadyUnit(globals)) != k.result) fail("the result");
    });
}
