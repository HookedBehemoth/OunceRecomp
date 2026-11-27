// Compares hr/port/model/instance_setup_entry.cpp's instance_setup_entry (with model_material_state_option_sync and
// model/variant_flag.cpp) with the engine's 0x805134c0..0x80513984 results from emu.py: every material's state,
// flags and pass_flags, every view entry's flags, the set's flags and the model_unit_actor_info_flags calls; then
// model_material_state_option_sync alone (f_80519aa0, any n): the states, flags and the set's flags. Build
// (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -Ihr hr/port/tests/instance_setup_entry/host.cpp
//       hr/port/model/instance_setup_entry.cpp hr/port/model/variant_flag.cpp -o host
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/model/instance_setup_entry.h"

using namespace hr::port::model;

static int32_t g_mc, g_vc;
static uint32_t g_varmask, g_mfmask, g_info;

namespace hr::port::model {
bool instance_setup_skip_unit(PassUnit&) { return false; }
void model_unit_actor_info_flags(PassUnit&) { g_info++; }
int32_t pass_unit_material_count(PassUnit&) { return g_mc; }
int32_t pass_unit_view_count(PassUnit&) { return g_vc; }
uint32_t pass_unit_variant_value(PassUnit&, int32_t m, int32_t, int32_t v) {
    return g_varmask >> (((uint32_t)m * (uint32_t)g_vc + (uint32_t)v) & 31);
}
uint32_t call_unit_material_flag(uint64_t, PassUnit&, int32_t m, uint32_t n) {
    return g_mfmask >> (((uint32_t)m * 3 + n) & 31);
}
}  // namespace hr::port::model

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
        MaterialSetEntry mats[kM]; ShadingParamCache cache[kM]; ViewParamShading shad[kM]; ViewParamMaterial vm[kM];
        const ViewParamMaterial* ptrs[kM];
        for (int m = 0; m < kM; m++) {
            uint32_t w[3]; uint16_t pf; uint8_t o[5];
            rd(w, 12); rd(&pf, 2); rd(o, 5);
            mats[m] = {}; mats[m].state = w[0]; mats[m].flags = w[1]; mats[m].pass_bits = w[2]; mats[m].pass_flags = pf;
            cache[m] = {}; cache[m].flags_15d = o[0]; cache[m].flags_160 = o[1]; cache[m].flags_161 = o[2];
            cache[m].flags_208 = o[3]; cache[m].flags_209 = o[4];
            shad[m] = {}; shad[m].params = &cache[m];
            vm[m] = {}; vm[m].shading = &shad[m];
            ptrs[m] = &vm[m];
        }
        MaterialViewEntry views[kM * kV];
        for (auto& v : views) { v = {}; rd(&v.flags, 4); }
        PassMaterialSet set;
        set.materials = mats; set.views = views; set.material_count = (uint16_t)hdr[4]; set.view_count = (uint8_t)g_vc;
        set.flags = b[2];
        PassUnit unit;
        unit.material_set = &set;
        unit.material_flag_fn = b[0] ? kUnitMaterialFlagDefault : 0x500040;
        if (b[1]) { unit.material_pointers = ptrs; unit.materials = nullptr; }
        else unit.materials = vm;
        MaterialSetEntry orig[kM];
        std::memcpy(orig, mats, sizeof mats);
        instance_setup_entry(unit);
        bool ok = true;
        for (int m = 0; m < kM; m++) {
            uint32_t w[2]; uint16_t pf;
            rd(w, 8); rd(&pf, 2);
            ok &= mats[m].state == w[0] && mats[m].flags == w[1] && mats[m].pass_flags == pf;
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
        model_material_state_option_sync(unit, nopt);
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
