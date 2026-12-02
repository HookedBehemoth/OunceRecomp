// gsys::WindVector::Add and gsys::UpdateModelWind (libs/src/gsys/gsys_ModelComponent.cpp) against the wind parts of the
// engine's model_component_calc (emu.py): the vector after each element, the two cached values, and the material
// parameter calls in order. Floats within 1e-5 (the engine fuses its products). A value within 1e-5 of the engine's
// write limit (2^-23) may be written by one side only: those cases are counted apart.
// Build and run: LIBS=1 hr/port/tests/run.sh model_wind [seed]
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "gsys/gsys_ModelComponent.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
struct Call {
    uint32_t unit, param;
    float value;
};
std::vector<Call> g_got;
gsys::ModelUnit g_models[3];
const char kRatio[] = "r", kStrength[] = "s";
bool g_cast;
bool near(float a, float b) { return (std::isnan(a) && std::isnan(b)) || std::fabs(a - b) <= 1e-5f * (1.0f + std::fabs(b)); }
}  // namespace
namespace agl::utl {
const void* CastParameterObject(const void* p, const ParameterTypeId&) { return g_cast ? p : nullptr; }
}
namespace gsys {
void SetModelUnitMaterialParamByName(ModelUnit& u, s32, f32 v, const char* p) { g_got.push_back({(uint32_t)(&u - g_models), p == kStrength, v}); }
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, edge = 0, total = 0;
    for (uint32_t c = 0; c < n; c++) {
        const char* what = "";
        bool ok = true;
        auto check = [&](bool b, const char* w) { if (!b && ok) ok = false, what = w; };
        gsys::WindVector wind = gsys::WindVector::None();
        for (int k = get<int32_t>(); k > 0; k--) {
            gsys::WindElement e;
            rd(static_cast<void*>(e.winds), 24);
            e.current = get<int8_t>();
            wind.Add(e.GetWind());
            float want[3];
            rd(want, 12);
            check(near(wind.x, want[0]) && near(wind.y, want[1]) && near(wind.z, want[2]), "wind");
        }
        const bool active = get<uint8_t>();
        gsys::ChemicalParam nodes[3];
        agl::utl::ParameterNodeLink links[3];
        for (auto& x : nodes) x.ownGlobalWindAffectRatio = get<uint8_t>();
        for (auto& x : nodes) x.globalWindAffectRatio = get<float>();
        const uint8_t link = get<uint8_t>();
        g_cast = get<uint8_t>();
        for (int i = 0; i < 3; i++) {
            nodes[i].hasParent = !(link == 0 || i == 2), nodes[i].pParentLink = link == 1 ? nullptr : &links[i], nodes[i].linkGeneration = 3;
            links[i].pObject = link == 3 ? nullptr : &nodes[i < 2 ? i + 1 : 2], links[i].generation = link == 2 ? 4 : 3;
        }
        const float scale = get<float>();
        gsys::ModelWindInput in;
        in.ratioScale = get<uint8_t>() ? scale : 1.0f, in.noWind = get<uint8_t>();
        gsys::ModelList list;
        gsys::ModelListUnit units[3];
        for (int i = 0; i < 3; i++) units[i].pModel = &g_models[i];
        list.count = get<int32_t>(), list.pUnits = units;
        in.pList = active ? &list : nullptr, in.pParam = nodes, in.pRatioParam = kRatio, in.pStrengthParam = kStrength;
        gsys::ModelWindState state, before;
        rd(&state, 8);
        before = state;
        g_got.clear();
        gsys::UpdateModelWind(in, wind, state);
        gsys::ModelWindState want;
        rd(&want, 8);
        std::vector<Call> calls(get<uint32_t>());
        rd(calls.data(), 12 * calls.size());
        check(near(state.ratio, want.ratio) && near(state.strength, want.strength), "values");
        bool same = calls.size() == g_got.size();
        for (size_t i = 0; same && i < calls.size(); i++)
            same = calls[i].unit == g_got[i].unit && calls[i].param == g_got[i].param && near(g_got[i].value, calls[i].value);
        if (!same && (near(before.ratio, want.ratio) || near(before.strength, want.strength)) && calls.size() != g_got.size()) {
            edge++;
            continue;
        }
        check(same, "calls");
        total += (uint32_t)calls.size();
        if (!ok && bad++ < 10) std::printf("case %u: %s differs\n", c, what);
    }
    std::printf("%u cases, %u differ\nbitwise: %u calls; %u at the write limit\n", n, bad, total, edge);
    return bad != 0;
}
