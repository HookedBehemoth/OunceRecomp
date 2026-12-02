// gsys::SetModelMaterialFade, SetModelViewAlpha (libs/src/gsys/gsys_ModelFade.cpp) and SetUnitViewParamDefault
// (gsys_ModelUnit.cpp) against the engine's f_805203f0, f_80520520 and 0x80520880 (emu.py): the set, its materials and
// views, the unit's ring word, the parameters and their dirty bits, and the unit's calls. Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh model_fade [seed]
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_ModelUnit.h"

namespace {
constexpr int kM = 4, kV = 3;
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
struct Call { uint32_t m, v, value; };
struct HostPass final : gsys::PassUnit {
    gsys::ModelUnit* pModel = nullptr;
    bool isDefault = false;
    uint8_t answers[8];
    std::vector<Call> calls;
    bool SetViewParam(s32 m, s32 v, f32 value) override {
        if (isDefault) return gsys::SetUnitViewParamDefault(*pModel, m, v, value);
        calls.push_back({(uint32_t)m, (uint32_t)v, std::bit_cast<uint32_t>(value)});
        return answers[(m * 3 + v) % 8] & 1;
    }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad[3] = {}, count[3] = {};
    for (uint32_t c = 0; c < n; c++) {
        const uint8_t op = get<uint8_t>();
        gsys::PassMaterialSet set;
        gsys::ModelUnit unit;
        HostPass pass;
        set.materialCount = get<uint8_t>(), set.viewCount = get<uint8_t>(), pass.isDefault = get<uint8_t>();
        const int32_t m = get<int32_t>(), v = get<int32_t>();
        const float value = get<float>();
        const uint32_t fade = get<uint32_t>();
        unit.ring = get<uint16_t>(), set.flags = get<uint8_t>();
        const bool ptrs = get<uint8_t>();
        rd(pass.answers, 8);
        gsys::MaterialSetEntry entries[kM], wantEntries[kM];
        gsys::MaterialViewEntry views[kM * kV], wantViews[kM * kV];
        uint8_t caches[kV][0x78] = {};
        rd(entries, sizeof entries), rd(views, sizeof views);
        set.pMaterials = entries, set.pViews = views, set.pViewCaches = reinterpret_cast<gsys::ShapeViewCache*>(caches[0]);
        gsys::Material mats[kM];
        gsys::Material* matPtrs[kM];
        gsys::MaterialShading shading[kM];
        gsys::MaterialResource res[kM];
        gsys::MaterialParamTable tables[kM];
        const gsys::MaterialParamTable* tablePtrs[kM];
        gsys::MaterialParamRecord records[kM][34];
        int32_t offsets[kM][34];
        uint32_t dirty[kM][2] = {};
        alignas(4) float vals[kM][24];
        for (int k = 0; k < kM; k++) {
            gsys::Material& mat = mats[ptrs ? kM - 1 - k : k];
            matPtrs[k] = &mat;
            const int16_t param = get<int16_t>();
            const uint8_t type = get<uint8_t>();
            const uint16_t off = get<uint16_t>();
            const int32_t blk = get<int32_t>();
            mat.dirty.flags = get<uint8_t>();
            rd(vals[k], 96);
            if (param >= 0) records[k][param].valueOffset = off, records[k][param].type = type, offsets[k][param] = blk;
            res[k].viewParam = param, tables[k].pRecords = records[k], tablePtrs[k] = &tables[k];
            shading[k].ppTable = &tablePtrs[k], shading[k].pBlockOffsets = offsets[k], shading[k].pParams = &res[k];
            mat.pShading = &shading[k], mat.dirty.pShared = dirty[k], mat.pValues = reinterpret_cast<uint8_t*>(vals[k]);
        }
        unit.pMaterials = mats, unit.ppMaterials = ptrs ? matPtrs : nullptr;
        pass.pMaterialSet = &set, pass.pModel = &unit;
        uint8_t r = 0;
        if (op == 0) gsys::SetModelMaterialFade(pass, m, fade, value);
        else if (op == 1) gsys::SetModelViewAlpha(set, pass, value, m, v);
        else r = gsys::SetUnitViewParamDefault(unit, m, v, value);

        bool ok = r == get<uint8_t>();
        ok &= unit.ring == get<uint16_t>();
        ok &= set.flags == get<uint8_t>();
        rd(wantEntries, sizeof wantEntries), rd(wantViews, sizeof wantViews);
        ok &= !std::memcmp(entries, wantEntries, sizeof entries) && !std::memcmp(views, wantViews, sizeof views);
        for (int k = 0; k < kM; k++) {
            ok &= matPtrs[k]->dirty.flags == get<uint8_t>();
            uint32_t d[2], x[24];
            rd(d, 8), rd(x, 96);
            ok &= !std::memcmp(d, dirty[k], 8) && !std::memcmp(x, vals[k], 96);
        }
        std::vector<Call> calls(get<uint32_t>());
        rd(calls.data(), 12 * calls.size());
        ok &= calls.size() == pass.calls.size() && (calls.empty() || !std::memcmp(calls.data(), pass.calls.data(), 12 * calls.size()));
        count[op]++;
        if (!ok && bad[op]++ < 5) std::printf("case %u: op %u differs\n", c, op);
    }
    std::printf("the fade: %u cases, %u differ\nthe view parameter: %u cases, %u differ\nthe default: %u cases, %u differ\n", count[0], bad[0], count[1], bad[1], count[2], bad[2]);
    return bad[0] + bad[1] + bad[2] != 0;
}
