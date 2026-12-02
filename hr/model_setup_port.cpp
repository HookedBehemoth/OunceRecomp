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
#include "port/model/cascade_mask.h"
#include "port/model/instance_set_create.h"
#include "port/model/instance_setup_entry.h"
#include "port/model/instance_setup_tail.h"
#include "port/model/material_param_by_name.h"
#include "port/model/view_param_set.h"
#include "port/model/shape_pass_bits.h"
#include "port/model/instance_setup_options.h"
#include "port/model/instance_setup_path_flags.h"
#include "port/model/setup_hooks.h"
#include "port/model/shape_item_init.h"
#include "port/model/shape_item_create.h"
#include "port/model/shape_item_getters.h"
#include "port/model/shape_item_lod.h"
#include "port_check.h"
#include "gsys/gsys_ModelUnit.h"

namespace hr {
namespace {
/// A material's options as material_option_bool 0x80512b40 resolves them: the material's own choice (its program's
/// option table, [[res+0x18]+0x10]), else the shading model's default choice (the fallback over res+0x28)
struct MaterialOptions {
    const Material* material = nullptr;
    const ShadingModel* shading = nullptr;
};
std::map<const port::model::MaterialResource*, MaterialOptions> g_material_options;
std::map<const gsys::MaterialResource*, MaterialOptions> g_libs_material_options;

/// STOPGAP(material-option-bool): material_option_bool 0x80512b40 not ported line by line (see the port's hook below)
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
    const auto it = hr::g_libs_material_options.find(pMaterial);
    if (it == hr::g_libs_material_options.end()) return 0;
    return hr::option_bool(it->second, std::string(name.pText, name.length));
}
/// f_805203f0: not reached (units with the info flags' ShadowAlpha are left out)
void SetModelMaterialFade(PassUnit&, s32, u32, f32) {
    std::fprintf(stderr, "hr: SetModelMaterialFade reached (a unit with UnitInfoFlag::ShadowAlpha)\n");
    std::abort();
}
}  // namespace gsys

namespace hr::port::model {

// (the hooks the ported fragments call, for the objects model_setup_port_run builds)

/// vfuncs +0x1e8 / +0x1f8: the ModelUnit defaults (shape_item_getters.h)
int32_t model_shape_item_count(ModelUnitSetup& unit) { return model_shape_item_count_default(unit); }
ShapeItemObject* model_shape_item_get_b(ModelUnitSetup& unit, int32_t k) { return model_shape_item_get_b_default(unit, k); }

/// The items' vfunc +0x30, the default shape_item_submesh_count 0x801e9390 (ported, shape_item_lod.h)
int32_t shape_item_vsubmesh_count(ShapeItemObject* item, int32_t lod) { return shape_item_submesh_count(*item, lod); }

/// STOPGAP(material-option-bool): material_option_bool 0x80512b40 is not ported line by line. As read (re dec): the
/// option's choice string, the material's own (the program's option table) else the shading model's default (the
/// fallback loop over res+0x28, entry +0x1a), parsed as an integer (sign, then decimal, or 0b / 0x prefixed after a
/// leading 0): 1 when the value is non-zero, 0 when absent or not a number
uint32_t material_option_bool(const MaterialResource* material, const OptionName* name) {
    const auto it = hr::g_material_options.find(material);
    if (it == hr::g_material_options.end()) return 0;
    return hr::option_bool(it->second, std::string(name->text, name->length));
}

// (the hooks model_unit_items_finish's other paths and the item creators of its translation unit call: not reached
// with the adapter's objects (every shape has its item, no instancing block, no views). A call marks the unit's run
// as invalid (g_unreached) and returns nothing)
bool g_unreached = false;
static std::nullptr_t unreached() { return g_unreached = true, nullptr; }
void* heap_root() { return unreached(); }
Allocator* heap_thread_allocator(void*) { return unreached(); }
void* allocator_alloc(Allocator*, uint64_t, uint64_t) { return unreached(); }
void* heap_aligned_alloc(uint64_t, uint64_t) { return unreached(); }
void frame_heap_init(ScopedFrameHeap*, const uint64_t*, Allocator*, int64_t, int32_t) { unreached(); }
void* frame_heap_alloc(ScopedFrameHeap*, uint64_t, uint64_t) { return unreached(); }
void frame_heap_finish(ScopedFrameHeap*) { unreached(); }
void instance_construct(InstanceObject*) { unreached(); }
void instance_array_init(InstanceObject*, int32_t, const InstanceArrayParams*, AllocContext*) { unreached(); }
void instance_set_model_notify(ModelUnitSetup*) { unreached(); }
InstanceSetManager* instance_set_manager() { return unreached(); }
void instance_set_manager_register(InstanceSetManager*, ModelUnitSetup*, InstanceSetObject*, AllocContext*) { unreached(); }
ModelUnitSetup* model_unit_type_cast(ModelUnitSetup*) { return unreached(); }
ShapeItemObject* model_shape_item_get(ModelUnitSetup& unit, int32_t k) { return model_shape_item_get_default(unit, k); }
uint64_t model_heap_key(ModelUnitSetup&) { return unreached(), 0; }
void shape_item_destroy(ShapeItemObject*) { unreached(); }
void shape_item_vinit(ShapeItemObject*, ModelUnitSetup&, int32_t, Allocator*) { unreached(); }
uint32_t shape_item_visible(ShapeItemObject*) { return unreached(), 0; }
void shape_item_bindings_init(ShapeItemObject*, AllocContext*) { unreached(); }
uint64_t shape_item_address(const ShapeItemObject*) { return unreached(), 0; }

/// The unit's view count (vfunc +0x228, f_80516f00: b[unit+0xf0]): not handed over. 0: model_unit_items_finish builds
/// no per-view run buffers (its last loop; their contents are neither checked nor drawn from here)
int32_t model_view_count(ModelUnitSetup&) { return 0; }

/// vfunc +0x250 (f_8051d520): b[unit+0x17] = the limit
void model_lod_limit_set(ModelUnitSetup& unit, uint32_t lod_limit) { unit.lod_count = (uint8_t)lod_limit; }

/// f_8051d980: the items' per-view lists, sized by the view count (0 here: none)
void shape_item_view_lists_alloc(ShapeItemObject*, Allocator*) {}

/// vfunc +0x318: not reached (the adapter gives every shape its item)
ShapeItemObject* model_unit_shape_item_create(ModelUnitSetup&, int32_t, Allocator*) { return unreached(); }

/// vfunc +0x20 (the instance set): not reached (the adapter passes no instancing block; step 2 checks no instance set)
void model_unit_instancing_create(ModelUnitSetup&, const InstancingBlock*, AllocContext*) { unreached(); }

/// vfunc +0x208: not reached (no views)
uint8_t* model_view_run_buffer(ModelUnitSetup&, Allocator*) { return unreached(); }

// (step 3's hooks: the unit's virtual calls as the hand-over gives their results (SceneInputs::ModelSetupInputs::
// CascadeSetup), for the unit model_setup_port_run is running)
const hr::SceneInputs::ModelSetupInputs::CascadeSetup* g_cascade = nullptr;

/// vfunc +0xc8: the material count (the set's)
int32_t call_unit_material_count(PassUnit& unit) { return unit.material_set ? unit.material_set->material_count : 0; }
int32_t pass_unit_material_count(PassUnit& unit) { return call_unit_material_count(unit); }
/// vfunc +0x238 (unit, m, flag, view): the hand-over's w0 of model_cascade_mask_build's call (flag 0, view 0)
uint32_t call_unit_material_view_flag(PassUnit&, int32_t material, int32_t flag, int32_t view) {
    if (!g_cascade || flag != 0 || view != 0 || material < 0 || (size_t)material >= g_cascade->materials.size()) return unreached(), 0;
    return g_cascade->materials[(size_t)material].view_flag0;
}
/// The shapes' vfunc +0x40 is the default (inlined): not reached
void call_shape_sphere_get(uint64_t, PassShape&, float*) { unreached(); }
/// vfunc +0x190 (unit, m, view) or its inlined default: the hand-over's result (taken at the join 0x8051f8e0). (The
/// unit's fn is set to kViewParamHandedOver so the port calls this hook instead of reading the shading's parameter)
constexpr uint64_t kViewParamHandedOver = 1;
float call_unit_view_param(uint64_t, PassUnit& unit, int32_t material, int32_t view) {
    const size_t vc = unit.material_set ? unit.material_set->view_count : 0;
    const size_t i = (size_t)material * vc + (size_t)view;
    if (!g_cascade || material < 0 || view < 0 || i >= g_cascade->view_params.size()) return unreached(), 0.0f;
    return g_cascade->view_params[i];
}
/// vfuncs +0x1e8 / +0x1f0: the ModelUnit defaults (h[unit+0xf4], [[unit+0x158] + 8 i])
int32_t call_unit_shape_count(uint64_t, PassUnit& unit) { return unit.shape_count; }
PassShape* call_unit_shape_get(uint64_t, PassUnit& unit, int32_t i) { return unit.shapes[i]; }
/// [[unit]+0](unit, g_84ca3050): the unit is a ModelUnit
PassUnit* pass_unit_model_cast(PassUnit& unit) { return &unit; }
/// f_805203f0 / the material parameters: not reached (units with the info flags' bit 15 are left out)
void model_material_fade_set(PassUnit&, int32_t, uint32_t, float) { unreached(); }
int32_t unit_material_count(const ModelUnit&) { return unreached(), 0; }
int32_t unit_material_param_index(const ModelUnit&, int32_t, uint64_t) { return unreached(), -1; }
void call_unit_material_param_set(uint64_t, float, ModelUnit&, int32_t, int32_t) { unreached(); }
/// vfunc +0x2e0 (instance_setup_tail's deform view parameters, not run here): not reached
void model_view_param_changed(ModelUnitSetup&, int32_t, uint64_t, int32_t) { unreached(); }

}  // namespace hr::port::model

namespace hr {

namespace pm = port::model;

namespace {

/// One unit's engine objects, built from the bfres model and the hand-over
struct UnitGraph {
    std::vector<pm::ShapeLodMesh> lods;   // (all shapes' LOD meshes, sliced per shape)
    std::vector<pm::ShapeFile> files;
    std::vector<pm::ShapeResourceObject> resources;
    std::vector<pm::UnitShapeEntry> entries;
    std::vector<pm::ShapeItemObject> items;
    std::vector<pm::ShapeItemObject*> item_ptrs;
    std::vector<pm::MaterialResource> material_res;
    std::vector<pm::MaterialResourceHolder> holders;
    std::vector<pm::UnitMaterial> materials;
    std::vector<pm::ModelInfoRecord> records;
    pm::ModelInfo info;
    pm::ModelUnitSetup unit;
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
        pm::ShapeFile& f = g.files[k];
        f.lods = sh.meshes.empty() ? nullptr : &g.lods[at];
        for (const Mesh& me : sh.meshes) {
            pm::ShapeLodMesh& l = g.lods[at++];
            l.primitive = me.primitive, l.unk_2c = me.index_count, l.submesh_count = (uint16_t)me.submeshes.size();
        }
        f.resource = &g.resources[k];
        f.index = (uint16_t)k, f.material_index = sh.material;
        f.skinned = sh.skin_count;               // (FSHP +0x5a)
        f.lod_count = (uint8_t)sh.meshes.size();   // (FSHP +0x5b: the mesh count)
        g.resources[k].fshp = &f;
        g.entries[k].shape = &f;
        g.entries[k].path_bit_2 = k < s.entry_0d.size() ? s.entry_0d[k] : 0;
        pm::ShapeItemObject& it = g.items[k];
        it.model = &g.unit, it.shape_index = (uint16_t)k, it.material_index = sh.material, it.shape = &g.resources[k];
        g.item_ptrs[k] = &it;
    }
    // (the materials and the shading model each draws with: the option source)
    const size_t nm = r.materials.size();
    g.material_res.resize(nm), g.holders.resize(nm), g.materials.resize(nm);
    for (size_t i = 0; i < nm; i++) {
        g.holders[i].option_source = &g.material_res[i];
        g.materials[i].resource = &g.holders[i];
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
    g.info.record_count = (uint32_t)s.record_flags.size(), g.info.records = g.records.data();
    g.unit.shape_count = (uint16_t)n;
    g.unit.shape_entries = g.entries.data();
    g.unit.materials = g.materials.data();
    g.unit.items = g.item_ptrs.data();
    return true;
}

/// Step 3's counts over the units
struct CascadeTally {
    const char* what = "port";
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

/// Step 3, model_instance_setup's block 4 and f_80513080 (instance_setup_cascade_masks, model_instance_setup_finish) on
/// the unit's material set as handed over at 0x80515028; checked against view 0's e+4 / e+5 / e+8 per shape item as
/// cull_cpu_shapes read them (Instance::shape_e4 / cascade_e5 / shape_e8)
void run_cascade_step(const SceneInputs::ModelSetupInputs& s, const SceneInputs::ModelSetupInputs::CascadeSetup& c, const Instance& inst,
                      UnitGraph& g, long long present, CascadeTally& t) {
    const size_t nm = c.materials.size(), vc = c.view_count, ns = g.items.size();
    if (c.views.size() != nm * vc || c.view_params.size() != nm * vc || c.item_22.size() != ns || c.shape_spheres.size() < 4 * ns) {
        t.left["the hand-over's material, view or shape counts disagree"]++;
        return;
    }
    if (c.info_flags & pm::kInfoShadowAlphaBit) {   // (the material fades and p_shadow_alpha: not adapted)
        t.left["info flags bit 15 (p_shadow_alpha)"]++;
        return;
    }
    if (vc == 0) {
        t.left["no views"]++;
        return;
    }
    // (the view parameters as model_shape_pass_bits_build had them: a material without them leaves the unit out)
    for (size_t k = 0; k < nm; k++)
        if (!c.materials[k].view_params_given) {
            t.left["a material's view parameters not handed over"]++;
            return;
        }
    // (every shape's material resource (PassShape +0x70, the port reads it as the engine does) from its material index:
    // a shape whose material the hand-over does not hold leaves the unit out)
    for (size_t k = 0; k < ns; k++)
        if (g.items[k].material_index >= nm) {
            t.left["a shape's material index past the handed-over materials"]++;
            return;
        }
    pm::PassMaterialSet set;
    std::vector<pm::MaterialSetEntry> mats(nm);
    std::vector<pm::MaterialViewEntry> views(nm * vc);
    std::vector<uint8_t> caches(vc * pm::kViewCacheStride, 0);
    for (size_t k = 0; k < nm; k++) {
        const auto& m = c.materials[k];
        mats[k].state = m.state, mats[k].flags = m.flags, mats[k].pass_bits = m.pass_bits, mats[k].pass_flags = m.pass_flags;
        mats[k].state_class = m.state_class, mats[k].cascade_mask = m.cascade_mask;
    }
    for (size_t i = 0; i < views.size(); i++) {
        views[i].flags = c.views[i].flags, views[i].pass_bits = c.views[i].pass_bits;
        views[i].draw_flags = c.views[i].draw_flags, views[i].cast_bits = c.views[i].cast_bits;
    }
    set.view_caches = caches.data(), set.materials = mats.data(), set.views = views.data();
    set.material_count = (uint16_t)nm, set.view_count = (uint8_t)vc, set.flags = c.set_flags;
    set.cascade_mask_any = c.cascade_mask_any;   // (b[set+0x30], the materials' cascade masks' OR, as at the setup)

    pm::ShadowQuality q;
    q.unk_20 = c.q_unk_20, q.flags = c.q_flags, q.flags_8a = c.q_flags_8a;
    std::memcpy(q.min_extent, c.q_min_extent, sizeof q.min_extent), std::memcpy(q.min_ratio, c.q_min_ratio, sizeof q.min_ratio);

    // (the info object's per-material options: their shadow words are the info records' flags (Q+0x18 + 0xc i + 8))
    std::vector<pm::MaterialOptions> opts(std::max<size_t>(s.record_flags.size(), 1));
    for (size_t i = 0; i < s.record_flags.size(); i++) opts[i].shadow = s.record_flags[i];
    pm::UnitInfo info;
    info.option_count = (uint32_t)s.record_flags.size(), info.options = opts.data(), info.flags = c.info_flags;

    // (the shape records' world spheres: x, y, z at +0, r at +0x10)
    std::vector<std::array<float, 5>> spheres(ns);
    std::vector<pm::ShapeRecord> records(ns);
    for (size_t k = 0; k < ns; k++) {
        spheres[k] = {c.shape_spheres[4 * k], c.shape_spheres[4 * k + 1], c.shape_spheres[4 * k + 2], 0.0f, c.shape_spheres[4 * k + 3]};
        records[k].world_sphere = spheres[k].data();
    }
    std::vector<pm::MaterialResource> res(nm);
    for (size_t k = 0; k < nm; k++) {
        res[k].unk_15b = c.materials[k].res_15b;
        // (the option source: the same file material as the step 1 objects)
        if (k < g.material_res.size()) {
            const auto o = g_material_options.find(&g.material_res[k]);
            if (o != g_material_options.end()) g_material_options[&res[k]] = o->second;
        }
    }
    pm::PassUnit unit;
    std::vector<pm::PassShape> shapes(ns);
    std::vector<pm::PassShape*> shape_ptrs(ns);
    for (size_t k = 0; k < ns; k++) {
        const pm::ShapeItemObject& it = g.items[k];
        shapes[k].unit = &unit, shapes[k].record = it.shape_index, shapes[k].material = it.material_index, shapes[k].flags = c.item_22[k];
        shapes[k].material_resource = it.material_index < nm ? &res[it.material_index] : nullptr;
        shape_ptrs[k] = &shapes[k];
    }
    unit.view_param_fn = pm::kViewParamHandedOver;
    unit.material_set = &set;
    unit.sphere_override = c.sphere_override ? c.override_sphere : nullptr;
    unit.info = &info;
    unit.shape_count = (uint16_t)ns, unit.shape_records = records.data(), unit.shapes = shape_ptrs.data();

    pm::InstanceSetupTailInputs tin;
    tin.cascade_masks = c.env_cascades, tin.quality = &q, tin.box = c.box;
    pm::ModelUnit mu;
    pm::g_unreached = false;
    pm::g_cascade = &c;
    pm::instance_setup_cascade_masks(unit, mu, tin);
    pm::model_instance_setup_finish(0, unit);
    pm::g_cascade = nullptr;
    if (pm::g_unreached) {
        t.left["a hook the adapter does not provide was called"]++;
        return;
    }
    // (the check: every view entry's +4 / +5 / +8 against the setup's own exit values (CascadeSetup::setup_output,
    // f_80513080's exit); the cull's reads come later, after its prepare's rebuild: hr/cull_shapes_port.h checks those)
    if (!c.setup_output_given || c.setup_output.size() != views.size()) {
        t.left["the setup's exit view entries not handed over"]++;
        return;
    }
    (void)inst;
    std::vector<uint32_t> a, e;
    size_t same = 0;
    const size_t n = views.size();
    for (size_t i = 0; i < n; i++) {
        const pm::MaterialViewEntry& v = views[i];
        const SceneInputs::ModelSetupInputs::CascadeSetup::View& o = c.setup_output[i];
        const uint32_t pa[3] = {v.draw_flags, v.cast_bits, v.pass_bits}, pe[3] = {o.draw_flags, o.cast_bits, o.pass_bits};
        same += std::equal(pa, pa + 3, pe);
        a.insert(a.end(), pa, pa + 3), e.insert(e.end(), pe, pe + 3);
    }
    if (!n) {
        t.left["no view entries"]++;
        return;
    }
    t.units++, t.shapes += n, t.shapes_equal += same;
    t.equal += same == n;
    if (same != n && t.logged < 5) {
        t.logged++;
        char item[200];
        std::snprintf(item, sizeof item, "model setup cascade masks and pass bits (e+4, e+5, e+8 per view entry), unit %s (instance %u)",
                      inst.model->name.c_str(), s.instance);
        port_check(item, present, a.data(), a.size() * 4, e.data(), e.size() * 4);
    }
}


/// Step 3 on libs: gsys::BuildModelCascadeMask and gsys::BuildModelShapePassBits (libs/src/gsys/gsys_ModelUnit.cpp)
/// with instance_setup_cascade_masks' and model_instance_setup_finish's glue around them, on libs' copies of the same
/// hand-over, checked against the same exit view entries. The view parameters are handed over per material and view:
/// each material gets a value store with one parameter of 20 words (type 0x1b), the view's word at the view's index.
void run_cascade_step_libs(const SceneInputs::ModelSetupInputs& s, const SceneInputs::ModelSetupInputs::CascadeSetup& c,
                           const Instance& inst, UnitGraph& g, long long present, CascadeTally& t) {
    const size_t nm = c.materials.size(), vc = c.view_count, ns = g.items.size();
    if (c.views.size() != nm * vc || c.view_params.size() != nm * vc || c.item_22.size() != ns || c.shape_spheres.size() < 4 * ns) {
        t.left["the hand-over's material, view or shape counts disagree"]++;
        return;
    }
    if (c.info_flags & pm::kInfoShadowAlphaBit) {
        t.left["info flags bit 15 (p_shadow_alpha)"]++;
        return;
    }
    constexpr uint32_t kViewParamType = 0x1b;   // 80 bytes: 20 views
    if (vc == 0 || vc > gsys::GetParamTypeSize(kViewParamType) / 4) {
        t.left["no views, or more than a view parameter holds"]++;
        return;
    }
    for (size_t k = 0; k < ns; k++)
        if (g.items[k].material_index >= nm) {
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
    gsys::ShadingParamCache cache;
    cache.viewParam = 0;
    gsys::MaterialParamRecord record;
    record.valueOffset = 0;
    record.type = kViewParamType;
    gsys::MaterialParamTable table;
    table.pRecords = &record;
    const gsys::MaterialParamTable* pTable = &table;
    gsys::MaterialShading shading;
    shading.ppTable = &pTable;
    shading.pParams = &cache;
    std::vector<gsys::Material> materials(nm);
    std::vector<std::array<float, 20>> values(nm);
    for (size_t k = 0; k < nm; k++) {
        values[k].fill(0.0f);
        for (size_t v = 0; v < vc; v++) values[k][v] = c.view_params[k * vc + v];
        materials[k].pShading = &shading;
        materials[k].pValues = reinterpret_cast<uint8_t*>(values[k].data());
    }

    gsys::ShadowQuality q;
    q.unk20 = c.q_unk_20;
    q.flags = c.q_flags;
    q.flags8a = c.q_flags_8a;
    std::memcpy(q.minExtent, c.q_min_extent, sizeof q.minExtent);
    std::memcpy(q.minRatio, c.q_min_ratio, sizeof q.minRatio);
    std::vector<gsys::MaterialOptions> opts(std::max<size_t>(s.record_flags.size(), 1));
    for (size_t i = 0; i < s.record_flags.size(); i++) opts[i].shadow = s.record_flags[i];
    gsys::UnitInfo info;
    info.optionCount = (uint32_t)s.record_flags.size();
    info.pOptions = opts.data();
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
            if (o != g_material_options.end()) g_libs_material_options[&res[k]] = o->second;
        }
    }
    gsys::PassUnit unit;
    std::vector<gsys::PassShape> shapes(ns);
    std::vector<gsys::PassShape*> shape_ptrs(ns);
    for (size_t k = 0; k < ns; k++) {
        shapes[k].pUnit = &unit;
        shapes[k].record = g.items[k].shape_index;
        shapes[k].material = g.items[k].material_index;
        shapes[k].flags = c.item_22[k];
        shapes[k].pMaterialResource = &res[g.items[k].material_index];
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
    g_libs_material_options.clear();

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
    CascadeTally cascade_tally, cascade_now_tally, cascade_libs_tally;
    cascade_libs_tally.what = "libs";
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
        // (step 2, model_unit_init's tail (model_unit_items_finish 0x8051cd30): the items' kSubmeshesA / kViewList /
        // kRecord1b and the unit's kSubmeshPaths, from the init record's +0x1a / +0x1b)
        pm::ModelInitRecord rec;
        rec.view_lists = s.view_lists, rec.unk_1b = s.unk_1b;
        pm::AllocContext actx;
        pm::g_unreached = false;
        pm::model_unit_items_finish(g.unit, rec, &actx);
        if (pm::g_unreached) {
            left["a hook the adapter does not provide was called"]++;
            continue;
        }
        // (step 1, model_instance_setup after it: the occluder fragment; model x19 and the unit x25 are the same object)
        pm::InstanceSetupContext ctx;
        ctx.unk_190 = s.setup_190;
        pm::instance_setup_occluder_flags(ctx, g.unit, g.unit, g.info, s.record_bit9_set ? 1u : 0u);
        ModelSetupResult res;
        res.instance = s.instance;
        if (s.cascade.given) run_cascade_step(s, s.cascade, inst, g, present, cascade_tally);
        if (s.cascade.given) run_cascade_step_libs(s, s.cascade, inst, g, present, cascade_libs_tally);
        // (a diagnostic, HR_CASCADE_NOW: the same step on the inputs re-read at the compared present)
        if (s.cascade_now.given && now_diag) run_cascade_step(s, s.cascade_now, inst, g, present, cascade_now_tally);
        for (const pm::ShapeItemObject& it : g.items) res.path_flags.push_back(it.path_flags);
        res.unit_2fc = g.unit.unit_flags;
        g_material_options.clear();

        // (the check: per shape with a handed-over item, the bits these steps own (0xc1, 0x2, 0x200); the unit's bits 7
        // and 10)
        constexpr uint32_t kItemBits = pm::ItemPathFlag::kOccluderSubmeshes | pm::ItemPathFlag::kViewList | pm::ItemPathFlag::kRecord1b;
        constexpr uint16_t kUnitBits = pm::UnitFlag::kCellOffsetOff | pm::UnitFlag::kSubmeshPaths;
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
    cascade_libs_tally.log(present);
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
