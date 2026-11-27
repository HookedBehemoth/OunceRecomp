// Compares hr/port/model/instance_setup_tail.cpp's model_instance_setup_finish (f_80513080) and
// instance_setup_scene_overrides with the engine's results from emu.py: the sets' +0x18, flags and view caches,
// unit+0x80, the items' +0x22 and the model_shape_pass_bits_build calls; the items' +0x54 and h[model+0x10]. Build
// (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -ffunction-sections -Wl,--gc-sections -Ihr
//       hr/port/tests/instance_setup_tail/host.cpp hr/port/model/instance_setup_tail.cpp -o host
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "port/model/instance_setup_tail.h"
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
    uint32_t bad_a = 0, bad_b = 0, marked = 0, cleared = 0, occl = 0;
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
    }
    std::printf("%u cases, %u far items, %u query flags cleared, %u occluder bits cleared; %u f_80513080 and %u override cases differ\n", n,
                marked, cleared, occl, bad_a, bad_b);
    return bad_a + bad_b != 0;
}
