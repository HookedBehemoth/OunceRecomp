// gsys::UpdateModelComponent (libs/src/gsys/gsys_ModelComponent.cpp) against the engine's model_probe_point_update
// (emu.py): the component's words, the units' infos and every call with its arguments, in order. Exact, but for the
// probe's point (the engine fuses its products: 1e-3 for terms up to 2500). A light time table key that is missing
// has no hash to compare.
// Build and run: LIBS=1 hr/port/tests/run.sh model_component_update [seed]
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
    uint8_t kind;
    uint32_t v[4];
};
std::vector<Call> g_got;
void note(uint8_t kind, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0, uint32_t d = 0) { g_got.push_back({kind, {a, b, c, d}}); }
uint32_t fb(float x) { return std::bit_cast<uint32_t>(x); }

gsys::ModelList g_lists[3];
gsys::PassMaterialSet g_sets[6];
gsys::ModelUnit g_models[6];
uint8_t g_cast[6];
uint32_t g_reset;
bool g_fromModel, g_nodeCast;
float g_point[4];
int32_t g_slot;
gsys::ModelEnvRecord g_records[6];
struct HostUnit final : gsys::SetupUnit {
    int index = 0;
    gsys::SetupUnit* AsModelUnit() override { return g_cast[index] ? this : nullptr; }
} g_units[6];
uint32_t list_of(const gsys::ModelList& l) { return (uint32_t)(&l - g_lists); }
uint32_t unit_of(gsys::SetupUnit& u) { return (uint32_t)static_cast<HostUnit&>(u).index; }
alignas(gsys::PassUnit) uint8_t g_passes[6][sizeof(gsys::PassUnit)];   // (only their addresses are used)
uint32_t record_of(const gsys::ModelEnvRecord& r) { return (uint32_t)(&r - g_records); }
struct HostPoints final : gsys::ProbePointManager {
    s32 AllocPoint() override { return g_slot; }
    void SetPoint(s32 slot, const f32 p[3]) override { note(16, (uint32_t)slot, fb(p[0]), fb(p[1]), fb(p[2])); }
    void FreePoint(s32) override {}
    u64 GetViewParam() const override { return 0; }
};
const char kSwitch[] = "switch";
}  // namespace

namespace agl::utl {
const void* CastParameterObject(const void* p, const ParameterTypeId&) { return g_nodeCast ? p : nullptr; }
}
namespace gsys {
void ApplyLightTimeTable(ModelComponent&, const u32* pHash, ModelList& l) { note(1, list_of(l), pHash != nullptr, pHash ? *pHash : 0); }
void RegisterWaterVolumeModel(WaterVolumeObject&, ModelActor&, s32 mode) { note(2, (uint32_t)mode); }
void ApplyEnvRecord(const ModelEnvRecord& r, PassUnit& u, const u8*) { note(3, (uint32_t)((reinterpret_cast<uint8_t*>(&u) - g_passes[0]) / sizeof(gsys::PassUnit)), record_of(r)); }
void ApplyEnvRecord(const ModelEnvRecord& r, ModelList& l, const u8*) { note(4, list_of(l), record_of(r)); }
bool IsEnvBlockMaterialReset(const ModelEnvBlock&, const agl::utl::ParameterTypeId&) { return g_reset & 1; }
void SetModelVariantFlagAll(PassMaterialSet& s, u32 a, u32 b, s32 c) { note(5, (uint32_t)(&s - g_sets), a, b, (uint32_t)c); }
void SetModelListSwitch(ModelList& l, const char*, u8 v) { note(6, list_of(l), v); }
void WriteShapeUserParam(const ModelListUnit& u, s32 k, const u32 (&x)[4], const nn::g3d::ShapeMemberTable&) { note(7, unit_of(*u.pSetup), (uint32_t)k, x[0], x[1]), note(8, 0, 0, x[2], x[3]); }
bool IsProbePointFromModel() { return g_fromModel; }
void PrepareModelPoint(ModelList& l) { note(9, list_of(l)); }
void CalcModelPoint(const ModelList& l, f32 out[4]) { for (int i = 0; i < 4; i++) out[i] = g_point[i]; note(10, list_of(l)); }
void WriteModelListScale(ModelList& l, const nn::g3d::ShapeMemberTable&) { note(11, list_of(l), 0x228); }
void WriteModelListParams(ModelList& l, const f32 (&z)[3], f32 s, const nn::g3d::ShapeMemberTable&) { note(12, list_of(l), fb(s), fb(z[0]), fb(z[1])); }
void WriteModelListBounds(ModelList& l, const f32 (&b)[6], const f32 (&)[3], const nn::g3d::ShapeMemberTable&) { note(13, list_of(l), fb(b[0]), fb(b[5])); }
void SetModelUnitMaterialParamByName(ModelUnit& u, s32, f32 v, const char* p) { note(14, (uint32_t)(&u - g_models), fb(v), p == kSwitch ? 0x5357 : 0); }
// (SetupUnit's defaults, not reached)
SubmeshRun* AllocModelViewRunBuffer(SetupUnit&, void*) { std::abort(); }
ModelInstanceSet* CreateModelInstancing(SetupUnit&, const ModelInstancing&, SetupAllocContext*) { std::abort(); }
SetupShapeItem* CreateModelShapeItem(SetupUnit&, s32, void*) { std::abort(); }
void WriteModelLodTables(const ModelManager&, SetupUnit& u) { note(15, unit_of(u)); }
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, inexact = 0, total = 0;
    for (uint32_t c = 0; c < n; c++) {
        const bool hasModel = get<int8_t>(), hasMod = get<int8_t>(), hasRes = get<int8_t>(), hasEnv = get<int8_t>();
        const int children = get<int8_t>();
        const bool nullEntries = get<int8_t>(), hasList = get<int8_t>();
        get<int8_t>();
        const bool hasPoint = get<int8_t>();
        gsys::ModelComponent comp;
        comp.probeSlot = get<int32_t>(), comp.flags = get<uint32_t>(), comp.flags120 = get<uint32_t>();
        gsys::ActorModel am;
        am.probePointFromModel = get<uint8_t>(), g_fromModel = get<uint8_t>();
        gsys::ModelActor actor;
        rd(actor.translation, 12), rd(actor.rows, 36), rd(actor.boxMin, 12), rd(actor.boxMax, 12);
        float points[4];
        rd(points, 16), rd(g_point, 16);
        g_reset = get<uint32_t>(), g_slot = get<int32_t>(), rd(g_cast, 6);
        int32_t counts[3];
        rd(counts, 12);
        gsys::ModelListUnit units[3][2];
        gsys::ModelUnitParams params[6];
        gsys::ModelInfo infos[6];
        for (int u = 0; u < 6; u++) {
            const uint8_t info = get<uint8_t>();
            g_sets[u].passFlagsAny = get<uint16_t>();
            infos[u].flags = get<uint32_t>();
            infos[u].startCoefficient = infos[u].maxLevelScale = 0.0f, infos[u].envLodMode = 0;
            params[u].pInfo = info == 2 ? &infos[u] : nullptr;
            g_units[u].index = u, g_units[u].pMaterialSet = &g_sets[u], g_units[u].pParams = info ? &params[u] : nullptr;
            units[u / 2][u % 2] = {&g_units[u], &g_models[u], reinterpret_cast<gsys::PassUnit*>(g_passes[u])};
        }
        for (int l = 0; l < 3; l++) g_lists[l].count = counts[l], g_lists[l].pUnits = units[l], g_lists[l].pPoint = hasPoint ? points : nullptr;
        gsys::ModelList* const childLists[2] = {&g_lists[1], &g_lists[2]};
        gsys::ChildModelList child;
        child.count = children > 0 ? children : 0, child.ppLists = nullEntries ? nullptr : childLists;
        gsys::ModelEnvBlock block;
        block.record = get<int32_t>(), block.table = get<int32_t>();
        gsys::ModelEnvTable tables[2];
        tables[0].count = tables[1].count = get<uint32_t>();
        const bool recordNull = get<uint8_t>();
        gsys::ModelEnvRecord* recs[6];
        for (int i = 0; i < 6; i++) recs[i] = recordNull ? nullptr : &g_records[i];
        tables[0].ppRecords = recs, tables[1].ppRecords = recs + 3;
        gsys::EnvBlockParam nodes[3];
        agl::utl::ParameterNodeLink links[3];
        for (auto& x : nodes) x.ownLodMode = get<uint8_t>();
        for (auto& x : nodes) x.lodMode = get<int32_t>();
        const uint8_t link = get<uint8_t>();
        g_nodeCast = get<uint8_t>();
        for (int i = 0; i < 3; i++) {
            nodes[i].hasParent = !(link == 0 || i == 2), nodes[i].pParentLink = link == 1 ? nullptr : &links[i], nodes[i].linkGeneration = 3;
            links[i].pObject = link == 3 ? nullptr : &nodes[i < 2 ? i + 1 : 2], links[i].generation = link == 2 ? 4 : 3;
        }
        block.pParam = nodes;
        gsys::ModelControllerParams ctl;
        gsys::ControllerValues<float>::Slot fs[16];
        gsys::ControllerValues<u8>::Slot bs[16];
        gsys::ControllerValues<const char*>::Slot ss[16];
        auto slots = [](auto& v, auto& store) {
            const int32_t cap = get<int32_t>();
            const bool null = get<uint8_t>();
            rd(store, 8 * (size_t)cap);
            v.slotCount = (uint32_t)cap, v.pSlots = null ? nullptr : store;
        };
        slots(ctl.floats, fs), slots(ctl.bools, bs), slots(ctl.strings, ss);
        ctl.floats.count = get<int32_t>(), ctl.bools.count = get<int32_t>(), ctl.strings.count = get<int32_t>();
        const bool dataNull = get<uint8_t>();
        float fv[4];
        uint8_t bv[4], sv[4];
        rd(fv, 16), rd(bv, 4), rd(sv, 4);
        static const char* const kNames[] = {"Default", "a", "Interior_LightTable", "abcd", "Cave01"};
        const char* strs[4];
        for (int i = 0; i < 4; i++) strs[i] = kNames[sv[i]];
        ctl.floats.pValues = dataNull ? nullptr : fv, ctl.bools.pValues = dataNull ? nullptr : bv, ctl.strings.pValues = dataNull ? nullptr : strs;
        am.hasResource = hasRes, am.pController = &ctl, am.pList = hasMod && hasList ? &g_lists[0] : nullptr;
        am.pChildren = children >= 0 ? &child : nullptr, am.pEnv = hasEnv ? &block : nullptr;
        actor.pModel = hasModel ? &am : nullptr, comp.pActor = &actor;
        HostPoints manager;
        gsys::ModelManager mgr;
        gsys::ModelComponentEnv env;
        env.pManager = &mgr, env.pTables[0] = &tables[0], env.pTables[1] = &tables[1], env.pProbePoints = &manager, env.pSwitchParam = kSwitch;
        g_got.clear();
        gsys::UpdateModelComponent(comp, env);

        const char* what = "";
        bool ok = true;
        auto check = [&](bool b, const char* w) { if (!b && ok) ok = false, what = w; };
        check(comp.envRecord == get<int32_t>(), "envRecord");
        check(comp.envRecordSet == get<uint8_t>(), "envRecordSet");
        check(comp.probeSlot == get<int32_t>(), "probeSlot");
        check(comp.flags120 == get<uint32_t>(), "flags120");
        check(comp.flags == get<uint32_t>(), "flags");
        for (int u = 0; u < 6; u++) {
            check(fb(infos[u].startCoefficient) == get<uint32_t>(), "startCoefficient");
            check(fb(infos[u].maxLevelScale) == get<uint32_t>(), "maxLevelScale");
            check(infos[u].flags == get<uint32_t>(), "info flags");
            check(infos[u].envLodMode == get<int32_t>(), "envLodMode");
        }
        const uint32_t ncalls = get<uint32_t>();
        check(g_got.size() == ncalls, "call count");
        for (uint32_t i = 0; i < ncalls; i++) {
            const uint8_t kind = get<uint8_t>();
            uint32_t v[4];
            rd(v, 16);
            if (i >= g_got.size()) continue;
            total++;
            check(g_got[i].kind == kind, "call kind");
            for (int k = 0; k < 4; k++) {
                if (g_got[i].v[k] == v[k]) continue;
                const bool near = kind == 16 && k > 0 && std::fabs(std::bit_cast<float>(g_got[i].v[k]) - std::bit_cast<float>(v[k])) < 1e-3f;
                inexact += near;
                check(near, "call argument");
            }
        }
        if (!ok && bad++ < 10) std::printf("case %u: %s differs\n", c, what);
    }
    std::printf("%u cases, %u differ\nbitwise: %u point floats not equal; %u calls\n", n, bad, inexact, total);
    return bad != 0;
}
