// Compares hr/port/model/instance_setup_tail.cpp's model_instance_setup_finish (f_80513080) and
// instance_setup_scene_overrides with the engine's results from emu.py: the sets' +0x18, flags and view caches,
// unit+0x80, the items' +0x22 and the model_shape_pass_bits_build calls; the items' +0x54 and h[model+0x10]; step 4
// (instance_setup_cascade_masks): its calls in order with their arguments, the set's flags, the materials' +4 / +0xe. Build
// (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -ffunction-sections -Wl,--gc-sections -Ihr
//       hr/port/tests/instance_setup_tail/host.cpp hr/port/model/instance_setup_tail.cpp -o host
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "port/model/cascade_mask.h"
#include "port/model/instance_setup_entry.h"
#include "port/model/instance_setup_tail.h"
#include "port/model/material_param_by_name.h"
#include "port/model/setup_hooks.h"
#include "port/model/shape_item_init.h"
#include "port/model/shape_pass_bits.h"

using namespace hr::port::model;

static int32_t g_count;
static uint32_t g_pbb;
static PassUnit* g_cast;
static uint32_t g_far[8];
static const MaterialResource* g_res[8];

namespace hr::port::model {
void model_shape_pass_bits_build(PassMaterialSet&, PassUnit&) { g_pbb++; }
uint32_t material_option_bool(const MaterialResource* m, const OptionName* name) {
    if (name != &kOptionFarMaterial) std::exit(3);
    for (int i = 0; i < 8; i++)
        if (g_res[i] == m) return g_far[i];
    std::exit(3);
}
PassUnit* pass_unit_model_cast(PassUnit&) { return g_cast; }
// step 4's callees: logged as (kind, a, b, c) like emu.py's
struct Call { uint8_t kind; uint64_t q; uint32_t a, b, v; };
static Call g_log[64];
static uint32_t g_nlog, g_mcount_ret;
static const PassUnit* g_unit4;
static const ShadowQuality* g_q4;
static const float* g_box4;
static uint64_t g_name4;
static bool g_args_ok;
static void log_call(Call c) { if (g_nlog < 64) g_log[g_nlog] = c; g_nlog++; }
static uint32_t fbits(float x) { uint32_t u; std::memcpy(&u, &x, 4); return u; }
void model_cascade_mask_build(const ShadowQuality& q, PassUnit& unit, const float box[6]) {
    g_args_ok &= &unit == g_unit4 && box == g_box4;
    log_call({0, (uint64_t)(uintptr_t)&q, 0, 0, 0});
}
void model_material_fade_set(PassUnit& unit, int32_t m, uint32_t flag, float v) {
    g_args_ok &= &unit == g_unit4;
    log_call({1, 0, (uint32_t)m, flag, fbits(v)});
}
void model_unit_material_param_set_by_name(ModelUnit&, float v, uint64_t name) {
    g_args_ok &= name == g_name4;
    log_call({2, 0, 0, 0, fbits(v)});
}
int32_t pass_unit_material_count(PassUnit& unit) { g_args_ok &= &unit == g_unit4; return (int32_t)g_mcount_ret; }
int32_t call_unit_shape_count(uint64_t, PassUnit&) { return g_count; }
int32_t model_shape_item_count(ModelUnitSetup&) { return g_count; }
}  // namespace hr::port::model

static FILE* f;
static void rd(void* p, size_t sz) { if (sz && std::fread(p, sz, 1, f) != 1) std::exit(2); }
static std::string rds() {
    uint16_t n; rd(&n, 2);
    std::string s(n, '\0'); rd(s.data(), n);
    return s;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n = 0;
    rd(&n, 4);
    constexpr int kI = 8, kO = 3, kV = 4;
    const OverrideName* names[4] = {&kTempleOfTimeInside, &kGerudoFortressRoom, &kGerudoSwitchShutter,
                                    &kShadowTempleRoom14};
    const OverrideName* shapes_t[5] = {&kGerudoShapes[0], &kGerudoShapes[1], &kShadowTempleShapes[0],
                                       &kShadowTempleShapes[1], &kShadowTempleShapes[2]};
    uint32_t bad_c = 0, calls4 = 0, marks4 = 0, bad_a = 0, bad_b = 0, marked = 0, cleared = 0, occl = 0;
    for (uint32_t c = 0; c < n; c++) {
        // ---- f_80513080
        int32_t count; uint8_t cast; uint32_t info_flags; uint64_t setup;
        rd(&count, 4); rd(&cast, 1); rd(&info_flags, 4); rd(&setup, 8);
        PassUnit units[kO]; PassMaterialSet sets[kO]; uint8_t caches[kO][0x78 * kV];
        UnitInfo info; info.flags = info_flags;
        for (int k = 0; k < kO; k++) {
            uint8_t has, flags, vc; uint32_t summary, u18; uint16_t pfa;
            rd(&has, 1); rd(&flags, 1); rd(&summary, 4); rd(&pfa, 2); rd(&vc, 1); rd(&u18, 4); rd(caches[k], sizeof caches[k]);
            sets[k] = {}; sets[k].view_caches = caches[k]; sets[k].unk_18 = u18; sets[k].view_count = vc;
            sets[k].flags = flags; sets[k].summary = summary; sets[k].pass_flags_any = pfa;
            units[k] = {}; units[k].material_set = has ? &sets[k] : nullptr;
        }
        PassUnit& unit = units[0];
        unit.info = &info; unit.setup_link = 0x1234; unit.shape_count_fn = 0x500010;
        PassShape items[kI]; PassShape* arr[kI]; uint8_t res[kI][0x200] = {};
        for (int i = 0; i < kI; i++) {
            uint8_t present, b15b, fbit; int8_t owner; uint16_t u22;
            rd(&present, 1); rd(&owner, 1); rd(&u22, 2); rd(&b15b, 1); rd(&fbit, 1);
            items[i] = {}; items[i].unit = owner >= 0 ? &units[owner] : nullptr; items[i].flags = u22;
            reinterpret_cast<MaterialResource*>(res[i])->unk_15b = b15b;
            items[i].material_resource = reinterpret_cast<const MaterialResource*>(res[i]);
            g_res[i] = items[i].material_resource; g_far[i] = fbit;
            arr[i] = present ? &items[i] : nullptr;
        }
        unit.shapes = arr;
        g_count = count; g_pbb = 0; g_cast = cast ? &unit : nullptr;
        model_instance_setup_finish(setup, unit);
        bool ok = true;
        uint32_t pbb; uint64_t link;
        rd(&pbb, 4); rd(&link, 8);
        ok &= pbb == g_pbb && link == unit.setup_link;
        for (int k = 0; k < kO; k++) {
            uint32_t u18; uint8_t fl, cc[0x78 * kV];
            rd(&u18, 4); rd(&fl, 1); rd(cc, sizeof cc);
            ok &= sets[k].unk_18 == u18 && sets[k].flags == fl && !std::memcmp(cc, caches[k], sizeof cc);
        }
        for (int i = 0; i < kI; i++) {
            uint16_t u22; rd(&u22, 2);
            ok &= items[i].flags == u22;
            marked += (items[i].flags & kItemFar) != 0;
        }
        if (!ok && bad_a++ < 10) std::printf("case %u f_80513080 differs (count %d cast %u)\n", c, count, cast);

        // ---- the overrides
        uint32_t mh; int32_t ocount; uint16_t qflags; uint8_t mi, msrc;
        rd(&mh, 4); rd(&ocount, 4); rd(&qflags, 2); rd(&mi, 1); rd(&msrc, 1);
        std::string mname = rds();
        ModelFileInfo finfo; finfo.name = msrc == 0 ? names[mi]->text : mname.c_str(); finfo.name_hash = mh;
        ModelFile file; file.info = &finfo;
        ModelUnitSetup model; model.model_file = &file; model.query_flags = qflags;
        std::string snames[kI]; ShapeResourceObject srs[kI]; ShapeFile fshp[kI]; UnitShapeEntry entries[kI];
        ShapeItemObject sitems[kI]; ShapeItemObject* sarr[kI]; uint32_t opf[kI];
        for (int i = 0; i < kI; i++) {
            uint32_t sh, pf; uint8_t si, ssrc;
            rd(&sh, 4); rd(&pf, 4); rd(&si, 1); rd(&ssrc, 1);
            snames[i] = rds();
            srs[i] = {}; srs[i].name = ssrc == 0 ? shapes_t[si]->text : snames[i].c_str(); srs[i].name_hash = sh;
            fshp[i] = {}; fshp[i].resource = &srs[i];
            entries[i] = {}; entries[i].shape = &fshp[i];
            sitems[i] = {}; sitems[i].path_flags = pf; opf[i] = pf; sarr[i] = &sitems[i];
        }
        model.shape_entries = entries; model.items = sarr;
        g_count = ocount;
        instance_setup_scene_overrides(model);
        ok = true;
        uint16_t rq; rd(&rq, 2);
        ok &= model.query_flags == rq;
        for (int i = 0; i < kI; i++) {
            uint32_t pf; rd(&pf, 4);
            ok &= sitems[i].path_flags == pf;
            occl += pf != opf[i];
        }
        cleared += rq != qflags;
        if (!ok && bad_b++ < 10) std::printf("case %u overrides differ (hash %08x count %d)\n", c, mh, ocount);

        // ---- step 4
        {
            uint8_t e20, sflags; uint32_t qf; int32_t mcount; uint16_t nm; uint64_t quality;
            rd(&e20, 1); rd(&qf, 4); rd(&mcount, 4); rd(&nm, 2); rd(&sflags, 1); rd(&quality, 8);
            constexpr int kM = 6;
            MaterialSetEntry mats[kM];
            for (int k = 0; k < kM; k++) { mats[k] = {}; rd(&mats[k].pass_flags, 2); rd(&mats[k].flags, 4); }
            PassMaterialSet set4{}; set4.materials = mats; set4.material_count = nm; set4.flags = sflags;
            UnitInfo info4; info4.flags = qf;
            PassUnit u4{}; u4.material_set = &set4; u4.info = &info4;
            alignas(8) uint8_t mu_storage[0x400] = {};
            ModelUnit& mu = *reinterpret_cast<ModelUnit*>(mu_storage);
            float box[6] = {};
            InstanceSetupTailInputs in;
            in.cascade_masks = (e20 >> 1) & 1;
            in.quality = reinterpret_cast<const ShadowQuality*>((uintptr_t)quality);
            in.box = box;
            in.shadow_alpha_name = 0x5f776f646168735full;
            g_unit4 = &u4; g_q4 = in.quality; g_box4 = box; g_name4 = in.shadow_alpha_name;
            g_mcount_ret = (uint32_t)mcount; g_nlog = 0; g_args_ok = true;
            instance_setup_cascade_masks(u4, mu, in);
            ok = g_args_ok;
            uint32_t nlog; rd(&nlog, 4);
            ok &= nlog == g_nlog;
            for (uint32_t i = 0; i < nlog; i++) {
                uint8_t kind; uint64_t q; uint32_t a, b, v;
                rd(&kind, 1); rd(&q, 8); rd(&a, 4); rd(&b, 4); rd(&v, 4);
                if (i < g_nlog && i < 64) ok &= g_log[i].kind == kind && g_log[i].q == q && g_log[i].a == a && g_log[i].b == b && g_log[i].v == v;
            }
            uint8_t rf; rd(&rf, 1);
            ok &= set4.flags == rf;
            for (int k = 0; k < kM; k++) {
                uint32_t fl; uint16_t pf; rd(&fl, 4); rd(&pf, 2);
                ok &= mats[k].flags == fl && mats[k].pass_flags == pf;
            }
            calls4 += g_nlog; marks4 += set4.flags != sflags;
            if (!ok && bad_c++ < 10) std::printf("case %u step 4 differs (e20 %02x info %08x mcount %d n %u)\n", c, e20, qf, mcount, nm);
        }
    }
    std::printf("%u cases, %u far items, %u query flags cleared, %u occluder bits cleared; %u f_80513080 and %u override cases differ\n", n,
                marked, cleared, occl, bad_a, bad_b);
    std::printf("step 4: %u calls logged, %u sets marked; %u cases differ\n", calls4, marks4, bad_c);
    return bad_a + bad_b + bad_c != 0;
}
