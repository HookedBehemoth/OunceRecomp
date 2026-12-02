// The libs/ test of gsys::SubmitModelShadowLists (libs/src/gsys/gsys_LocalShadowCasters.cpp: the light pass list, the
// casters' lists A and B, the scene's shape and material lists) against emu.py's runs of model_mgr_shadow_lists_submit
// 0x8051a9a0: the result, the managers' counters, their casters' models and casters' lights, the lights' flags, every
// queue's records and every pool record, the scene lists, and the calls (the sign update, the occluder test with the
// light's box), exactly. Set apart: a case where a light's plane distance changes side between plain float math and
// the engine's fused multiply-adds (libs keeps plain float math).
// Build and run: LIBS=1 hr/port/tests/run.sh model_shadow_lists [seed]
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <vector>

#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_ShapeCull.h"
#include "port/tests/libs_compare.h"

namespace {

FILE* g_f;
template <class T> T rd() {
    T v{};
    if (std::fread(&v, sizeof v, 1, g_f) != 1) { std::puts("short read"); std::exit(2); }
    return v;
}

constexpr int kMaxRecs = 64, kMaxSlots = 8, kMaxLists = 4;

struct Item final : gsys::ShapeListItem {};

std::vector<uint64_t> g_calls;   // {kind, args...} flattened as len, values
const gsys::CasterModel* g_model;
void* g_signSource;
float g_signAnswer;
const gsys::Occluder* g_occluder;
uint32_t g_occAnswers[4];
uint32_t g_occCalls;

struct Shadow {
    gsys::LocalShadowManager m;
    gsys::LocalShadowLightSlot slots[kMaxSlots];
    gsys::LocalShadowLight lights[kMaxSlots];
    gsys::LocalShadowCullCamera camera;
    gsys::LightPassListEntry list[kMaxLists];
    gsys::RenderQueue queues[kMaxLists + 1];
    gsys::ShapeListRecord* entries[kMaxLists + 1][256];
    gsys::RecordPool pool;
    gsys::ShapeListRecord records[kMaxRecs];
    const gsys::CasterModel* models[8];
    gsys::LocalShadowLightSlot* casterLights[8];
};
struct SceneList {
    gsys::RecordPool pool;
    gsys::ShapeListRecord records[kMaxRecs];
    gsys::RenderQueue queue;
    gsys::ShapeListRecord* entries[256];
};
gsys::ShapeListRecord g_dummies[4];   // the queues' entries from before the call

}  // namespace

namespace gsys {
// (the shape items' virtuals the lists do not call: gsys_ShapeCull.cpp's, not linked)
s32 CalcShapeItemPartCount(const ShapeListItem&, s32) { std::abort(); }
void GetShapeItemEntrySphere(const ShapeListItem&, f32*) { std::abort(); }
u32 TestShapeItemLod(const ShapeListItem&, ShapeViewLocals&) { std::abort(); }
u32 GetShapeItemSlotPassWord(const ShapeListItem&, s32) { std::abort(); }
void UpdateModelShadowSign(void* pSignSource, CasterModel& model) {
    g_calls.insert(g_calls.end(), {3, 1, pSignSource == g_signSource, &model == g_model});
    model.pShadowParams->signValue = g_signAnswer;
}
u32 TestOccluderBox(const Occluder& occluder, const sead::BoundBox3f& box) {
    g_calls.insert(g_calls.end(), {8, 2, &occluder == g_occluder, std::bit_cast<uint32_t>(box.min.x), std::bit_cast<uint32_t>(box.min.y),
                                   std::bit_cast<uint32_t>(box.min.z), std::bit_cast<uint32_t>(box.max.x),
                                   std::bit_cast<uint32_t>(box.max.y), std::bit_cast<uint32_t>(box.max.z)});
    return g_occAnswers[g_occCalls++ % 4];
}
}  // namespace gsys

namespace {

/// Whether one of the light's plane distances is past 0 by one evaluation and not the other (plain against fused)
bool PlaneKnifeEdge(const gsys::LocalShadowCullCamera& cam, const sead::BoundBox3f& box) {
    const nn::util::Float4* planes[6] = {&cam.sidePlanes[0], &cam.sidePlanes[1], &cam.sidePlanes[2], &cam.sidePlanes[3],
                                         &cam.extraPlanes[0], &cam.extraPlanes[1]};
    for (const nn::util::Float4* p : planes) {
        const float x = p->x < 0.0f ? box.max.x : box.min.x, y = p->y < 0.0f ? box.max.y : box.min.y,
                    z = p->z < 0.0f ? box.max.z : box.min.z;
        const float plain = p->w + (p->x * x + y * p->y + z * p->z);
        const float fused = p->w + std::fma(z, p->z, std::fma(y, p->y, p->x * x));
        if ((plain > 0.0f) != (fused > 0.0f)) return true;
    }
    return false;
}

int32_t EntryId(const gsys::ShapeListRecord* p, const gsys::ShapeListRecord* recs) {
    for (int k = 0; k < 4; k++) if (p == &g_dummies[k]) return -1000 - k;
    if (p >= recs && p < recs + kMaxRecs) return int32_t(p - recs);
    return -2;
}

}  // namespace

int main(int, char** argv) {
    g_f = std::fopen(argv[1], "rb");
    if (!g_f) return 2;
    const uint32_t n = rd<uint32_t>();
    uint32_t bad = 0, apart = 0, lightRecords = 0, casterRecords = 0, withResult = 0, occluderCases = 0;
    static Shadow sh[2];
    static SceneList sl[2];
    for (uint32_t c = 0; c < n; c++) {
        // ---- the model ----
        const uint32_t nshape = rd<uint32_t>();
        std::vector<uint16_t> ids(nshape);
        for (uint16_t& v : ids) v = rd<uint16_t>();
        const uint32_t nitem = rd<uint32_t>();
        std::deque<Item> items(nitem);
        std::vector<uint8_t> other(nitem);
        for (uint32_t i = 0; i < nitem; i++) {
            items[i].materialIndex = rd<uint16_t>();
            items[i].flags = rd<uint16_t>();
            other[i] = rd<uint8_t>();
        }
        std::vector<gsys::MaterialSetEntry> mats(rd<uint32_t>());
        for (gsys::MaterialSetEntry& m : mats) m.passFlags = rd<uint16_t>(), m.stateClass = rd<uint8_t>();
        std::vector<gsys::MaterialSetEntry> mats2(rd<uint32_t>());
        for (gsys::MaterialSetEntry& m : mats2) m.passFlags = rd<uint16_t>(), m.stateClass = rd<uint8_t>();
        gsys::PassMaterialSet own{}, own2{};
        own.pMaterials = mats.data(), own2.pMaterials = mats2.data();
        gsys::ShapeListItemModel itemModel{}, itemModel2{};
        itemModel.pMaterialSet = &own, itemModel2.pMaterialSet = &own2;
        std::vector<gsys::ShapeListItem*> byId(nitem);
        for (uint32_t i = 0; i < nitem; i++) items[i].pModel = other[i] ? &itemModel2 : &itemModel, byId[i] = &items[i];
        gsys::ShapeListModel shapes;
        shapes.shapeCount = uint16_t(nshape);
        shapes.pShapeIndices = ids.data();
        shapes.ppShapes = byId.data();
        gsys::ModelShadowParams params;
        gsys::CasterModel model;
        model.pShapes = &shapes;
        model.pMaterials = mats.data();
        model.passFlagsAny = rd<uint16_t>();
        model.lod = rd<uint8_t>();
        params.lightIndex = rd<int32_t>();
        params.signValue = rd<float>();
        params.shapeListSubIndex = rd<uint32_t>();
        params.flags = rd<uint32_t>();
        params.castersB = rd<uint32_t>();
        model.pShadowParams = &params;
        g_signAnswer = rd<float>();
        g_model = &model;
        // ---- the scene ----
        uint8_t has[5];
        for (uint8_t& h : has) h = rd<uint8_t>();
        static uint8_t signSource, occluder;
        g_signSource = &signSource;
        g_occluder = reinterpret_cast<const gsys::Occluder*>(&occluder);
        static gsys::SceneShapeList shapeList;
        static gsys::SceneMaterialList materialList;
        gsys::ShadowListsScene scene;
        scene.pSignSource = has[0] ? g_signSource : nullptr;
        scene.pLocalShadow = has[1] ? &sh[0].m : nullptr;
        scene.pSecondLocalShadow = has[2] ? &sh[1].m : nullptr;
        scene.pShapeList = has[3] ? &shapeList : nullptr;
        scene.pMaterialList = has[4] ? &materialList : nullptr;
        bool knife = false;
        uint32_t nslots[2], nlists[2];
        int32_t before[2][kMaxLists + 1] = {};
        for (int mi = 0; mi < 2; mi++) {
            Shadow& s = sh[mi];
            s = Shadow{};
            gsys::LocalShadowManager& m = s.m;
            nslots[mi] = rd<uint32_t>();
            if (nslots[mi] > kMaxSlots) return 2;
            m.slotCount = nslots[mi];
            m.pSlots = s.slots;
            struct LightIn { uint8_t has; uint32_t flags; float box[6]; float intensity, fade; };
            std::vector<LightIn> lin(nslots[mi]);
            for (uint32_t k = 0; k < nslots[mi]; k++) {
                LightIn& l = lin[k];
                l.has = rd<uint8_t>(), l.flags = rd<uint32_t>();
                for (float& v : l.box) v = rd<float>();
                l.intensity = rd<float>(), l.fade = rd<float>();
                s.slots[k].pLight = l.has ? &s.lights[k] : nullptr;
                gsys::LocalShadowLight& L = s.lights[k];
                L.flags = l.flags;
                L.boxWorld.min = {l.box[0], l.box[1], l.box[2]};
                L.boxWorld.max = {l.box[3], l.box[4], l.box[5]};
                L.intensity = l.intensity, L.distanceFade = l.fade;
            }
            float cbox[6], planes[24];
            for (float& v : cbox) v = rd<float>();
            for (float& v : planes) v = rd<float>();
            s.camera.box.min = {cbox[0], cbox[1], cbox[2]};
            s.camera.box.max = {cbox[3], cbox[4], cbox[5]};
            for (int p = 0; p < 4; p++) s.camera.sidePlanes[p] = {planes[4 * p], planes[4 * p + 1], planes[4 * p + 2], planes[4 * p + 3]};
            for (int p = 0; p < 2; p++)
                s.camera.extraPlanes[p] = {planes[16 + 4 * p], planes[17 + 4 * p], planes[18 + 4 * p], planes[19 + 4 * p]};
            for (uint32_t k = 0; k < nslots[mi]; k++) knife |= lin[k].has && PlaneKnifeEdge(s.camera, s.lights[k].boxWorld);
            m.pCullCamera = &s.camera;
            m.pOccluder = g_occluder;
            m.lightsPerListIndex = rd<int32_t>();
            nlists[mi] = rd<uint32_t>();
            if (nlists[mi] > kMaxLists) return 2;
            m.passListCount = nlists[mi];
            m.pPassList = s.list;
            for (uint32_t q = 0; q <= nlists[mi]; q++) {
                const uint32_t c0 = rd<uint32_t>();
                s.queues[q].ppRecords = s.entries[q];
                s.queues[q].recordCount = int32_t(c0);
                before[mi][q] = int32_t(c0);
                for (uint32_t k = 0; k < c0; k++) s.entries[q][k] = &g_dummies[k];
                if (q < nlists[mi]) s.list[q].pQueue = &s.queues[q];
                else m.pCasterQueue = &s.queues[q];
            }
            s.pool.capacity = rd<uint32_t>();
            s.pool.pRecords = s.records;
            m.pRecordPool = &s.pool;
            m.recordsTaken = int32_t(rd<uint32_t>());
            m.casterModelCount = rd<int32_t>(), m.casterModelCapacity = rd<int32_t>();
            m.casterLightCount = rd<int32_t>(), m.casterLightCapacity = rd<int32_t>();
            m.ppCasterModels = s.models;
            m.ppCasterLights = s.casterLights;
            m.flags = rd<uint32_t>();
            m.modeA = rd<uint8_t>(), m.modeB = rd<uint8_t>(), m.modeC = rd<uint8_t>(), m.modeD = rd<uint8_t>();
        }
        for (int li = 0; li < 2; li++) {
            SceneList& L = sl[li];
            L = SceneList{};
            L.pool.capacity = rd<uint32_t>();
            L.pool.pRecords = L.records;
            const uint32_t counter = rd<uint32_t>(), c0 = rd<uint32_t>();
            L.queue.ppRecords = L.entries;
            L.queue.recordCount = int32_t(c0);
            for (uint32_t k = 0; k < c0; k++) L.entries[k] = &g_dummies[k];
            if (li == 0) shapeList.recordsTaken = counter, shapeList.pRecordPool = &L.pool, shapeList.pQueue = &L.queue;
            else materialList.recordsTaken = counter, materialList.pRecordPool = &L.pool, materialList.pQueue = &L.queue;
        }
        for (uint32_t& a : g_occAnswers) a = rd<uint32_t>();

        // ---- the engine's state after ----
        std::vector<uint64_t> want;
        auto take = [&](int words) { for (int k = 0; k < words; k++) want.push_back(rd<uint32_t>()); };
        auto takeQueue = [&]() {
            const int32_t cnt = rd<int32_t>();
            want.push_back(uint32_t(cnt));
            for (int32_t k = 0; k < std::min(cnt, 200); k++) want.push_back(uint32_t(rd<int32_t>()));
        };
        auto takeRecords = [&]() {
            for (int k = 0; k < kMaxRecs; k++) {
                const uint64_t key = rd<uint64_t>();
                want.push_back(key);
                want.push_back(rd<uint32_t>());
                want.push_back(rd<uint16_t>());
                want.push_back(rd<uint16_t>());
                want.push_back(uint32_t(rd<int32_t>()));
            }
        };
        take(2);   // result, the sign value
        for (int mi = 0; mi < 2; mi++) {
            take(3 + 8 + 8);
            take(int(nslots[mi]));
            for (uint32_t q = 0; q <= nlists[mi]; q++) takeQueue();
            takeRecords();
        }
        for (int li = 0; li < 2; li++) take(1), takeQueue(), takeRecords();
        std::vector<uint64_t> wantCalls;
        const uint32_t ncalls = rd<uint32_t>();
        for (uint32_t k = 0; k < ncalls; k++) {
            const uint32_t len = rd<uint32_t>();
            wantCalls.push_back(len);
            for (uint32_t j = 0; j < len; j++) wantCalls.push_back(rd<uint32_t>());
        }

        // ---- libs ----
        g_calls.clear(), g_occCalls = 0;
        const uint32_t result = gsys::SubmitModelShadowLists(model, scene);
        std::vector<uint64_t> got;
        auto item = [&](const gsys::ShapeListItem* p) -> int32_t {
            if (!p) return -1;
            for (uint32_t i = 0; i < nitem; i++) if (p == &items[i]) return int32_t(i);
            return -2;
        };
        auto putQueue = [&](const gsys::RenderQueue& q, const gsys::ShapeListRecord* recs) {
            got.push_back(uint32_t(q.recordCount));
            for (int32_t k = 0; k < std::min(q.recordCount, 200); k++) got.push_back(uint32_t(EntryId(q.ppRecords[k], recs)));
        };
        auto putRecords = [&](const gsys::ShapeListRecord* recs) {
            for (int k = 0; k < kMaxRecs; k++) {
                const gsys::ShapeListRecord& r = recs[k];
                got.push_back(r.sortKey), got.push_back(r.mask), got.push_back(r.subIndex), got.push_back(r.state);
                got.push_back(uint32_t(item(r.pItem)));
            }
        };
        got.push_back(result);
        got.push_back(std::bit_cast<uint32_t>(params.signValue));
        for (int mi = 0; mi < 2; mi++) {
            const Shadow& s = sh[mi];
            got.push_back(uint32_t(s.m.recordsTaken)), got.push_back(uint32_t(s.m.casterModelCount)), got.push_back(uint32_t(s.m.casterLightCount));
            for (int k = 0; k < 8; k++) got.push_back(s.models[k] == &model ? 0u : s.models[k] ? uint32_t(-2) : uint32_t(-1));
            for (int k = 0; k < 8; k++) got.push_back(s.casterLights[k] ? uint32_t(s.casterLights[k] - s.slots) : uint32_t(-1));
            for (uint32_t k = 0; k < nslots[mi]; k++) got.push_back(s.lights[k].flags);
            for (uint32_t q = 0; q <= nlists[mi]; q++) putQueue(s.queues[q], s.records);
            putRecords(s.records);
            for (uint32_t q = 0; q < nlists[mi]; q++) lightRecords += s.queues[q].recordCount > before[mi][q];
            casterRecords += s.queues[nlists[mi]].recordCount > before[mi][nlists[mi]];
        }
        for (int li = 0; li < 2; li++) {
            got.push_back(li == 0 ? shapeList.recordsTaken : materialList.recordsTaken);
            putQueue(sl[li].queue, sl[li].records);
            putRecords(sl[li].records);
        }
        withResult += result != 0;
        occluderCases += g_occCalls != 0;
        const bool ok = got == want && g_calls == wantCalls;
        if (!ok && knife) { apart++; continue; }
        if (!ok && bad++ < 4) {
            std::printf("case %u differs (calls %s)\n", c, g_calls == wantCalls ? "equal" : "differ");
            if (std::getenv("MSL_DEBUG"))
                std::printf("  any %x shapes %u has %d%d%d%d%d light %d flags %x castersB %x sign %g m0 flags %x modes %d%d%d%d m1 flags %x modes %d%d%d%d\n",
                            model.passFlagsAny, nshape, has[0], has[1], has[2], has[3], has[4], params.lightIndex, params.flags,
                            params.castersB, params.signValue, sh[0].m.flags, sh[0].m.modeA, sh[0].m.modeB, sh[0].m.modeC,
                            sh[0].m.modeD, sh[1].m.flags, sh[1].m.modeA, sh[1].m.modeB, sh[1].m.modeC, sh[1].m.modeD);
            for (size_t k = 0; k < std::max(got.size(), want.size()); k++) {
                const uint64_t a = k < got.size() ? got[k] : ~0ull, b = k < want.size() ? want[k] : ~0ull;
                if (a != b) { std::printf("  word %zu: libs %llx engine %llx\n", k, (unsigned long long)a, (unsigned long long)b); break; }
            }
        }
    }
    libs_compare::summary(n, bad, 0);
    std::printf("occluder tests reached: %u; pass lists that took records: %u; casters' lists that took records: %u; result 1: %u; set apart (plane distance plain / fused): %u\n",
                occluderCases, lightRecords, casterRecords, withResult, apart);
    return bad != 0;
}
