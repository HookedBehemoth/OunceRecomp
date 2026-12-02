// libs/src/gsys/gsys_ModelList.cpp (with nn::g3d::WriteShapeUnitRow) against the engine's functions on a model's unit list
// (emu.py): every block byte, the dirty bits, the ring words, the material sets, the infos, the calls. Exact; the point
// within a relative 1e-4.
// Build and run: LIBS=1 hr/port/tests/run.sh model_lists [seed]
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_ModelComponent.h"

namespace {
constexpr int kU = 2, kN = 2, kSlots = 8, kM = 3, kV = 2;
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
struct Call { uint32_t kind, a, b; };
std::vector<Call> g_calls;
uint8_t g_blocks[kU * kN * kSlots][0x100], g_want[kU * kN * kSlots][0x100];
gsys::PassUnit* g_passes;
int32_t g_shapes, g_mats;
const char kSwitch[] = "switch";
template <class T> void poke(void* p, size_t offset, const T& v) { std::memcpy(static_cast<uint8_t*>(p) + offset, &v, sizeof v); }
struct HostSetup final : gsys::SetupUnit {
    bool isModelUnit = true;
    SetupUnit* AsModelUnit() override { return isModelUnit ? this : nullptr; }
    s32 GetShapeItemCount() const override { return g_shapes; }
};
}  // namespace
namespace nn::gfx::detail {
void* MapBufferHandle(void* h) { return g_blocks[(uintptr_t)h]; }
void FlushBufferHandle(void*, isize, usize) {}
void InvalidateBufferHandle(void*, isize, usize) {}
}
namespace gsys {
// (SetupUnit's defaults, not reached)
ModelInstanceSet* CreateModelInstancing(SetupUnit&, const ModelInstancing&, SetupAllocContext*) { std::abort(); }
SetupShapeItem* CreateModelShapeItem(SetupUnit&, s32, void*) { std::abort(); }
void FinishModelInstanceSetup(const u8* pSetup, PassUnit& unit) { g_calls.push_back({1, (uint32_t)(&unit - g_passes), (uint32_t)(uintptr_t)pSetup}); }
}

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad[8] = {}, count[8] = {}, inexact = 0;
    static nn::gfx::Buffer buffers[kU * kN * kSlots];
    for (int i = 0; i < kU * kN * kSlots; i++) buffers[i].SetHandle(reinterpret_cast<void*>((uintptr_t)i));
    for (uint32_t c = 0; c < n; c++) {
        g_calls.clear();
        const uint8_t op = get<uint8_t>(), units = get<uint8_t>();
        g_shapes = get<uint8_t>(), g_mats = get<uint8_t>();
        HostSetup setups[kU];
        for (auto& s : setups) s.isModelUnit = get<uint8_t>();
        float vals[9];
        rd(vals, sizeof vals);
        const int32_t idx = get<int32_t>();
        const uint32_t flag = get<uint32_t>();
        const uint8_t value = get<uint8_t>();
        const int32_t view = get<int32_t>();
        gsys::ModelEnvRecord record;
        record.kind = get<int32_t>(), record.unk824 = get<int32_t>();
        nn::g3d::ShapeMemberTable table;
        rd(table.offset, 64);
        std::memset(g_blocks, get<uint8_t>(), sizeof g_blocks);
        gsys::ModelUnit models[kU];
        gsys::PassUnit passes[kU];
        g_passes = passes;
        gsys::ModelInfo infos[kU];
        gsys::ModelInfoRecord records[kU][kM];
        gsys::PassMaterialSet sets[kU];
        gsys::MaterialSetEntry entries[kU][kM], wantEntries[kM];
        gsys::MaterialViewEntry viewEntries[kU][kM * kV], wantViews[kM * kV];
        nn::g3d::ShapeObj shapes[kU][kN];
        uint64_t dirty[kU][kN][2];
        float spheres[kU][4];
        gsys::ModelListUnit listUnits[kU];
        // one material with the switch parameter in each unit
        gsys::MaterialParamRecord param;
        param.pName = kSwitch;
        gsys::MaterialParamTable paramTable;
        paramTable.pRecords = &param, paramTable.count = 1;
        const gsys::MaterialParamTable* pParamTable = &paramTable;
        const int32_t blockOffset = -1;
        gsys::MaterialShading shading;
        shading.ppTable = &pParamTable, shading.pBlockOffsets = &blockOffset;
        gsys::Material materials[kU];
        constexpr float kUnset = 9.0f;
        float switches[kU] = {kUnset, kUnset};
        for (int u = 0; u < kU; u++) materials[u].pShading = &shading, materials[u].pValues = reinterpret_cast<u8*>(&switches[u]);
        for (int u = 0; u < kU; u++) {
            models[u].ring = get<uint16_t>(), models[u].viewMask = get<uint8_t>();
            rd(spheres[u], 16);
            infos[u].flags = get<uint32_t>(), infos[u].recordCount = get<uint8_t>(), infos[u].pRecords = records[u], infos[u].unk28 = 7;
            sets[u].flags = get<uint8_t>(), sets[u].materialCount = (uint16_t)g_mats, sets[u].viewCount = kV, sets[u].pMaterials = entries[u], sets[u].pViews = viewEntries[u];
            for (auto& r : records[u]) r.flags = get<uint16_t>();
            rd(entries[u], sizeof entries[u]), rd(viewEntries[u], sizeof viewEntries[u]);
            for (int k = 0; k < kN; k++) {
                std::memset(static_cast<void*>(&shapes[u][k]), 0, 0x70);
                poke(&shapes[u][k], 0xc, get<uint8_t>()), poke(&shapes[u][k], 0xd, get<uint8_t>()), poke(&shapes[u][k], 0xf, get<uint8_t>());
                poke(&shapes[u][k], 0x20, &buffers[kSlots * (kN * u + k)]);
                rd(dirty[u][k], 16);
            }
            models[u].pSphere = spheres[u], models[u].pShapeEntries = shapes[u], models[u].pShapeRecords = reinterpret_cast<gsys::ShapeCopyRecord*>(dirty[u]), models[u].materialCount = 1, models[u].pMaterials = &materials[u];
            passes[u].pInfo = &infos[u], passes[u].pMaterialSet = &sets[u];
            listUnits[u] = {&setups[u], &models[u], &passes[u]};
        }
        gsys::ModelList list;
        list.count = list.pointUnitCount = units, list.pUnits = list.pPointUnits = listUnits;
        float point[4] = {vals[0], vals[1], vals[2], vals[3]};
        uint32_t words[4];
        std::memcpy(words, vals, 16);
        const float a3[3] = {vals[0], vals[1], vals[2]}, b3[3] = {vals[6], vals[7], vals[8]};
        const float box[6] = {vals[0], vals[1], vals[2], vals[3], vals[4], vals[5]};
        std::memcpy(list.scale, a3, 12);
        uint16_t rings[kU];
        for (int u = 0; u < kU; u++) rings[u] = models[u].ring;
        switch (op) {
            case 0: gsys::WriteShapeUserParam(listUnits[0], idx, words, table); break;
            case 1: gsys::WriteModelListScale(list, table); break;
            case 2: gsys::WriteModelListParams(list, a3, vals[8], table); break;
            case 3: gsys::WriteModelListBounds(list, box, b3, table); break;
            case 4: gsys::ApplyEnvRecord(record, list, reinterpret_cast<const u8*>(0x1234)); break;
            case 5: gsys::SetModelVariantFlagAll(sets[0], flag, value, view); break;
            case 6: gsys::SetModelListSwitch(list, kSwitch, value); break;
            default: gsys::CalcModelPoint(list, point); break;
        }
        for (uint32_t u = 0; u < kU; u++) {
            // (the setter itself marks the unit's ring: kept out of the comparison)
            if (switches[u] != kUnset) g_calls.push_back({2, u, std::bit_cast<uint32_t>(switches[u])}), models[u].ring = rings[u];
        }
        float wantPoint[4];
        rd(wantPoint, 16);
        bool ok = true;
        if (op == 7) {
            float size = 1.0f;
            for (float x : wantPoint) size = std::fmax(size, std::fabs(x));
            for (int k = 0; k < 4; k++) ok &= std::fabs(point[k] - wantPoint[k]) <= 1e-4f * size, inexact += point[k] != wantPoint[k];
        }
        for (int u = 0; u < kU; u++) {
            ok &= models[u].ring == get<uint16_t>();
            ok &= infos[u].unk28 == get<int32_t>();
            ok &= infos[u].flags == get<uint32_t>();
            for (auto& r : records[u]) ok &= r.flags == get<uint16_t>();
            ok &= sets[u].flags == get<uint8_t>();
            rd(wantEntries, sizeof wantEntries), rd(wantViews, sizeof wantViews);
            ok &= !std::memcmp(wantEntries, entries[u], sizeof wantEntries) && !std::memcmp(wantViews, viewEntries[u], sizeof wantViews);
            for (int k = 0; k < kN; k++) {
                uint64_t d[2];
                rd(d, 16);
                ok &= !std::memcmp(d, dirty[u][k], 16);
            }
        }
        rd(g_want, sizeof g_want);
        ok &= !std::memcmp(g_want, g_blocks, sizeof g_want);
        std::vector<Call> calls(get<uint32_t>());
        rd(calls.data(), 12 * calls.size());
        ok &= calls.size() == g_calls.size() && (calls.empty() || !std::memcmp(calls.data(), g_calls.data(), 12 * calls.size()));
        count[op]++;
        if (!ok && bad[op]++ < 3) std::printf("case %u: op %u differs\n", c, op);
    }
    static const char* const kNames[8] = {"a user row", "the scale", "row 5", "the box", "the environment record", "the variant flag", "the switch", "the point"};
    uint32_t all = 0;
    for (int i = 0; i < 8; i++) std::printf("%s: %u cases, %u differ\n", kNames[i], count[i], bad[i]), all += bad[i];
    std::printf("bitwise: %u point components not equal\n", inexact);
    return all != 0;
}
