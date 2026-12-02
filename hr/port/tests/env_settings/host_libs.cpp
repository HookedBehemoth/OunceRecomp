// Compares gsys::EnvValues448::Get (libs/src/gsys/gsys_EnvSettings.cpp, with the blend of gsys_EnvValues.cpp) and
// gsys::GetEnvBlendType (gsys_EnvBlendType.cpp) with the engine's f_803e57d0 and f_803e7020 from emu.py, in place.
// Coverage 607 / 612. Fifteen planted bugs noticed. Limits: a settings' value 0x83431d30, its blend type 0x83440f80
// and the default parameter 0x802d4280 are stand-ins; no value is NaN.
// Build and run: LIBS=1 hr/port/tests/run.sh env_settings [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_EnvBlendType.h"

using namespace arena;

namespace agl::utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId&) { return at<const void*>(u(pObject) + 8); }
}  // namespace agl::utl
namespace nn::os {
void LockMutex(MutexType*) {}
void UnlockMutex(MutexType*) {}
}  // namespace nn::os
namespace gsys {
f32 EnvSettings::GetValue(s32 index) const { return bf(next(1, {u(this), static_cast<uint32_t>(index)})[2]); }
EnvBlendType GetEnvSettingsBlendType(s32 index) {
    return static_cast<EnvBlendType>(static_cast<int>(next(2, {static_cast<uint32_t>(index)})[1]));
}
const void* FindDefaultParam(const char* const& typeName) {
    if (std::strcmp(typeName, "game__wm__WmGlobalParam") != 0) fail("the type's name");
    return reinterpret_cast<const void*>(next(3, {at<uint64_t>(kData + 16)})[0]);
}
}  // namespace gsys

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        if (k.kind == 0) {
            const float value = at<gsys::EnvValues448>(k.a[0]).Get(static_cast<s32>(k.a[1]), 0);
            if (!libs_compare::near(fb(value), static_cast<uint32_t>(k.result))) fail("the value");
            return;
        }
        gsys::WmParamSet::s_pInstance = at<const gsys::WmParamSet*>(kData + 8);
        if (static_cast<uint32_t>(gsys::GetEnvBlendType(static_cast<s32>(k.a[0]))) != static_cast<uint32_t>(k.result)) fail("the type");
    });
}
