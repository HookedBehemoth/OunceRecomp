// The libs/ variant of host.cpp: compares gsys::FinishModelInstanceSetup (f_80513080) and gsys::SetupModelCascadeMasks
// (model_instance_setup's step 4) (libs/src/gsys/gsys_ModelSetup.cpp) with the engine's results from emu.py: the
// sets' +0x18, flags and view caches, the unit's link, the items' +0x22 and the pass bits builds; step 4's calls in
// order with their arguments, the set's flags, the materials' +4 / +0xe. The engine callees emu.py logs are defined
// here in the same forms: gsys::BuildModelShapePassBits (counted), BuildModelCascadeMask, SetModelMaterialFade,
// SetModelUnitMaterialParamByName, GetMaterialOptionBool (a bit per material resource); the unit's virtuals (the item
// and material counts, the ModelUnit cast) return the case's values. The scene overrides (the case's second part)
// stay on the port: hr does not run them; their bytes are read and not compared.
// Build and run: LIBS=1 hr/port/tests/run.sh instance_setup_tail [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "gsys/gsys_ModelUnit.h"

namespace {
int32_t g_count;
uint32_t g_pbb;
bool g_cast;
uint32_t g_far[8];
const gsys::MaterialResource* g_res[8];

struct Call { uint8_t kind; uint64_t q; uint32_t a, b, v; };
Call g_log[64];
uint32_t g_nlog, g_mcount_ret;
const gsys::PassUnit* g_unit4;
const float* g_box4;
bool g_args_ok;
void log_call(Call c) { if (g_nlog < 64) g_log[g_nlog] = c; g_nlog++; }
uint32_t fbits(float x) { uint32_t u; std::memcpy(&u, &x, 4); return u; }

struct HostUnit final : gsys::PassUnit {
    bool is_unit = false;   // (the setup's unit: its counts and cast are the case's)
    s32 GetShapeCount() const override { return g_count; }
    s32 GetMaterialCount() const override {
        g_args_ok &= this == g_unit4;
        return (s32)g_mcount_ret;
    }
    gsys::PassUnit* AsModelUnit() override { return g_cast ? this : nullptr; }
};
}  // namespace

namespace gsys {
// (PassUnit's other virtuals, SetModelVariantFlag and SetModelActorInfo: not called by the two functions)
f32 PassUnit::GetViewParam(s32, s32) const { std::abort(); }
u32 PassUnit::GetMaterialViewFlag(s32, u32, s32) const { std::abort(); }
u32 PassUnit::GetMaterialStateOption(s32, u32) const { std::abort(); }
void BuildModelShapePassBits(PassMaterialSet&, PassUnit&) { g_pbb++; }
u32 GetMaterialOptionBool(const MaterialResource* m, const MaterialOptionName& name) {
    if (std::strcmp(name.pText, "o_far_material") != 0 || name.length != 14) std::exit(3);
    for (int i = 0; i < 8; i++)
        if (g_res[i] == m) return g_far[i];
    std::exit(3);
}
void BuildModelCascadeMask(const ShadowQuality& q, PassUnit& unit, const f32 box[6]) {
    g_args_ok &= &unit == g_unit4 && box == g_box4;
    log_call({0, (uint64_t)(uintptr_t)&q, 0, 0, 0});
}
void SetModelMaterialFade(PassUnit& unit, s32 m, u32 flag, f32 v) {
    g_args_ok &= &unit == g_unit4;
    log_call({1, 0, (uint32_t)m, flag, fbits(v)});
}
void SetModelUnitMaterialParamByName(ModelUnit&, s32, f32 v, const char* name) {
    g_args_ok &= std::strcmp(name, "p_shadow_alpha") == 0;
    log_call({2, 0, 0, 0, fbits(v)});
}
}  // namespace gsys

static FILE* f;
static void rd(void* p, size_t sz) { if (sz && std::fread(p, sz, 1, f) != 1) std::exit(2); }
static void skip_string() {
    uint16_t n; rd(&n, 2);
    std::string s(n, '\0'); rd(s.data(), n);
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n = 0;
    rd(&n, 4);
    constexpr int kI = 8, kO = 3, kV = 4;
    uint32_t bad_a = 0, bad_c = 0, marked = 0, calls4 = 0, marks4 = 0;
    for (uint32_t c = 0; c < n; c++) {
        // ---- f_80513080
        int32_t count; uint8_t cast; uint32_t info_flags; uint64_t setup;
        rd(&count, 4); rd(&cast, 1); rd(&info_flags, 4); rd(&setup, 8);
        HostUnit units[kO];
        gsys::PassMaterialSet sets[kO];
        uint8_t caches[kO][0x78 * kV];
        gsys::ModelInfo info;
        info.flags = info_flags;
        for (int k = 0; k < kO; k++) {
            uint8_t has, flags, vc; uint32_t summary, u18; uint16_t pfa;
            rd(&has, 1); rd(&flags, 1); rd(&summary, 4); rd(&pfa, 2); rd(&vc, 1); rd(&u18, 4); rd(caches[k], sizeof caches[k]);
            sets[k] = {};
            sets[k].pViewCaches = reinterpret_cast<gsys::ShapeViewCache*>(caches[k]), sets[k].queuesUsed = u18, sets[k].viewCount = vc;
            sets[k].flags = flags, sets[k].summary = summary, sets[k].passFlagsAny = pfa;
            units[k].pMaterialSet = has ? &sets[k] : nullptr;
        }
        HostUnit& unit = units[0];
        unit.pInfo = &info;
        unit.pSetupLink = reinterpret_cast<const void*>(0x1234);
        gsys::PassShape items[kI];
        gsys::PassShape* arr[kI];
        static gsys::MaterialResource res[kI];
        for (int i = 0; i < kI; i++) {
            uint8_t present, b15b, fbit; int8_t owner; uint16_t u22;
            rd(&present, 1); rd(&owner, 1); rd(&u22, 2); rd(&b15b, 1); rd(&fbit, 1);
            items[i] = {};
            items[i].pUnit = owner >= 0 ? &units[owner] : nullptr;
            items[i].flags = u22;
            res[i] = {};
            res[i].unk15b = b15b;
            items[i].pMaterialResource = &res[i];
            g_res[i] = &res[i], g_far[i] = fbit;
            arr[i] = present ? &items[i] : nullptr;
        }
        unit.ppShapes = arr;
        g_count = count, g_pbb = 0, g_cast = cast != 0;
        gsys::FinishModelInstanceSetup(reinterpret_cast<const u8*>(setup), unit);
        bool ok = true;
        uint32_t pbb; uint64_t link;
        rd(&pbb, 4); rd(&link, 8);
        ok &= pbb == g_pbb && link == reinterpret_cast<uint64_t>(unit.pSetupLink);
        for (int k = 0; k < kO; k++) {
            uint32_t u18; uint8_t fl, cc[0x78 * kV];
            rd(&u18, 4); rd(&fl, 1); rd(cc, sizeof cc);
            ok &= sets[k].queuesUsed == u18 && sets[k].flags == fl && !std::memcmp(cc, caches[k], sizeof cc);
        }
        for (int i = 0; i < kI; i++) {
            uint16_t u22; rd(&u22, 2);
            ok &= items[i].flags == u22;
            marked += (items[i].flags & gsys::ShapeKindFar) != 0;
        }
        if (!ok && bad_a++ < 10) std::printf("case %u f_80513080 differs (count %d cast %u)\n", c, count, cast);

        // ---- the overrides (read, not compared)
        {
            uint32_t mh; int32_t ocount; uint16_t qflags; uint8_t mi, msrc;
            rd(&mh, 4); rd(&ocount, 4); rd(&qflags, 2); rd(&mi, 1); rd(&msrc, 1);
            skip_string();
            for (int i = 0; i < kI; i++) {
                uint32_t sh, pf; uint8_t si, ssrc;
                rd(&sh, 4); rd(&pf, 4); rd(&si, 1); rd(&ssrc, 1);
                skip_string();
            }
            uint16_t rq; rd(&rq, 2);
            for (int i = 0; i < kI; i++) { uint32_t pf; rd(&pf, 4); }
        }

        // ---- step 4
        {
            uint8_t e20, sflags; uint32_t qf; int32_t mcount; uint16_t nm; uint64_t quality;
            rd(&e20, 1); rd(&qf, 4); rd(&mcount, 4); rd(&nm, 2); rd(&sflags, 1); rd(&quality, 8);
            constexpr int kM = 6;
            gsys::MaterialSetEntry mats[kM];
            for (int k = 0; k < kM; k++) { mats[k] = {}; rd(&mats[k].passFlags, 2); rd(&mats[k].flags, 4); }
            gsys::PassMaterialSet set4{};
            set4.pMaterials = mats, set4.materialCount = nm, set4.flags = sflags;
            gsys::ModelInfo info4;
            info4.flags = qf;
            HostUnit u4;
            u4.pMaterialSet = &set4, u4.pInfo = &info4;
            gsys::ModelUnit mu{};
            float box[6] = {};
            g_unit4 = &u4, g_box4 = box;
            g_mcount_ret = (uint32_t)mcount, g_nlog = 0, g_args_ok = true;
            gsys::SetupModelCascadeMasks(u4, mu, ((e20 >> 1) & 1) != 0,
                                         *reinterpret_cast<const gsys::ShadowQuality*>((uintptr_t)quality), box);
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
                ok &= mats[k].flags == fl && mats[k].passFlags == pf;
            }
            calls4 += g_nlog, marks4 += set4.flags != sflags;
            if (!ok && bad_c++ < 10) std::printf("case %u step 4 differs (e20 %02x info %08x mcount %d n %u)\n", c, e20, qf, mcount, nm);
        }
    }
    std::printf("%u far items; step 4: %u calls logged, %u sets marked\n", marked, calls4, marks4);
    std::printf("%u cases, %u differ (f_80513080 %u, step 4 %u)\n", n, bad_a + bad_c, bad_a, bad_c);
    return bad_a + bad_c != 0;
}
