// Compares gsys::SceneEnvValues::Get and gsys::EnvWorldParams::GetAdjusted (libs/src/gsys/gsys_EnvValues.cpp) with the
// engine's functions from emu.py.
// Build and run: LIBS=1 hr/port/tests/run.sh env_values [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvValues.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"

using namespace arena;

namespace nn::os {
void LockMutex(MutexType* pMutex) { next(1, {u(pMutex)}); }
void UnlockMutex(MutexType* pMutex) { next(2, {u(pMutex)}); }
}  // namespace nn::os

namespace {
struct Source final : gsys::EnvValueSource {
    void unkSlot10() override {}
    void unkSlot18() override {}
    void unkSlot20() override {}
    void unkSlot28() override {}
    bool GetFlag(int, unsigned) const override { return false; }
    nn::util::Float3 GetVector(int, unsigned) const override { return {}; }
    nn::util::Float4 GetColor(int, unsigned) const override { return {}; }
    float GetValue(int index, unsigned kind) const override {
        return bf(static_cast<uint32_t>(next(3, {u(this), static_cast<uint32_t>(index), kind})[3]));
    }
};
}  // namespace

namespace gsys {
EnvBlendType GetEnvBlendType(s32 index) {
    return static_cast<EnvBlendType>(static_cast<int>(next(4, {static_cast<uint32_t>(index)})[1]));
}
f32 EnvValues448::Get(s32 index, u32 kind) const {
    return bf(static_cast<uint32_t>(arena::next(5, {u(this), static_cast<uint32_t>(index), kind})[3]));
}
}  // namespace gsys

int main(int argc, char** argv) {
    static const Source source;
    return run(argc, argv, [](const Case& k) {
        const uint64_t values = k.kind == 0 ? k.a[0] : k.a[0] + 0x60;
        for (int i = 0; i < 3; i++)
            if (const uint64_t p = at<uint64_t>(values + 0x10 + 8 * i)) put_vtable(p, &source);
        const float got = k.kind == 0 ? at<gsys::SceneEnvValues>(k.a[0]).Get(static_cast<int>(k.a[1]), static_cast<uint32_t>(k.a[2]))
                                      : at<gsys::EnvWorldParams>(k.a[0]).GetAdjusted(static_cast<int>(k.a[1]), at<gsys::RmScene>(k.a[2]));
        if (k.kind != 0 && in(u(at<gsys::RmScene>(k.a[2]).pShadingAnalyzer))) {   // (blended values)
            const auto& light = *at<gsys::RmScene>(k.a[2]).pShadingAnalyzer;
            floats(light.weightA), floats(light.weightB), floats(light.lowB), floats(light.highB);
        }
        const float want = bf(static_cast<uint32_t>(k.result));
        const bool same = libs_compare::near(fb(got), fb(want)) || (std::isnan(got) && std::isnan(want));
        if (!same) fail("the value");
    });
}
