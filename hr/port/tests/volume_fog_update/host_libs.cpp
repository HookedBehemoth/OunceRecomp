// Compares gsys::UpdateVolumeFog (libs/src/gsys/gsys_VolumeFog.cpp, with gsys_VolumeFogPack.cpp and gsys_FrameTimer.cpp) with
// the engine's volume_fog_update from emu.py, in place.
// Coverage 889 / 889. Twenty-two planted bugs noticed. Limit: one thread (no waiting on a queue), no singular
// matrices; powf and exp2f are stand-ins.
// Build and run: LIBS=1 hr/port/tests/run.sh volume_fog_update [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VolumeFog.h"

using namespace arena;

enum Tag : uint32_t { T_TLS = 6, T_CORE };

namespace gsys {
u32 GetCoreIndex(nn::os::TlsSlot slot) {
    const u64 value = nn::os::GetTlsValue(slot);
    return value ? static_cast<u32>(value) - 1 : static_cast<u32>(nn::os::GetCurrentCoreNumber());
}
}  // namespace gsys
namespace nn::os {
u64 GetTlsValue(TlsSlot slot) { return next(T_TLS, {slot.innerValue})[1]; }
s32 GetCurrentCoreNumber() { return static_cast<s32>(next(T_CORE, {})[0]); }
}  // namespace nn::os

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        const auto global = [](int i) { return at<uint64_t>(kData + 8 + 8 * i); };
        gsys::FrameTimerGlobals timer;
        timer.pTimer = &at<gsys::FrameTimer>(global(0));
        timer.pThreadSystem = &at<gsys::ThreadSystem>(global(1));
        timer.pThreadRegistry = &at<gsys::ThreadRegistry>(global(2));
        timer.coreSlot.innerValue = static_cast<uint32_t>(global(3));
        gsys::VolumeFogGlobals globals;
        globals.pPlayer = &at<gsys::EnvPlayer>(global(4));
        globals.pFrameTimer = &timer;
        globals.pVfxGsys = &at<gsys::VfxGsysState>(global(5));
        globals.pModeSource = &at<gsys::VolumeFogModeSource>(global(6));
        globals.pHistorySource = &at<gsys::VolumeFogHistorySource>(global(7));
        auto& fog = at<gsys::EnvVolumeFog>(k.a[0]);
        block(&fog.contextBlock);
        gsys::UpdateVolumeFog(fog, at<gsys::RmModelScene>(k.a[1]), at<gsys::EnvView>(k.a[2]), globals);
        floats(fog.clock), floats(fog.wind), floats(fog.unk11a8), floats(fog.previousZPower), floats(fog.nearRatio);
        floats(fog.exposureRatio), floats(fog.lightScale), floats(fog.previousLightScale);
        for (const uint64_t c : {u(fog.pContext), u(fog.contextBlock.GetMemberAddress(0))}) {
            if (!in(c) || !in(c + sizeof(gsys::VolumeFogSceneContext) - 1)) continue;
            const auto& context = at<gsys::VolumeFogSceneContext>(c);
            floats(context.inverseView), floats(context.inverseProjection);
            floats(&context.startDistance, 12), floats(context.wind), floats(context.exposureRatio);
            const auto set = [](const gsys::VolumeFogSetBlock& s) { floats(&s.unk10, 24); };   // (all but the flags and the zeros)
            const auto record = [&set](const gsys::VolumeFogRecordBlock& r) {
                floats(r.unk70);
                for (const auto& s : r.sets) set(s);
            };
            record(context.sceneRecord);
            for (const auto& s : context.fogSets) set(s);
            for (const auto& r : context.areas) record(r);
        }
    });
}
