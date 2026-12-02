// Compares the palette's color functions (libs/src/gsys/gsys_EnvPalette.cpp, gsys_CharaLight.cpp) with the engine's:
// kind 0 / 1 SceneEnvValues::GetColor 0x803e2380 / GetVector 0x83440280, 2 / 3 EnvValues448::GetColor 0x803f1e40 /
// GetVector 0x803ccba0, 4 CalcColorTemperature 0x831fa050, 5 FillVolumeFogSet 0x803da300, 6 / 7
// CharaLightUpdater::Apply 0x803dfa90 / ApplyOverride 0x803e5420.
// Stand-ins: the palettes' own values, the settings' flags, colors, vectors, numbers and blend types, the curve.
// Exact: all calls and their arguments, every word but the computed floats. Those may be off by u = 2^-24 times:
//   a color's or vector's straight blend: 8 x the largest input (a difference, a product, a sum, the fused ones' rest);
//   a vector's log blend: 5750 x the value (the exponent: up to 23 in size, each with 6 roundings, and the C library's);
//   a brightness blend's w: 250 x the value (all inputs 0.5 to 2: three blends and two weighted sums, each at most
//   doubled by the division); 5750 when a w is tiny (the exponent up to 23 times as large);
//   and more near black, where the color's own error (8 x the largest input) is divided by its brightness: 32 x the
//   largest input x (the largest input + w) / the brightness;
//   a temperature's color: 200 in all (25 roundings, terms up to 8); a direction: 4 in all (two C library values).
// 34 of 35 planted bugs noticed (the other: 1 / ln 2 off by 3.5e-6, below the log blend's bound; off by 2e-4 it is).
// Not reached: the shortcuts for known palette classes (they run the same virtual getter), NaN, infinity.
// Limits: no NaN; colors are 0.5 to 2, 0 or negative as a whole. The fog set's values are not blended (env_values does).
// Build and run: LIBS=1 hr/port/tests/run.sh env_palette [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvBlendType.h"
#include "gsys/gsys_EnvPalette.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"

using namespace arena;
using nn::util::Float3;
using nn::util::Float4;

namespace {
float g_largest;      // of the inputs
bool g_small;         // a w outside 0.5 to 2
bool g_hasLog;

float input(uint64_t w) {
    const float x = bf(w);
    g_largest = std::fmax(g_largest, std::fabs(x));
    return x;
}
Float4 color(const uint64_t* w) {
    const Float4 c{input(w[0]), input(w[1]), input(w[2]), input(w[3])};
    g_small = g_small || c.w < 0.5f || c.w > 2.0f;
    return c;
}
Float3 vector(const uint64_t* w) { return {input(w[0]), input(w[1]), input(w[2])}; }
uint64_t i(s32 index) { return static_cast<uint32_t>(index); }

struct Source final : gsys::EnvValueSource {
    void unkSlot10() override {}
    void unkSlot18() override {}
    void unkSlot20() override {}
    void unkSlot28() override {}
    bool GetFlag(int index, unsigned kind) const override { return next(3, {u(this), i(index), kind})[3] & 1; }
    float GetValue(int index, unsigned kind) const override { return bf(next(4, {u(this), i(index), kind})[3]); }
    Float3 GetVector(int index, unsigned kind) const override { return vector(next(5, {u(this), i(index), kind}) + 3); }
    Float4 GetColor(int index, unsigned kind) const override { return color(next(6, {u(this), i(index), kind}) + 3); }
};
const Source g_source;
}  // namespace

namespace nn::os {
void LockMutex(MutexType* pMutex) { next(1, {u(pMutex)}); }
void UnlockMutex(MutexType* pMutex) { next(2, {u(pMutex)}); }
}  // namespace nn::os
namespace agl::utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId&) { return at<const void*>(u(pObject) + 8); }
}  // namespace agl::utl
namespace gsys {
const agl::utl::ParameterTypeId SceneShadingAnalyzerParamTypeId{&SceneShadingAnalyzerParamTypeId};
bool EnvSettings::HasFlag(s32 index) const { return next(7, {u(this), i(index)})[2] & 1; }
Float4 EnvSettings::GetColor(s32 index) const { return color(next(8, {u(this), i(index)}) + 2); }
Float3 EnvSettings::GetVector(s32 index) const { return vector(next(9, {u(this), i(index)}) + 2); }
EnvBlendType GetEnvSettingsBlendType(s32 index) {
    const auto type = static_cast<EnvBlendType>(static_cast<int>(next(10, {i(index)})[1]));
    g_hasLog = g_hasLog || type == EnvBlendType::Log;
    return type;
}
f32 EnvValues448::Get(s32 index, u32 kind) const { return bf(arena::next(11, {u(this), i(index), kind})[3]); }
f32 CalcParameterCurve(const agl::utl::ParameterCurve& curve, f32 x) { return bf(next(12, {u(&curve), fb(x)})[2]); }
const void* FindDefaultParam(const char* const&) { return reinterpret_cast<const void*>(next(13, {at<uint64_t>(kData + 16)})[0]); }
}  // namespace gsys

int main(int argc, char** argv) {
    g_exact = true;
    const auto call = [](const Case& k) {
        g_largest = 0.0f, g_small = g_hasLog = false;
        const auto index = static_cast<s32>(k.a[1]);
        const auto kind = static_cast<u32>(k.a[2]);
        const uint64_t out = k.kind < 5 ? k.a[7] : 0;
        const auto put3 = [&](const Float3& v) {
            at<Float3>(out) = v;
            at<uint32_t>(out + 12) = at<uint32_t>(u(&g_want[out - kData + 12]));   // (a vector has no fourth word)
        };
        if (k.kind < 2 || k.kind == 5) {
            gsys::WmParamSet::s_pInstance = at<const gsys::WmParamSet*>(kData + 8);
            const uint64_t values = k.kind == 5 ? k.a[0] + 0x60 : k.a[0];
            for (int n = 0; n < 3; n++)
                if (const uint64_t p = at<uint64_t>(values + 0x10 + 8 * n)) put_vtable(p, &g_source);
        }
        switch (k.kind) {
        case 0:
            at<Float4>(out) = at<gsys::SceneEnvValues>(k.a[0]).GetColor(index, kind);
            break;
        case 1:
            put3(at<gsys::SceneEnvValues>(k.a[0]).GetVector(index, kind));
            break;
        case 2:
            at<Float4>(out) = at<gsys::EnvValues448>(k.a[0]).GetColor(index);
            break;
        case 3:
            put3(at<gsys::EnvValues448>(k.a[0]).GetVector(index));
            break;
        case 4:
            at<Float4>(out) = gsys::CalcColorTemperature(bf(k.a[8]), bf(k.a[9]));
            break;
        case 5:
            gsys::FillVolumeFogSet(&at<gsys::EnvFogRecord>(k.a[1]), at<gsys::EnvWorldParams>(k.a[0]), kind);
            break;
        default: {
            auto& updater = at<gsys::CharaLightUpdater>(k.a[0]);
            const auto& player = at<gsys::EnvPlayer>(at<uint64_t>(kData + 8));
            if (k.kind == 6) {
                if (updater.pValues) {
                    for (int n = 0; n < 3; n++)
                        if (const uint64_t p = at<uint64_t>(u(updater.pValues) + 0x10 + 8 * n)) put_vtable(p, &g_source);
                }
                updater.Apply(player);
            } else {
                updater.ApplyOverride(player);
            }
        }
        }
    };
    const auto within = [](const Case& k, uint32_t off) {
        const float want = wanted(off), got = at<float>(kData + off);
        if (std::isnan(want) || std::isnan(got)) return false;
        const auto near = [&](float units) { return std::fabs(got - want) <= units * 0x1p-24f; };
        if (k.kind < 5) {
            const uint64_t out = k.a[7] - kData;
            if (off < out || off >= out + 16) return false;
            if (k.kind == 4) return near(200);
            const bool isW = off == out + 12;
            if ((k.kind == 0 || k.kind == 2) && isW) {
                const float* c = reinterpret_cast<const float*>(&g_want[out]);
                const float brightness = std::fabs(0.3f * c[0] + 0.59f * c[1] + 0.11f * c[2]);
                const float dark = brightness > 0.0f ? 32 * g_largest * (g_largest + std::fabs(want)) / brightness : 0.0f;
                if (near((g_small ? 5750 : 250) * std::fabs(want) + dark)) return true;
            }
            const bool isLogVector = (k.kind == 1 && at<uint32_t>(kData + 24) == 4) || (k.kind == 3 && g_hasLog);
            if (isLogVector && near(5750 * std::fabs(want))) return true;
            return near(8 * g_largest);
        }
        if (k.kind != 7) return false;
        const uint32_t direction = static_cast<uint32_t>(k.a[0] - kData) + 0x50;
        const uint64_t light = at<uint64_t>(kData + 32);
        const uint32_t lightDirection = light ? static_cast<uint32_t>(light - kData) + 0x198 : off + 4;
        const bool isDirection = (off >= direction && off < direction + 12) || (off >= lightDirection && off < lightDirection + 12);
        return isDirection && near(4);
    };
    return run(argc, argv, call, within);
}
