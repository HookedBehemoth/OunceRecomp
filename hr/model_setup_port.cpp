// The model setup ports per unit: model_setup_port.h.
#include "model_setup_port.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <array>
#include <map>
#include <memory>

#include "bfres.h"
#include "bfsha.h"
#include "model.h"
#include "port_check.h"
#include "gsys/gsys_ModelItems.h"
#include "gsys/gsys_ModelUnit.h"

namespace hr {
namespace {
/// A material's options as material_option_bool 0x80512b40 resolves them: the material's own choice (its program's
/// option table, [[res+0x18]+0x10]), else the shading model's default choice (the fallback over res+0x28)
struct MaterialOptions {
    const Material* material = nullptr;
    const ShadingModel* shading = nullptr;
};
std::map<const gsys::MaterialResource*, MaterialOptions> g_material_options;
/// Set when the libs setup calls an allocation the adapter does not provide (the unit's run is left out)
bool g_unreached = false;

/// STOPGAP(material-option-bool): material_option_bool 0x80512b40 is not ported line by line. As read (re dec): the
/// option's choice string, the material's own (the program's option table) else the shading model's default (the
/// fallback loop over res+0x28, entry +0x1a), parsed as an integer (sign, then decimal, or 0b / 0x prefixed after a
/// leading 0): 1 when the value is non-zero, 0 when absent or not a number
uint32_t option_bool(const MaterialOptions& o, const std::string& key) {
    std::string value;
    bool found = false;
    if (o.material) {
        const auto it = o.material->options.find(key);
        if (it != o.material->options.end()) value = it->second, found = true;
    }
    if (!found && o.shading)
        for (const auto* list : {&o.shading->static_options, &o.shading->dynamic_options})
            for (const ShaderOption& so : *list)
                if (so.name == key && so.def >= 0 && (size_t)so.def < so.choices.size()) value = so.choices[(size_t)so.def], found = true;
    if (!found || value.empty()) return 0;
    char* end = nullptr;
    const long v = std::strtol(value.c_str(), &end, 0);
    if (end == value.c_str()) return 0;
    return v != 0 ? 1u : 0u;
}
}  // namespace
}  // namespace hr

namespace gsys {
u32 GetMaterialOptionBool(const MaterialResource* pMaterial, const MaterialOptionName& name) {
    const auto it = hr::g_material_options.find(pMaterial);
    if (it == hr::g_material_options.end()) return 0;
    return hr::option_bool(it->second, std::string(name.pText, name.length));
}
// (the unit's and its items' allocations: not reached with the adapter's objects (every shape has its item, no
// instancing block, no views); a call marks the unit's run as invalid)
void* AllocSetupMemory(void*, u64, s32) { return hr::g_unreached = true, nullptr; }
void InitModelInstanceHeap(ModelInstanceHeap&, void*, s64, s32) { std::abort(); }
void* AllocFromModelInstanceHeap(ModelInstanceHeap&, u64, s32) { std::abort(); }
void FinishModelInstanceHeap(ModelInstanceHeap&) { std::abort(); }
void ConstructModelInstance(ModelInstance*) { std::abort(); }
void InitModelInstances(ModelInstance*, s32, const ModelInstanceParams&, SetupAllocContext*) { std::abort(); }
void NotifyModelInstancesChanged(SetupUnit&) { std::abort(); }
void RegisterModelInstanceSet(SetupUnit&, ModelInstanceSet&, SetupAllocContext*) { std::abort(); }
void ConstructShapeOcclusionQuery(ShapeOcclusionQuery&) { std::abort(); }
void InitShapeOcclusionQuery(ShapeOcclusionQuery&, void*, SetupShapeItem&, s32) { std::abort(); }
void InitShapeItemBindings(SetupShapeItem&, SetupAllocContext*) { std::abort(); }
u8* AllocModelViewRunBuffer(SetupUnit&, void*) { return hr::g_unreached = true, nullptr; }
/// f_8051d980: the items' per-view lists, sized by the view count (0 here: none)
void AllocShapeItemViewLists(SetupShapeItem&, void*) {}

/// model_unit_actor_info_flags: not reached (hr does not run the setup's entry: the materials come handed over)
void SetModelActorInfo(PassUnit&) { std::abort(); }
/// f_805203f0: not reached (units with the info flags' ShadowAlpha are left out)
void SetModelMaterialFade(PassUnit&, s32, u32, f32) {
    std::fprintf(stderr, "hr: SetModelMaterialFade reached (a unit with ModelInfoFlag::ShadowAlpha)\n");
    std::abort();
}
}  // namespace gsys


namespace hr {

namespace {

/// One unit's engine objects, built from the bfres model and the hand-over
struct UnitGraph {
    std::vector<gsys::ShapeLodMesh> lods;   // (all shapes' LOD meshes, sliced per shape)
    std::vector<gsys::ShapeFile> files;
    std::vector<gsys::ShapeResource> resources;
    std::vector<gsys::SetupShapeEntry> entries;
    std::vector<gsys::SetupShapeItem> items;
    std::vector<gsys::SetupShapeItem*> item_ptrs;
    std::vector<gsys::MaterialResource> material_res;
    std::vector<gsys::MaterialResourceHolder> holders;
    std::vector<gsys::SetupMaterial> materials;
    std::vector<gsys::ModelInfoRecord> records;
    gsys::ModelInfo info;
    gsys::SetupUnit unit;
};

/// Builds `g` for model `m`; false: why
bool build(const GpuModel& m, const SceneInputs::ModelSetupInputs& s, UnitGraph& g, std::string& why) {
    if (m.res().models.empty()) return why = "no model in its file", false;
    const ModelRes& r = m.res().models[0];
    const size_t n = r.shapes.size();
    size_t nl = 0;
    for (const Shape& sh : r.shapes) nl += sh.meshes.size();
    g.lods.resize(nl), g.files.resize(n), g.resources.resize(n), g.entries.resize(n), g.items.resize(n), g.item_ptrs.resize(n);
    size_t at = 0;
    for (size_t k = 0; k < n; k++) {
        const Shape& sh = r.shapes[k];
        gsys::ShapeFile& f = g.files[k];
        f.pLods = sh.meshes.empty() ? nullptr : &g.lods[at];
        for (const Mesh& me : sh.meshes) {
            gsys::ShapeLodMesh& l = g.lods[at++];
            l.indexCount = me.index_count;
            l.submeshCount = (uint16_t)me.submeshes.size();
        }
        f.pResource = &g.resources[k];
        f.skinned = sh.skin_count;                 // (FSHP +0x5a)
        f.lodCount = (uint8_t)sh.meshes.size();    // (FSHP +0x5b: the mesh count)
        g.resources[k].pFile = &f;
        g.entries[k].pShape = &f;
        gsys::SetupShapeItem& it = g.items[k];
        it.pModel = &g.unit;
        it.shapeIndex = (uint16_t)k;
        it.materialIndex = sh.material;
        it.pShape = &g.resources[k];
        g.item_ptrs[k] = &it;
    }
    // (the materials and the shading model each draws with: the option source)
    const size_t nm = r.materials.size();
    g.material_res.resize(nm), g.holders.resize(nm), g.materials.resize(nm);
    for (size_t i = 0; i < nm; i++) {
        g.holders[i].pOptionSource = &g.material_res[i];
        g.materials[i].pHolder = &g.holders[i];
        const ShadingModel* sm = nullptr;
        for (const Draw& d : m.draws)
            if (d.shape < n && r.shapes[d.shape].material == i && d.model) {
                sm = d.model;
                break;
            }
        g_material_options[&g.material_res[i]] = {&r.materials[i], sm};
    }
    for (size_t k = 0; k < n; k++)
        if (r.shapes[k].material >= nm) return why = "a shape's material past the materials", false;
    // (the info records: their flags as the fragment's entry saw them)
    g.records.resize(std::max<size_t>(s.record_flags.size(), 1));
    for (size_t i = 0; i < s.record_flags.size(); i++) g.records[i].flags = s.record_flags[i];
    g.info.recordCount = (uint32_t)s.record_flags.size();
    g.info.pRecords = g.records.data();
    g.unit.shapeCount = (uint16_t)n;
    g.unit.pShapeEntries = g.entries.data();
    g.unit.pMaterials = g.materials.data();
    g.unit.ppItems = g.item_ptrs.data();
    return true;
}

/// Step 3's counts over the units
struct CascadeTally {
    const char* what = "libs";
    size_t units = 0, equal = 0, shapes = 0, shapes_equal = 0, logged = 0;
    std::map<std::string, int> left;
    void log(long long present) const {
        std::fprintf(stderr,
                     "hr port check: model setup cascade masks and pass bits (%s; the view entries' +4 / +5 / +8 at the setup's exit) at present %lld: %zu units, "
                     "%zu equal, %zu differ; entries %zu equal of %zu\n",
                     what, present, units, equal, units - equal, shapes_equal, shapes);
        std::string w;
        for (const auto& [k, c] : left) w += std::to_string(c) + " " + k + "; ";
        if (!w.empty()) std::fprintf(stderr, "hr: model setup port, cascade masks (%s): units left out: %s\n", what, w.c_str());
    }
};

/// Step 3 on libs: gsys::SetupModelCascadeMasks and gsys::FinishModelInstanceSetup (libs/src/gsys/gsys_ModelSetup.cpp), on libs' copies of the same
/// hand-over, checked against the same exit view entries. The view parameters are handed over per material and view:
/// each material gets a value store with one parameter of 20 words (type 0x1b), the view's word at the view's index.
void run_cascade_step_libs(const SceneInputs::ModelSetupInputs& s, const SceneInputs::ModelSetupInputs::CascadeSetup& c,
                           const Instance& inst, UnitGraph& g, long long present, CascadeTally& t) {
    const size_t nm = c.materials.size(), vc = c.view_count, ns = g.items.size();
    if (c.views.size() != nm * vc || c.view_params.size() != nm * vc || c.item_22.size() != ns || c.shape_spheres.size() < 4 * ns) {
        t.left["the hand-over's material, view or shape counts disagree"]++;
        return;
    }
    if (c.info_flags & gsys::ModelInfoFlag::ShadowAlpha) {
        t.left["info flags bit 15 (p_shadow_alpha)"]++;
        return;
    }
    constexpr uint32_t kViewParamType = 0x1b;   // 80 bytes: 20 views
    if (vc == 0 || vc > gsys::GetParamTypeSize(kViewParamType) / 4) {
        t.left["no views, or more than a view parameter holds"]++;
        return;
    }
    for (size_t k = 0; k < ns; k++)
        if (g.items[k].materialIndex >= nm) {
            t.left["a shape's material index past the handed-over materials"]++;
            return;
        }
    if (!c.setup_output_given || c.setup_output.size() != nm * vc) {
        t.left["the setup's exit view entries not handed over"]++;
        return;
    }

    gsys::PassMaterialSet set;
    std::vector<gsys::MaterialSetEntry> mats(nm);
    std::vector<gsys::MaterialViewEntry> views(nm * vc);
    std::vector<uint8_t> caches(vc * gsys::ViewCacheStride, 0);
    for (size_t k = 0; k < nm; k++) {
        const auto& m = c.materials[k];
        mats[k].state = m.state;
        mats[k].flags = m.flags;
        mats[k].passBits = m.pass_bits;
        mats[k].passFlags = m.pass_flags;
        mats[k].stateClass = m.state_class;
        mats[k].cascadeMask = m.cascade_mask;
    }
    for (size_t i = 0; i < views.size(); i++) {
        views[i].flags = c.views[i].flags;
        views[i].passBits = c.views[i].pass_bits;
        views[i].drawFlags = c.views[i].draw_flags;
        views[i].castBits = c.views[i].cast_bits;
    }
    set.pViewCaches = caches.data();
    set.pMaterials = mats.data();
    set.pViews = views.data();
    set.materialCount = (uint16_t)nm;
    set.viewCount = (uint8_t)vc;
    set.flags = c.set_flags;
    set.cascadeMaskAny = c.cascade_mask_any;

    // the materials' view parameters
    // (and their cast options, not handed over: the setup's entry put them into the view entries, which are)
    std::vector<gsys::ShadingParamCache> param_caches(nm);
    for (size_t k = 0; k < nm; k++) {
        param_caches[k].viewParam = 0;
        param_caches[k].flags160 = c.views[k * vc].flags & gsys::ViewEntryFlag::CastMask;
    }
    gsys::MaterialParamRecord record;
    record.valueOffset = 0;
    record.type = kViewParamType;
    gsys::MaterialParamTable table;
    table.pRecords = &record;
    const gsys::MaterialParamTable* pTable = &table;
    std::vector<gsys::MaterialShading> shadings(nm);
    std::vector<gsys::Material> materials(nm);
    std::vector<std::array<float, 20>> values(nm);
    for (size_t k = 0; k < nm; k++) {
        values[k].fill(0.0f);
        for (size_t v = 0; v < vc; v++) values[k][v] = c.view_params[k * vc + v];
        shadings[k].ppTable = &pTable;
        shadings[k].pParams = &param_caches[k];
        materials[k].pShading = &shadings[k];
        materials[k].pValues = reinterpret_cast<uint8_t*>(values[k].data());
    }

    gsys::ShadowQuality q;
    q.unk20 = c.q_unk_20;
    q.flags = c.q_flags;
    q.flags8a = c.q_flags_8a;
    std::memcpy(q.minExtent, c.q_min_extent, sizeof q.minExtent);
    std::memcpy(q.minRatio, c.q_min_ratio, sizeof q.minRatio);
    std::vector<gsys::ModelInfoRecord> opts(std::max<size_t>(s.record_flags.size(), 1));
    for (size_t i = 0; i < s.record_flags.size(); i++) opts[i].flags = s.record_flags[i];
    gsys::ModelInfo info;
    info.recordCount = (uint32_t)s.record_flags.size();
    info.pRecords = opts.data();
    info.flags = c.info_flags;

    std::vector<std::array<float, 5>> spheres(ns);
    std::vector<gsys::ShapeRecord> records(ns);
    for (size_t k = 0; k < ns; k++) {
        spheres[k] = {c.shape_spheres[4 * k], c.shape_spheres[4 * k + 1], c.shape_spheres[4 * k + 2], 0.0f, c.shape_spheres[4 * k + 3]};
        records[k].pWorldSphere = spheres[k].data();
    }
    // (the materials' resources: the +0x15b byte, the option source the step 1 objects' file material)
    std::vector<gsys::MaterialResource> res(nm);
    for (size_t k = 0; k < nm; k++) {
        res[k].unk15b = c.materials[k].res_15b;
        if (k < g.material_res.size()) {
            const auto o = g_material_options.find(&g.material_res[k]);
            if (o != g_material_options.end()) g_material_options[&res[k]] = o->second;
        }
    }
    gsys::PassUnit unit;
    std::vector<gsys::PassShape> shapes(ns);
    std::vector<gsys::PassShape*> shape_ptrs(ns);
    for (size_t k = 0; k < ns; k++) {
        shapes[k].pUnit = &unit;
        shapes[k].record = g.items[k].shapeIndex;
        shapes[k].material = g.items[k].materialIndex;
        shapes[k].flags = c.item_22[k];
        shapes[k].pMaterialResource = &res[g.items[k].materialIndex];
        shape_ptrs[k] = &shapes[k];
    }
    unit.pMaterialSet = &set;
    unit.pSphereOverride = c.sphere_override ? c.override_sphere : nullptr;
    unit.pInfo = &info;
    unit.shapeCount = (uint16_t)ns;
    unit.pShapeRecords = records.data();
    unit.pMaterials = materials.data();
    unit.ppShapes = shape_ptrs.data();

    gsys::ModelUnit model{};
    gsys::SetupModelCascadeMasks(unit, model, c.env_cascades, q, c.box);
    gsys::FinishModelInstanceSetup(nullptr, unit);   // (the setup's address: the link is not compared)

    std::vector<uint32_t> a, e;
    size_t same = 0;
    for (size_t i = 0; i < views.size(); i++) {
        const gsys::MaterialViewEntry& v = views[i];
        const SceneInputs::ModelSetupInputs::CascadeSetup::View& o = c.setup_output[i];
        const uint32_t pa[3] = {v.drawFlags, v.castBits, v.passBits}, pe[3] = {o.draw_flags, o.cast_bits, o.pass_bits};
        same += std::equal(pa, pa + 3, pe);
        a.insert(a.end(), pa, pa + 3), e.insert(e.end(), pe, pe + 3);
    }
    t.units++, t.shapes += views.size(), t.shapes_equal += same;
    t.equal += same == views.size();
    if (same != views.size() && t.logged < 5) {
        t.logged++;
        char item[200];
        std::snprintf(item, sizeof item, "libs model setup cascade masks and pass bits (e+4, e+5, e+8 per view entry), unit %s (instance %u)",
                      inst.model->name.c_str(), s.instance);
        port_check(item, present, a.data(), a.size() * 4, e.data(), e.size() * 4);
    }
}

}  // namespace

std::vector<ModelSetupResult> model_setup_port_run(const std::vector<SceneInputs::ModelSetupInputs>& in,
                                                   const std::vector<Instance>& instances, long long present, std::string& why) {
    std::vector<ModelSetupResult> out;
    std::map<std::string, int> left;
    CascadeTally cascade_tally, cascade_now_tally;
    const char* nd = std::getenv("HR_CASCADE_NOW");
    const bool now_diag = nd && *nd;
    size_t units = 0, equal = 0, items = 0, items_equal = 0, logged = 0;
    for (const SceneInputs::ModelSetupInputs& s : in) {
        if (s.instance >= instances.size() || !instances[s.instance].model) {
            left["no hr instance"]++;
            continue;
        }
        if (!s.setup_seen) {
            left["the setup fragment not seen"]++;
            continue;
        }
        const Instance& inst = instances[s.instance];
        if (!inst.shape_flags_given) {
            left["no handed-over path flags (check value)"]++;
            continue;
        }
        UnitGraph g;
        std::string w;
        if (!build(*inst.model, s, g, w)) {
            left[w]++;
            continue;
        }
        // (step 2, model_unit_init's tail (gsys::FinishModelUnitItems): the items' SubmeshesA / ViewList / Record1b and
        // the unit's SubmeshPaths, from the init record's +0x1a / +0x1b)
        gsys::ModelInitRecord rec;
        rec.viewLists = s.view_lists;
        rec.unk1b = s.unk_1b;
        gsys::SetupAllocContext actx;
        g_unreached = false;
        gsys::FinishModelUnitItems(g.unit, rec, &actx);
        if (g_unreached) {
            left["an allocation the adapter does not provide was called"]++;
            continue;
        }
        // (step 1, model_instance_setup after it: the occluder step; the model and its ModelUnit cast are the same object)
        gsys::SetupModelOccluderFlags(s.setup_190, g.unit, g.unit, g.info, s.record_bit9_set);
        ModelSetupResult res;
        res.instance = s.instance;
        if (s.cascade.given) run_cascade_step_libs(s, s.cascade, inst, g, present, cascade_tally);
        // (a diagnostic, HR_CASCADE_NOW: the same step on the inputs re-read at the compared present)
        if (s.cascade_now.given && now_diag) run_cascade_step_libs(s, s.cascade_now, inst, g, present, cascade_now_tally);
        for (const gsys::SetupShapeItem& it : g.items) res.path_flags.push_back(it.pathFlags);
        res.unit_2fc = g.unit.unitFlags;
        g_material_options.clear();

        // (the check: per shape with a handed-over item, the bits these steps own (0xc1, 0x2, 0x200); the unit's bits 7
        // and 10)
        constexpr uint32_t kItemBits = gsys::ItemPathFlag::OccluderSubmeshes | gsys::ItemPathFlag::ViewList | gsys::ItemPathFlag::Record1b;
        constexpr uint16_t kUnitBits = gsys::SetupUnitFlag::CellOffsetOff | gsys::SetupUnitFlag::SubmeshPaths;
        std::vector<uint32_t> a, e;
        for (size_t k = 0; k < res.path_flags.size() && k < inst.path_flags.size(); k++) {
            if (inst.path_flags[k] == ~0u) continue;
            a.push_back(res.path_flags[k] & kItemBits), e.push_back(inst.path_flags[k] & kItemBits);
        }
        a.push_back(res.unit_2fc & kUnitBits), e.push_back(inst.unit_2fc & kUnitBits);
        units++;
        items += a.size() - 1;
        for (size_t i = 0; i + 1 < a.size(); i++) items_equal += a[i] == e[i];
        const bool same = a == e;
        equal += same;
        if (!same && logged < 5) {
            logged++;
            char item[200];
            std::snprintf(item, sizeof item, "model setup items and occluder flags, unit %s (instance %u)", inst.model->name.c_str(), s.instance);
            port_check(item, present, a.data(), a.size() * 4, e.data(), e.size() * 4);
        }
        out.push_back(std::move(res));
    }
    cascade_tally.log(present);
    if (now_diag) std::fprintf(stderr, "hr: (the next line: the inputs re-read at the compared present)\n"), cascade_now_tally.log(present);
    char line[300];
    std::snprintf(line, sizeof line,
                  "hr port check: model setup items and occluder flags at present %lld: %zu units, %zu equal, %zu differ; items %zu equal of %zu", present,
                  units, equal, units - equal, items_equal, items);
    std::fprintf(stderr, "%s\n", line);
    for (const auto& [w, c] : left) why += std::to_string(c) + " " + w + "; ";
    if (!why.empty()) std::fprintf(stderr, "hr: model setup port: units left out: %s\n", why.c_str());
    return out;
}

}  // namespace hr
