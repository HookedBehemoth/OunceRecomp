// gsys::SetModelVariantFlag, BuildModelShapePassBits, BuildModelCascadeMask, SetModelUnitMaterialParam and
// SetModelUnitMaterialParamByName, PassUnit::GetMaterialViewFlag (libs/src/gsys/gsys_ModelUnit.cpp) against the engine's functions (emu.py): the
// material sets with their view caches, every material and view entry, the shapes' flags; the parameter stores, dirty
// masks and the unit's ring. All exact (the cascade tests' thresholds hold the engine's and libs' own arithmetic).
// Build and run: LIBS=1 hr/port/tests/run.sh model_pass_bits [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "gsys/gsys_ModelUnit.h"

namespace {
constexpr int kM = 5, kV = 4, kS = 6, kO = 3, kP = 4;
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }

struct HostUnit final : gsys::PassUnit {
    s32 materials = 0;
    s32 GetMaterialCount() const override { return materials; }
};

/// The state the functions change
struct State {
    gsys::PassMaterialSet sets[kO];
    uint8_t cacheFlags[kO][kV];
    gsys::MaterialSetEntry entries[kM];
    gsys::MaterialViewEntry views[kM * kV];
    uint16_t itemFlags[kS];
    void read() {
        std::memset(static_cast<void*>(this), 0, sizeof *this);
        for (int i = 0; i < kO; i++) {
            rd(reinterpret_cast<uint8_t*>(&sets[i]) + 0x18, 0x20);
            rd(cacheFlags[i], kV);
        }
        rd(entries, sizeof entries);
        rd(views, sizeof views);
        rd(itemFlags, sizeof itemFlags);
    }
};
/// The materials' parameter side
struct Params {
    uint8_t values[kM][256];
    uint32_t shared[kM];
    uint8_t flags[kM];
    uint16_t ring;
    void read() {
        for (int k = 0; k < kM; k++) rd(values[k], 256), rd(&shared[k], 4), rd(&flags[k], 1);
        rd(&ring, 2);
    }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, changed = 0;
    for (uint32_t c = 0; c < n; c++) {
        const uint8_t op = get<uint8_t>();
        const int32_t mats = get<int32_t>(), matCount = get<int32_t>(), shapes = get<int32_t>();
        const bool ptrs = get<uint8_t>(), over = get<uint8_t>();
        static State s, want;
        s.read();
        gsys::ModelInfo info;
        info.flags = get<uint32_t>();
        info.recordCount = get<uint32_t>();
        gsys::ModelInfoRecord records[kM + 1];
        for (auto& r : records) r.flags = get<uint16_t>();
        info.pRecords = records;
        gsys::ShadowQuality q;
        q.unk20 = get<uint8_t>(), q.flags = get<uint32_t>(), q.flags8a = get<uint8_t>();
        for (int k = 0; k < 4; k++) q.minExtent[k] = get<float>(), q.minRatio[k] = get<float>();
        float box[6], osp[4];
        rd(box, sizeof box), rd(osp, sizeof osp);
        HostUnit units[kO];
        gsys::PassShape items[kS];
        gsys::PassShape* itemPtrs[kS];
        gsys::ShapeRecord shapeRecords[kS];
        float spheres[kS][5];
        for (int i = 0; i < kS; i++) {
            const bool present = get<uint8_t>();
            const int8_t owner = get<int8_t>();
            items[i].record = get<uint16_t>(), items[i].material = get<uint16_t>();
            rd(spheres[i], 20);
            items[i].pUnit = owner >= 0 ? &units[owner] : nullptr;
            items[i].flags = s.itemFlags[i];
            shapeRecords[i].pWorldSphere = spheres[i];
            itemPtrs[i] = present ? &items[i] : nullptr;
        }
        static uint8_t caches[kO][kV][0x78];
        for (int i = 0; i < kO; i++) {
            for (int v = 0; v < kV; v++) caches[i][v][0x74] = s.cacheFlags[i][v];
            s.sets[i].pViewCaches = reinterpret_cast<gsys::ShapeViewCache*>(caches[i][0]);
            if (i == 0) s.sets[i].pMaterials = s.entries, s.sets[i].pViews = s.views;
        }
        // the materials
        gsys::Material materials[kM];
        const gsys::Material* matPtrs[kM];
        gsys::MaterialShading shading[kM];
        gsys::MaterialResource cache[kM];
        gsys::MaterialParamTable table[kM];
        const gsys::MaterialParamTable* tablePtr[kM];
        gsys::MaterialParamRecord recs[kM][kP];
        int32_t offsets[kM][kP];
        Params p, wantP;
        for (int k = 0; k < kM; k++) {
            cache[k].viewParam = get<int16_t>(), cache[k].flags160 = get<uint8_t>();
            for (auto& r : recs[k]) r.type = get<uint8_t>();
            for (auto& r : recs[k]) r.valueOffset = get<uint16_t>();
            rd(p.values[k], 256);
            rd(offsets[k], 16);
            rd(&p.shared[k], 4), rd(&p.flags[k], 1);
            table[k].pRecords = recs[k], table[k].count = kP;
            tablePtr[k] = &table[k];
            shading[k].ppTable = &tablePtr[k], shading[k].pBlockOffsets = offsets[k], shading[k].pParams = &cache[k];
            gsys::Material& m = materials[ptrs ? kM - 1 - k : k];
            m.pShading = &shading[k], m.pValues = p.values[k];
            m.dirty.pShared = &p.shared[k], m.dirty.flags = p.flags[k];
            matPtrs[k] = &m;
        }
        rd(&p.ring, 2);
        for (int i = 0; i < kO; i++) {
            units[i].pMaterialSet = &s.sets[i];
            units[i].pSphereOverride = over ? osp : nullptr;
            units[i].pInfo = &info;
            units[i].shapeCount = (uint16_t)shapes;
            units[i].pShapeRecords = shapeRecords;
            units[i].pMaterials = materials;
            units[i].ppMaterials = ptrs ? matPtrs : nullptr;
            units[i].ppShapes = itemPtrs;
            units[i].materials = matCount;
        }
        const int32_t a0 = get<int32_t>();
        const uint32_t a1 = get<uint32_t>(), a2 = get<uint32_t>();
        const int32_t a3 = get<int32_t>();
        int32_t index[kM];
        rd(index, sizeof index);
        const float value = get<float>();
        const uint32_t wantFlag = get<uint32_t>();
        uint32_t flag = 0;
        const State before = s;
        (void)mats;
        if (op == 0) gsys::SetModelVariantFlag(s.sets[0], a0, a1, a2, a3);
        else if (op <= 2) gsys::BuildModelShapePassBits(s.sets[0], units[0]);
        else if (op <= 4) gsys::BuildModelCascadeMask(q, units[0], box);
        else if (op == 6) flag = units[0].GetMaterialViewFlag(a0, a1, a3 & 3);
        else {
            gsys::ModelUnit mu;
            mu.ring = p.ring;
            mu.pMaterials = materials;
            mu.ppMaterials = ptrs ? const_cast<gsys::Material* const*>(matPtrs) : nullptr;
            if (a1 & 1) {
                for (int k = 0; k < kM; k++)
                    if (index[k] >= 0) recs[k][index[k]].pName = "param";
                gsys::SetModelUnitMaterialParamByName(mu, matCount, value, "param");
            } else {
                gsys::SetModelUnitMaterialParam(mu, value, a0, a3 & 3);
            }
            p.ring = mu.ring;
            for (int k = 0; k < kM; k++) p.flags[k] = matPtrs[k]->dirty.flags;
        }
        want.read();
        wantP.read();
        bool ok = flag == wantFlag;
        for (int i = 0; i < kO; i++) {
            ok &= std::memcmp(reinterpret_cast<uint8_t*>(&s.sets[i]) + 0x18, reinterpret_cast<uint8_t*>(&want.sets[i]) + 0x18, 0x20) == 0;
            for (int v = 0; v < kV; v++) ok &= caches[i][v][0x74] == want.cacheFlags[i][v];
        }
        ok &= std::memcmp(s.entries, want.entries, sizeof s.entries) == 0;
        ok &= std::memcmp(s.views, want.views, sizeof s.views) == 0;
        for (int i = 0; i < kS; i++) ok &= items[i].flags == want.itemFlags[i];
        for (int k = 0; k < kM; k++)
            ok &= !std::memcmp(p.values[k], wantP.values[k], 256) && p.shared[k] == wantP.shared[k] && p.flags[k] == wantP.flags[k];
        ok &= p.ring == wantP.ring;
        changed += std::memcmp(before.views, want.views, sizeof want.views) != 0;
        if (!ok && bad < 10) std::printf("case %u: op %u differs\n", c, op);
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    std::printf("view entries changed in %u\n", changed);
    return bad != 0;
}
