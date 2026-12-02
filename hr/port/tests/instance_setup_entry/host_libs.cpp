// gsys::BeginModelInstanceSetup (with SyncMaterialStateOption and SetModelVariantFlag; libs/src/gsys/gsys_ModelSetup.cpp,
// gsys_ModelUnit.cpp) against model_instance_setup's entry 0x805134c0..0x80513984 (emu.py): every material's state,
// flags and passFlags, every view entry's flags, the set's flags and the SetModelActorInfo calls; then
// SyncMaterialStateOption alone (f_80519aa0, any bit). Build and run: LIBS=1 hr/port/tests/run.sh instance_setup_entry [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_ModelUnit.h"

using namespace gsys;

static int32_t g_mc, g_vc;
static uint32_t g_varmask, g_mfmask, g_info;

namespace gsys {
void SetModelActorInfo(PassUnit&) { g_info++; }
// (not called by the setup's entry)
u32 GetMaterialOptionBool(const MaterialResource*, const MaterialOptionName&) { std::abort(); }
void SetModelMaterialFade(PassUnit&, s32, u32, f32) { std::abort(); }
void AllocShapeItemViewLists(SetupShapeItem&, void*) { std::abort(); }
SetupShapeItem* CreateModelShapeItem(SetupUnit&, s32, void*) { std::abort(); }
void CreateModelInstancing(SetupUnit&, const void*, SetupAllocContext*) { std::abort(); }
u8* AllocModelViewRunBuffer(SetupUnit&, void*) { std::abort(); }
}  // namespace gsys

namespace {
/// The unit: its counts and the variant value the case's, the state option the default or the case's
struct HostUnit final : PassUnit {
    bool default_option = true;
    s32 GetMaterialCount() const override { return g_mc; }
    s32 GetViewCount() const override { return g_vc; }
    u32 GetMaterialViewFlag(s32 m, u32, s32 v) const override {
        return g_varmask >> (((uint32_t)m * (uint32_t)g_vc + (uint32_t)v) & 31);
    }
    u32 GetMaterialStateOption(s32 m, u32 n) const override {
        return default_option ? PassUnit::GetMaterialStateOption(m, n) : g_mfmask >> (((uint32_t)m * 3 + n) & 31);
    }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n = 0;
    if (std::fread(&n, 4, 1, f) != 1) return 2;
    constexpr int kM = 6, kV = 4;
    uint32_t bad = 0, changed = 0, bad2 = 0, sync_changed = 0;
    auto rd = [&](void* p, size_t sz) { if (std::fread(p, sz, 1, f) != 1) std::exit(2); };
    for (uint32_t c = 0; c < n; c++) {
        uint32_t hdr[5]; uint8_t b[4];
        rd(hdr, 20); rd(b, 4);
        g_mc = (int32_t)hdr[0]; g_vc = (int32_t)hdr[1]; g_varmask = hdr[2]; g_mfmask = hdr[3]; g_info = 0;
        MaterialSetEntry mats[kM]; ShadingParamCache cache[kM]; MaterialShading shad[kM]; Material vm[kM];
        const Material* ptrs[kM];
        for (int m = 0; m < kM; m++) {
            uint32_t w[3]; uint16_t pf; uint8_t o[5];
            rd(w, 12); rd(&pf, 2); rd(o, 5);
            mats[m] = {}; mats[m].state = w[0]; mats[m].flags = w[1]; mats[m].passBits = w[2]; mats[m].passFlags = pf;
            cache[m] = {}; cache[m].flags15d = o[0]; cache[m].flags160 = o[1]; cache[m].flags161 = o[2];
            cache[m].flags208 = o[3]; cache[m].flags209 = o[4];
            shad[m] = {}; shad[m].pParams = &cache[m];
            vm[m] = {}; vm[m].pShading = &shad[m];
            ptrs[m] = &vm[m];
        }
        MaterialViewEntry views[kM * kV];
        for (auto& v : views) { v = {}; rd(&v.flags, 4); }
        PassMaterialSet set;
        set.pMaterials = mats; set.pViews = views; set.materialCount = (uint16_t)hdr[4]; set.viewCount = (uint8_t)g_vc;
        set.flags = b[2];
        HostUnit unit;
        unit.pMaterialSet = &set;
        unit.default_option = b[0] != 0;
        if (b[1]) { unit.ppMaterials = ptrs; unit.pMaterials = nullptr; }
        else unit.pMaterials = vm;
        MaterialSetEntry orig[kM];
        std::memcpy(orig, mats, sizeof mats);
        BeginModelInstanceSetup(unit);
        bool ok = true;
        for (int m = 0; m < kM; m++) {
            uint32_t w[2]; uint16_t pf;
            rd(w, 8); rd(&pf, 2);
            ok &= mats[m].state == w[0] && mats[m].flags == w[1] && mats[m].passFlags == pf;
        }
        for (int i = 0; i < kM * kV; i++) { uint32_t w; rd(&w, 4); ok &= views[i].flags == w; }
        uint8_t rf; uint32_t info;
        rd(&rf, 1); rd(&info, 4);
        ok &= set.flags == rf && g_info == info;
        changed += rf != b[2];
        if (!ok && bad++ < 10) std::printf("case %u differs (mc %d vc %d set %u default %u ptrs %u)\n", c, g_mc, g_vc,
                                           hdr[4], b[0], b[1]);

        // f_80519aa0 alone
        uint32_t nopt; rd(&nopt, 4);
        std::memcpy(mats, orig, sizeof mats);
        set.flags = b[2];
        SyncMaterialStateOption(unit, nopt);
        bool ok2 = true;
        for (int m = 0; m < kM; m++) { uint32_t w[2]; rd(w, 8); ok2 &= mats[m].state == w[0] && mats[m].flags == w[1]; }
        rd(&rf, 1);
        ok2 &= set.flags == rf;
        sync_changed += rf != b[2];
        if (!ok2 && bad2++ < 10) std::printf("case %u f_80519aa0 differs (n %u default %u ptrs %u)\n", c, nopt, b[0], b[1]);
    }
    std::printf("%u cases, %u with the set marked, %u differ\n", n, changed, bad);
    std::printf("f_80519aa0 alone: %u with the set marked, %u differ\n", sync_changed, bad2);
    return bad + bad2 != 0;
}
