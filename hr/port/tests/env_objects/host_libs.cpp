// Compares libs/src/gsys/gsys_EnvObjects.cpp with the engine's functions from emu.py (the kinds there), in place.
// Build and run: LIBS=1 hr/port/tests/run.sh env_objects [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_EnvObjects.h"

using namespace arena;

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        switch (k.kind) {
        case 0:
            gsys::UpdateProceduralLights(&at<gsys::RmScene>(k.a[0]), at<gsys::EnvLights>(k.a[1]), at<gsys::RmItem>(k.a[2] - 0x20),
                                         k.a[3], at<const gsys::RmGraphicsState*>(kData + 8));
            floats(at<gsys::RmItem>(k.a[2] - 0x20).blendedLight.direction);
            break;
        case 1:
            gsys::UpdateSceneEf8(&at<gsys::EnvEf8>(k.a[0]), &at<gsys::RmModelScene>(k.a[2]), &at<gsys::EnvView>(k.a[3]));
            break;
        case 2:
            block(&at<gsys::EnvC10View>(k.a[0]).block);
            at<gsys::EnvC10>(k.a[0]).Update(k.a[1]);
            break;
        case 3: {
            auto& object = at<gsys::EnvCa8View>(k.a[0]);
            auto* records = reinterpret_cast<gsys::EnvCa8ViewRecord*>(object.pRecords);
            for (int i = 0; i < 2; i++) block(&records[i].exposureBlock), block(&records[i].toneCurveBlock);
            gsys::UpdateToneCurve(object, k.a[1]);
            for (int i = 0; i < 2; i++)
                floats(records[i].exposureBlock.GetMemberAddress(0), 1), floats(records[i].toneCurveBlock.GetMemberAddress(0), sizeof(gsys::EnvToneCurveBlock) / 4);
            break;
        }
        }
    });
}
