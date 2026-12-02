// The local shadows' lists on libs gsys::SubmitModelShadowLists (local_shadow_port.h).
#include "local_shadow_port.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <vector>

#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_ShapeCull.h"
#include "port_check.h"

#include "../hrhost/engine_blocks.h"

namespace hr {
namespace {

// (the image's functions the hand-over names by guest address: the default shape getter model_shape_item_get, and
// model_mgr_shadow_lists_submit, the shadow lists object's default vfunc +0x10 that region F inlines)
constexpr uint64_t kShapeGetterDefault = 0x80517340;
constexpr uint64_t kSubmitDefault = 0x8051a9a0;
constexpr int32_t kMaxQueueRecords = gsys::LocalShadowManager::kMaxRecords;
constexpr int32_t kMaxArray = 0x10000;   // (a casters' array capacity past this is taken as not handed over)

struct Item final : gsys::ShapeListItem {
    uint64_t guest = 0;
    uint64_t unit = 0;    // the model unit it was listed for, and its shape
    uint16_t shape = 0;
};

/// The sign source [scene+0xb90] (the two words model_scene_b90_update reads)
struct SignSource {
    float c = 0.0f, d = 0.0f;   // +0xc, +0x10
};

/// One local shadow rebuilt: the manager and what the lists follow
struct Shadow {
    uint64_t guest = 0;
    gsys::LocalShadowManager m;
    std::vector<gsys::LocalShadowLightSlot> slots;
    std::deque<gsys::LocalShadowLight> lights;
    std::vector<uint64_t> light_guest;
    gsys::LocalShadowCullCamera camera;
    std::vector<gsys::LightPassListEntry> list;
    std::vector<uint64_t> queue_guest;          // (the pass list's queues as the game holds them)
    std::deque<gsys::RenderQueue> queues;      // (the pass list's, then the casters')
    std::vector<std::vector<gsys::ShapeListRecord*>> entries;
    std::vector<int32_t> counts_at_entry;
    gsys::RecordPool pool;
    std::vector<gsys::ShapeListRecord> records;
    std::vector<const gsys::CasterModel*> models;
    std::vector<gsys::LocalShadowLightSlot*> caster_lights;
};

/// One model rebuilt
struct Model {
    uint64_t guest = 0;
    gsys::CasterModel caster;
    gsys::ModelUnit shapes;
    gsys::ModelShadowParams params;
    std::vector<uint16_t> ids;
    std::deque<Item> items;
    std::vector<gsys::ShapeListItem*> by_id;
    std::vector<gsys::MaterialSetEntry> materials;
};

/// An item's model (its own materials' state classes by index)
struct Owner {
    std::vector<gsys::MaterialSetEntry> materials;
    gsys::PassMaterialSet params;
    gsys::ModelUnit model;
};

/// The run's answers to the engine functions libs declares
struct Context {
    std::map<const sead::BoundBox3f*, uint64_t> light_of_box;   // (hr's light's box: its guest light)
    std::map<uint64_t, uint32_t> answers;                       // (the occluder's answer by guest light)
    size_t answered = 0, unanswered = 0, sign_updates = 0;
};
Context* g_ctx = nullptr;

class Reader {
public:
    Reader(const uint8_t* d, size_t n) : d_(d), n_(n) {}
    bool take(void* v, size_t k) {
        if (o_ + k > n_) return ok_ = false;
        std::memcpy(v, d_ + o_, k), o_ += k;
        return true;
    }
    void align8() { o_ = (o_ + 7) & ~size_t(7); }
    bool ok() const { return ok_; }
private:
    const uint8_t* d_;
    size_t n_, o_ = 0;
    bool ok_ = true;
};

/// A shadow from the hand-over: the manager's bytes, its pointers relocated by name to hr's objects
bool read_shadow(Reader& r, Shadow& s, std::string& why) {
    lsl_shadow h{};
    if (!r.take(&h, sizeof h)) return why = "short shadow header", false;
    s.guest = h.address;
    constexpr size_t kManagerBytes = 0xc70;   // what the game hands over of the manager (its start)
    static_assert(sizeof(gsys::LocalShadowManager) >= kManagerBytes);
    if (!r.take(&s.m, kManagerBytes)) return why = "short manager", false;
    gsys::LocalShadowManager& m = s.m;
    std::vector<uint8_t> slot_bytes(0x20u * h.slot_count);
    if (!r.take(slot_bytes.data(), slot_bytes.size())) return why = "short slots", false;
    s.slots.resize(h.slot_count);
    s.light_guest.resize(h.slot_count);
    for (uint32_t i = 0; i < h.slot_count; i++) {
        std::memcpy(&s.slots[i], &slot_bytes[0x20u * i], 0x20);
        lsl_light l{};
        if (!r.take(&l, sizeof l)) return why = "short lights", false;
        s.light_guest[i] = l.address;
        gsys::LocalShadowLight& L = s.lights.emplace_back();
        L.flags = l.flags;
        L.boxWorld.min = {l.box[0], l.box[1], l.box[2]};
        L.boxWorld.max = {l.box[3], l.box[4], l.box[5]};
        L.intensity = l.intensity;
        L.distanceFade = l.distance_fade;
        s.slots[i].pLight = l.address ? &L : nullptr;
    }
    static_assert(sizeof(gsys::LocalShadowCullCamera) == 0x268);
    if (!r.take(&s.camera, sizeof s.camera)) return why = "short cull camera", false;
    std::vector<uint64_t> list(2u * h.pass_list_count);
    if (!r.take(list.data(), 8u * list.size())) return why = "short pass list", false;
    s.counts_at_entry.resize(h.pass_list_count + 1u);
    if (!r.take(s.counts_at_entry.data(), 4u * s.counts_at_entry.size())) return why = "short queue counts", false;
    r.align8();
    if (h.slot_count != m.slotCount || h.pass_list_count != m.passListCount) return why = "slots or pass list cut", false;
    if (m.casterModelCapacity < 0 || m.casterModelCapacity > kMaxArray || m.casterLightCapacity < 0 || m.casterLightCapacity > kMaxArray)
        return why = "a casters' array capacity out of range", false;
    if (m.lightsPerListIndex < 0 || m.lightsPerListIndex >= int32_t(std::size(gsys::kLocalShadowLightsPerList)))
        return why = "lightsPerListIndex out of the table", false;
    s.list.resize(h.pass_list_count);
    s.entries.resize(h.pass_list_count + 1u);
    for (uint32_t q = 0; q <= h.pass_list_count; q++) {
        const int32_t c0 = s.counts_at_entry[q];
        if (c0 < 0 || c0 > kMaxArray) return why = "a queue's record count out of range", false;
        gsys::RenderQueue& queue = s.queues.emplace_back();
        s.entries[q].assign(size_t(c0) + kMaxQueueRecords + 1u, nullptr);
        queue.ppRecords = s.entries[q].data();
        queue.recordCount = c0;
        if (q < h.pass_list_count) {
            s.queue_guest.push_back(list[2 * q + 1]);
            s.list[q].pView = nullptr;   // (the lists do not read the view)
            s.list[q].pQueue = &queue;
        }
    }
    s.records.resize(std::max<size_t>(1, std::min<uint32_t>(h.pool_capacity, kMaxQueueRecords)));
    s.pool.capacity = h.pool_capacity;
    s.pool.pRecords = s.records.data();
    s.models.assign(size_t(m.casterModelCapacity), nullptr);
    s.caster_lights.assign(size_t(m.casterLightCapacity), nullptr);
    // (every pointer field of the manager, by name)
    m.pResolvePrograms = nullptr;
    m.pSlots = s.slots.data();
    m.ppActiveLights = nullptr;
    m.pCullCamera = &s.camera;
    static const uint8_t kOccluderToken = 0;   // (the occluder is answered by the engine's results: TestOccluderBox)
    m.pOccluder = m.pOccluder ? reinterpret_cast<const gsys::Occluder*>(&kOccluderToken) : nullptr;
    m.pPassList = s.list.data();
    m.pCasterQueue = &s.queues.back();
    m.ppCasterModels = s.models.data();
    m.pRecordPool = &s.pool;
    m.pSceneEnv = nullptr;
    m.ppCasterLights = s.caster_lights.data();
    m.pSunState = nullptr;
    return true;
}

/// A model from the hand-over
bool read_model(Reader& r, std::map<uint64_t, std::unique_ptr<Owner>>& owners, Model& md, lsl_model& h, std::string& why) {
    if (!r.take(&h, sizeof h)) return why = "short model", false;
    static_assert(sizeof(gsys::ModelShadowParams) == 0x90);
    if (!r.take(&md.params, sizeof md.params)) return why = "short model parameters", false;
    md.guest = h.model;
    md.ids.resize(h.shape_count);
    std::vector<lsl_shape> shapes(h.shape_count);
    if (!r.take(shapes.data(), sizeof(lsl_shape) * shapes.size())) return why = "short shapes", false;
    uint16_t max_id = 0, max_index = 0;
    for (const lsl_shape& s : shapes) max_id = std::max(max_id, s.id), max_index = std::max(max_index, s.material_index);
    md.by_id.assign(h.shape_count ? max_id + 1u : 0u, nullptr);
    md.materials.assign(max_index + 1u, gsys::MaterialSetEntry{});
    for (uint32_t k = 0; k < h.shape_count; k++) {
        const lsl_shape& s = shapes[k];
        md.ids[k] = s.id;
        md.materials[s.material_index].passFlags = s.pass_flags;
        if (md.by_id[s.id]) continue;
        std::unique_ptr<Owner>& o = owners[s.owner];
        if (!o) o = std::make_unique<Owner>(), o->model.pMaterialSet = &o->params;
        if (o->materials.size() <= s.material_index) o->materials.resize(s.material_index + 1u);
        o->materials[s.material_index].stateClass = s.state_class;
        Item& it = md.items.emplace_back();
        it.guest = s.item;
        it.unit = h.model, it.shape = s.id;
        it.materialIndex = s.material_index;
        it.flags = s.flags;
        it.pModel = &o->model;
        md.by_id[s.id] = &it;
    }
    md.shapes.shapeIndexCount = h.shape_count;
    md.shapes.pShapeIndices = md.ids.data();
    md.shapes.ppShapes = md.by_id.data();
    md.caster.pShapes = &md.shapes;
    md.caster.pMaterials = md.materials.data();
    md.caster.passFlagsAny = h.pass_flags_any;
    md.caster.lod = h.lod;
    md.caster.pShadowParams = h.has_params ? &md.params : nullptr;
    return true;
}

uint64_t item_guest(const gsys::ShapeListItem* p) { return p ? static_cast<const Item*>(p)->guest : 0; }

}  // namespace
}  // namespace hr

namespace gsys {
/// model_scene_b90_update's write of the sign value (its other calls, f_80519840 and f_831ef790, do not feed the
/// lists): with kSignToLight the source's +0xc (negated without flag bit 15), else 0
void UpdateModelShadowSign(void* pSignSource, CasterModel& model) {
    const auto& src = *static_cast<const hr::SignSource*>(pSignSource);
    ModelShadowParams& params = *model.pShadowParams;
    if ((params.flags & ModelShadowFlag::kSignToLight) == 0) {
        params.signValue = 0.0f;
    } else {
        params.signValue = (params.flags & (1u << 15)) != 0 ? src.c : -src.c;
    }
    if (hr::g_ctx) hr::g_ctx->sign_updates++;
}
/// cull_occluder_aabb_test: the engine's answer for the light of this box (handed over per call); a light without one
/// is taken as visible (counted)
u32 TestOccluderBox(const Occluder&, const sead::BoundBox3f& box) {
    hr::Context& c = *hr::g_ctx;
    const auto l = c.light_of_box.find(&box);
    const auto a = l != c.light_of_box.end() ? c.answers.find(l->second) : c.answers.end();
    if (a == c.answers.end()) {
        c.unanswered++;
        return 1;
    }
    c.answered++;
    return a->second;
}
}  // namespace gsys

namespace hr {

LocalShadowListsRun local_shadow_lists_run(const uint8_t* data, size_t size, long long present,
                                           const SceneInputs::LocalShadowInputs* check) {
    LocalShadowListsRun out;
    Reader r(data, size);
    lsl_header h{};
    if (!r.take(&h, sizeof h) || h.version != LSL_VERSION) return out.why = "malformed hand-over (header)", out;
    if (h.flags) {
        char b[96];
        std::snprintf(b, sizeof b, "the hand-over is incomplete (flags %#x)", h.flags);
        return out.why = b, out;
    }
    Shadow shadows[2];
    for (int k = 0; k < 2; k++) {
        if (!h.shadow[k]) continue;
        std::string why;
        if (!read_shadow(r, shadows[k], why)) return out.why = "shadow " + std::to_string(k) + ": " + why, out;
    }
    std::map<uint64_t, std::unique_ptr<Owner>> owners;
    std::deque<Model> models;
    std::vector<lsl_model> heads;
    for (uint32_t i = 0; i < h.models; i++) {
        lsl_model mh{};
        std::string why;
        Model& md = models.emplace_back();
        if (!read_model(r, owners, md, mh, why)) return out.why = "model " + std::to_string(i) + ": " + why, out;
        heads.push_back(mh);
    }
    for (auto& [guest, o] : owners) o->params.pMaterials = o->materials.data();   // (sized by every model's shapes)
    Context ctx;
    for (uint32_t i = 0; i < h.answers; i++) {
        lsl_answer a{};
        if (!r.take(&a, sizeof a)) return out.why = "short occluder answers", out;
        ctx.answers[a.light] = a.result;
    }
    for (Shadow& s : shadows)
        for (size_t i = 0; i < s.lights.size(); i++) ctx.light_of_box[&s.lights[i].boxWorld] = s.light_guest[i];

    SignSource sign{h.sign_c, h.sign_10};
    gsys::ShadowListsScene scene;
    scene.pSignSource = h.sign_source ? &sign : nullptr;
    scene.pLocalShadow = h.shadow[0] ? &shadows[0].m : nullptr;
    scene.pSecondLocalShadow = h.shadow[1] ? &shadows[1].m : nullptr;
    scene.pShapeList = nullptr;      // (the scene's shape and material lists are not handed over: they do not feed the
    scene.pMaterialList = nullptr;   // local shadows' lists)

    // ---- the models' region F, in the order they reached it ----
    std::map<std::string, size_t> left;
    size_t ran = 0;
    g_ctx = &ctx;
    for (size_t i = 0; i < models.size(); i++) {
        const lsl_model& mh = heads[i];
        Model& md = models[i];
        if (!mh.out_of_line && mh.submit == 0) continue;   // (no shadow lists object: region F stops there)
        if (!mh.out_of_line && mh.submit != kSubmitDefault) { left["another shadow lists vfunc (called, not inlined)"]++; continue; }
        if (mh.shape_getter != kShapeGetterDefault) { left["another shape getter"]++; continue; }
        if (!mh.has_params) { left["no shape parameters [[m+0x78]+0x18]"]++; continue; }
        gsys::SubmitModelShadowLists(md.caster, scene);
        ran++;
    }
    g_ctx = nullptr;

    // ---- the lists ----
    std::map<const gsys::CasterModel*, uint64_t> model_guest;
    for (const Model& md : models) model_guest[&md.caster] = md.guest;
    out.lists.present = present;
    for (const Shadow& s : shadows) {
        if (!s.guest) continue;
        for (size_t q = 0; q < s.list.size(); q++) {
            const gsys::RenderQueue& queue = s.queues[q];
            for (int32_t k = s.counts_at_entry[q]; k < queue.recordCount; k++) {
                const gsys::ShapeListRecord* rec = queue.ppRecords[k];
                auto v = std::find_if(out.lists.views.begin(), out.lists.views.end(), [&](const auto& x) {
                    return x.queue == s.queue_guest[q] && x.view_slot == rec->subIndex;
                });
                if (v == out.lists.views.end()) v = out.lists.views.insert(out.lists.views.end(), {s.queue_guest[q], rec->subIndex, {}, {}});
                v->items.push_back(item_guest(rec->pItem));
                if (rec->pItem) v->shapes.emplace_back(static_cast<const Item*>(rec->pItem)->unit, static_cast<const Item*>(rec->pItem)->shape);
            }
        }
        const gsys::RenderQueue& cq = s.queues.back();
        for (int32_t k = s.counts_at_entry.back(); k < cq.recordCount; k++) out.lists.caster_items.push_back(item_guest(cq.ppRecords[k]->pItem));
        for (int32_t k = 0; k < std::min(s.m.casterModelCount, s.m.casterModelCapacity); k++)
            if (s.models[k]) out.lists.caster_models.push_back(model_guest[s.models[k]]);
    }
    out.ran = true;
    char b[320];
    std::snprintf(b, sizeof b, "%zu models run of %u (%zu sign updates; occluder answers %zu, %zu not handed over: taken as visible)",
                  ran, h.models, ctx.sign_updates, ctx.answered, ctx.unanswered);
    out.log = b;
    for (const auto& [k, n] : left) out.log += "; left out: " + std::to_string(n) + " " + k;

    // ---- the checks against the pass's inputs (0x21700) of the same present ----
    if (!check || check->present != present) {
        out.log += "; no check (no 0x21700 of the present)";
        return out;
    }
    const Shadow* s = nullptr;
    for (const Shadow& c : shadows)
        if (c.guest && c.queue_guest.size() == check->pass_list.size() &&
            std::equal(c.queue_guest.begin(), c.queue_guest.end(), check->pass_list.begin(),
                       [](uint64_t a, const SceneInputs::LocalShadowInputs::PassListEntry& e) { return a == e.queue; }))
            s = &c;
    if (!s) {
        out.log += "; no check (0x21700's pass list is neither shadow's)";
        return out;
    }
    {
        std::vector<int32_t> port, engine;
        for (size_t q = 0; q < s->list.size(); q++) port.push_back(s->queues[q].recordCount), engine.push_back(check->pass_list[q].record_count);
        port_check("local shadow lists: the pass lists' record counts", present, port.data(), 4 * port.size(), engine.data(), 4 * engine.size());
    }
    {
        std::vector<uint64_t> port, engine(check->caster_models);
        for (int32_t k = 0; k < std::min(s->m.casterModelCount, s->m.casterModelCapacity); k++)
            port.push_back(s->models[k] ? model_guest[s->models[k]] : 0);
        port.insert(port.begin(), uint64_t(s->m.casterModelCount));
        std::sort(port.begin() + 1, port.end());
        engine.resize(std::min<size_t>(engine.size(), size_t(std::max(0, s->m.casterModelCapacity))));
        std::sort(engine.begin(), engine.end());
        engine.insert(engine.begin(), uint64_t(check->caster_models.size()));
        port_check("local shadow lists: the casters' models (count, then the models sorted: the cull jobs' order is not the game's)",
                   present, port.data(), 8 * port.size(), engine.data(), 8 * engine.size());
    }
    {
        constexpr uint32_t kListBits = gsys::LocalLightFlag::kDrawDepth | gsys::LocalLightFlag::kPositiveSign | gsys::LocalLightFlag::kNegativeSign;
        std::vector<uint32_t> port, engine;
        size_t unmatched = 0;
        for (const SceneInputs::LocalShadowInputs::Light& L : check->lights) {
            const auto it = std::find(s->light_guest.begin(), s->light_guest.end(), L.guest);
            if (it == s->light_guest.end() || L.bytes.size() < 0x4fc) { unmatched++; continue; }
            uint32_t flags = 0;
            std::memcpy(&flags, L.bytes.data() + 0x4f8, 4);
            port.push_back(s->lights[size_t(it - s->light_guest.begin())].flags & kListBits), engine.push_back(flags & kListBits);
        }
        port_check("local shadow lists: the drawn lights' kDrawDepth and sign bits", present, port.data(), 4 * port.size(), engine.data(),
                   4 * engine.size());
        if (unmatched) out.log += "; " + std::to_string(unmatched) + " drawn lights not in the shadow's slots";
    }
    return out;
}

}  // namespace hr
