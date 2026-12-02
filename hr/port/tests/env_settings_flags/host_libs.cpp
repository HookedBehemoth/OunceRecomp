// Compares gsys::EnvSettings::HasFlag, GetColor and GetVector (libs/src/gsys/gsys_EnvSettingsPalette.cpp) with the
// engine's 0x803dfcd0, 0x803f2130 and 0x83434840 from emu.py. Nothing is computed, so everything is compared exactly.
// Nine planted bugs noticed. Not reached: the type ids' first use.
// Limit: the settings' flag bytes are 0 or 1 (the engine tests some with "== 1", others by bit 0).
// Build and run: LIBS=1 hr/port/tests/run.sh env_settings_flags [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_EnvValues.h"

using namespace arena;

namespace agl::utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId&) { return at<const void*>(u(pObject) + 8); }
}  // namespace agl::utl
int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        const auto& settings = at<gsys::EnvSettings>(k.a[0]);
        const auto index = static_cast<s32>(k.a[1]);
        if (k.kind == 0) {
            if (settings.HasFlag(index) != k.result) fail("the flag");
        } else if (k.kind == 1) {
            at<nn::util::Float4>(k.a[7]) = settings.GetColor(index);
        } else {
            at<nn::util::Float3>(k.a[7]) = settings.GetVector(index);
            at<uint32_t>(k.a[7] + 12) = at<uint32_t>(u(&g_want[k.a[7] - kData + 12]));   // (a vector has no fourth word)
        }
    });
}
