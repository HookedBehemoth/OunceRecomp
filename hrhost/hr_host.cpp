// hr in the game's process (docs/graphics/hr-in-process.md): the renderer library (hr/) set up beside the game's own
// renderer: its own Vulkan device, the game's RomFS through hr's assets, the prepared texture store and hr's
// translation cache. The model mirror's entries (hr_host.h) forward what game logic did to its models to hr::Mirror.
#include "../hr/anim_pose.h"
#include "../hr/model_anim.h"
#include "nn/g3d/g3d_AnimObj.h"
#include "nn/g3d/g3d_SkeletonObj.h"
#include "hr_host.h"

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <string>

#include "hr/assets.h"
#include "hr/bfsha.h"
#include "hr/gpu.h"
#include "hr/mirror.h"
#include "hr/translate.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_LayerList.h"
#include "engine_blocks.h"
#include "nvn/nvn_Procs.h"
#include "../hr/world_env_port.h"
#include "mirror_draw.h"

#define HR_HOST_EXPORT extern "C" __attribute__((visibility("default")))

// (the executable's functions the module calls: weak, bound to its exports when the module is opened, hr_host.h)
#define HR_HOST_IMPORT_(ret, name, params, args) extern "C" __attribute__((weak)) ret name params;
HR_HOST_EXE_IMPORTS(HR_HOST_IMPORT_)

namespace {

hr_host_args g_args{};
std::atomic<int> g_state{0};   // (0 not started, 1 initialising, 2 up, -1 failed)
// (kept for the process's life: the run ends with _exit, as the game's renderer does, so nothing is torn down)
hr::Assets* g_assets = nullptr;
hr::Device* g_dev = nullptr;

void logf(const char* fmt, ...) {
    char line[1024];
    std::va_list a;
    va_start(a, fmt);
    std::vsnprintf(line, sizeof line, fmt, a);
    va_end(a);
    if (g_args.log) g_args.log(line);
}

int fail(const std::string& what, const std::string& why) {
    logf("hr host: %s: %s", what.c_str(), why.c_str());
    g_state = -1;
    return 1;
}

}  // namespace

namespace {
hr::Mirror g_mirror;
hr::ModelAnims g_model_anims;
}  // namespace

HR_HOST_EXPORT int hr_host_init(const hr_host_args* args) {
    if (!args || args->size != sizeof(hr_host_args)) return 1;
    int expected = 0;
    if (!g_state.compare_exchange_strong(expected, 1)) return 1;
    g_args = *args;
    if (!g_args.log) g_args.log = hr_host_log;   // (the executable's log, a weak import: null outside a game)
    std::string error;
    g_assets = new hr::Assets;
    g_assets->cache_dir = g_args.cache ? g_args.cache : "";
    hr::set_translation_cache(g_assets->cache_dir.empty() ? std::string() : g_assets->cache_dir + "/spirv");
    if (!g_assets->open(g_args.romfs ? g_args.romfs : "", g_args.store ? g_args.store : "", error)) return fail("assets", error);
    // (the archive the model programs come from: read from the game's RomFS, kept decompressed in the cache)
    const hr::Bfsha* model = g_assets->archive("Model", error);
    if (!model) return fail("the Model shader archive", error);
    g_dev = new hr::Device;
    if (!g_dev->create({g_args.validate != 0}, error)) return fail("device", error);
    logf("hr host: up: device %s (Vulkan %u.%u), validation %s; RomFS %s; store %s, %u textures; the Model archive, %zu shading models; "
         "cache %s",
         g_dev->props.deviceName, VK_API_VERSION_MAJOR(g_dev->props.apiVersion), VK_API_VERSION_MINOR(g_dev->props.apiVersion),
         g_args.validate ? "on" : "off", g_args.romfs, g_args.store, g_assets->store.count(), model->models.size(),
         g_assets->cache_dir.c_str());
    if (g_args.mirror_draw) {   // (hr draws what the mirror holds: mirror_draw.h)
        if (!hrhost::mirror_draw_start(*g_dev, *g_assets, g_mirror, g_args.log, error)) return fail("mirror draw", error);
        hrhost::mirror_draw_set_quit(g_args.quit);
        g_mirror.on_model_named([](uint64_t, const std::string& file) { hrhost::mirror_draw_model(file); });
    }
    g_state = 2;
    return 0;
}

// ---- the model mirror (hr/mirror.h): hrhost only forwards; the mirror is hr's
namespace {
void (*g_mirror_log)(const char*) = nullptr;
void mirror_line(const char* s) {
    if (g_mirror_log) g_mirror_log(s);
}
}  // namespace

HR_HOST_EXPORT void hr_host_mirror_log(void (*log)(const char*)) { g_mirror_log = log; }
HR_HOST_EXPORT void hr_host_model_created(uint64_t model) { g_mirror.model_created(model); }
HR_HOST_EXPORT void hr_host_model_destroyed(uint64_t model) {
    g_model_anims.model_destroyed(model);
    g_mirror.model_destroyed(model);
}
HR_HOST_EXPORT void hr_host_model_grouped(uint64_t group, uint64_t model, int owned, const char* name, uint64_t impl) {
    g_mirror.model_grouped(group, model, owned != 0, name, impl);
}
HR_HOST_EXPORT void hr_host_group_shown(uint64_t group, uint64_t scene) { g_mirror.group_shown(group, scene); }
HR_HOST_EXPORT void hr_host_group_destroyed(uint64_t group) { g_mirror.group_destroyed(group); }
HR_HOST_EXPORT void hr_host_group_cleared(uint64_t group) { g_mirror.group_cleared(group); }
HR_HOST_EXPORT uint32_t hr_host_shown_groups(uint64_t* out, uint32_t cap) {
    const std::vector<uint64_t> v = g_mirror.shown_groups();
    for (size_t i = 0; i < v.size() && i < cap; i++) out[i] = v[i];
    return (uint32_t)v.size();
}
HR_HOST_EXPORT void hr_host_model_call(uint64_t model, uint32_t slot, uint32_t a, uint32_t b, uint64_t other, const float* values,
                        uint32_t nvalues) {
    hr::MirrorCall c;
    c.slot = slot, c.a = a, c.b = b, c.other = other;
    c.nvalues = std::min<uint32_t>(nvalues, 15);
    if (values) std::copy(values, values + c.nvalues, c.values);
    switch (slot) {
    case hr::kBoneVisible: g_model_anims.set_bone_visible(model, a, b & 1); break;
    case hr::kShapeVisible: g_model_anims.set_material_visible(model, a, b & 1); break;
    case hr::kMaterialReset: g_model_anims.reset_material(model, a); break;
    default: break;
    }
    g_mirror.model_call(model, c);
}
HR_HOST_EXPORT void hr_host_check_begin(void) { g_mirror.check_begin(); }
HR_HOST_EXPORT void hr_host_check_bone(uint64_t model, uint32_t bone, const float rows[12], const float scale[3], uint32_t flags) {
    g_mirror.check_bone(model, bone, rows, scale, flags);
}
HR_HOST_EXPORT void hr_host_check_visibility(uint64_t model, const uint32_t* bone_bits, uint32_t nbone_words, const uint32_t* shape_bits,
                              uint32_t nshape_words) {
    g_mirror.check_visibility(model, bone_bits, nbone_words, shape_bits, nshape_words);
}

HR_HOST_EXPORT void hr_host_instance(uint64_t model, uint64_t record, const float rows[12], const float scale[3], uint32_t flags) {
    g_mirror.instance(model, record, rows, scale, (uint16_t)flags);
}
HR_HOST_EXPORT void hr_host_instances_commit(uint64_t model) { g_mirror.instances_commit(model); }

HR_HOST_EXPORT void hr_host_camera_view(uint64_t camera, uint64_t view_object, const float rows[12], const float eye[3],
                                        const float at[3], const float up[3]) {
    g_mirror.camera_view(camera, view_object, rows, eye, at, up);
}
HR_HOST_EXPORT void hr_host_camera_projection(uint64_t camera, uint64_t projection_object, float near_, float far_, float fovy,
                                              float aspect, const float offset[2]) {
    g_mirror.camera_projection(camera, projection_object, near_, far_, fovy, aspect, offset);
}
HR_HOST_EXPORT void hr_host_check_camera(uint64_t view_object, const float rows[12], uint64_t projection_object, const float params[6]) {
    g_mirror.check_camera(view_object, rows, projection_object, params);
}
HR_HOST_EXPORT void hr_host_camera_bind(uint64_t layer, uint32_t index, uint64_t view_object, uint64_t projection_object, uint32_t slot) {
    g_mirror.camera_bind(layer, index, view_object, projection_object, slot);
}
HR_HOST_EXPORT void hr_host_env_set(uint64_t scene, int main, const char* name, uint32_t set, uint32_t data_set) {
    g_mirror.env_set(scene, main != 0, name ? name : "", set, data_set);
}
HR_HOST_EXPORT void hr_host_env_palette(const uint32_t* value_index, const float* values, uint32_t n_values, const uint32_t* color_index,
                                        const float* colors, uint32_t n_colors, uint32_t flags, const float* words, uint32_t n_words) {
    g_mirror.env_palette(value_index, values, n_values, color_index, colors, n_colors, flags, words, n_words);
}
HR_HOST_EXPORT void hr_host_world_param(const char* name) { g_mirror.world_param(name ? name : ""); }
HR_HOST_EXPORT void hr_host_probe_folder(const char* path) { g_mirror.probe_folder(path ? path : ""); }
HR_HOST_EXPORT void hr_host_shape_param(uint64_t unit, uint32_t index, const uint32_t* words) { g_mirror.shape_param(unit, index, words); }
HR_HOST_EXPORT void hr_host_probe_point(uint32_t slot, const float* point) { g_mirror.probe_point(slot, point); }
HR_HOST_EXPORT void hr_host_instance_bake(uint64_t record, uint32_t index, uint32_t w0, uint32_t w1) { g_mirror.instance_bake(record, index, w0, w1); }
HR_HOST_EXPORT void hr_host_instance_probe(uint64_t instance, uint32_t slot) { g_mirror.instance_probe(instance, slot); }
static std::mutex g_hidden_boxes_lock;
static hr_host_hidden_boxes g_hidden_boxes_last, g_hidden_boxes_in;
static hr_host_hidden_boxes_result g_hidden_boxes_result;
static bool g_hidden_boxes_have_last, g_hidden_boxes_have;
HR_HOST_EXPORT void hr_host_hidden_boxes_input(const hr_host_hidden_boxes* in) {
    std::lock_guard<std::mutex> l(g_hidden_boxes_lock);
    g_hidden_boxes_last = *in, g_hidden_boxes_have_last = true;
}
HR_HOST_EXPORT void hr_host_hidden_boxes_check(const hr_host_hidden_boxes_result* r) {
    std::lock_guard<std::mutex> l(g_hidden_boxes_lock);
    if (!g_hidden_boxes_have_last) return;
    g_hidden_boxes_in = g_hidden_boxes_last, g_hidden_boxes_result = *r, g_hidden_boxes_have = true;
    g_hidden_boxes_have_last = false;
}
bool hrhost::mirror_hidden_boxes(hr_host_hidden_boxes& in, hr_host_hidden_boxes_result& r) {
    std::lock_guard<std::mutex> l(g_hidden_boxes_lock);
    if (g_hidden_boxes_have) in = g_hidden_boxes_in, r = g_hidden_boxes_result;
    return g_hidden_boxes_have;
}
HR_HOST_EXPORT void hr_host_bake_option(uint32_t row, const char* name, uint32_t enabled) { g_mirror.bake_option(row, name ? name : "", enabled); }
HR_HOST_EXPORT void hr_host_bake_key(uint64_t owner, int kind, uint64_t guid, uint32_t check) { g_mirror.bake_key(owner, kind, guid, check); }
HR_HOST_EXPORT void hr_host_stream_position(uint32_t which, const float* p) { g_mirror.stream_position(which, p); }
HR_HOST_EXPORT void hr_host_material_param(uint64_t unit, uint32_t material, uint32_t param, const uint8_t* bytes, uint32_t size) {
    if (param != ~0u) {
        g_model_anims.set_param(unit, material, param, bytes, size);
        g_mirror.material_param(unit, material, param, bytes, size);
        return;
    }
    // (the unit's whole value store; the animated parameters' values are hr's own)
    std::vector<uint8_t> store(bytes, bytes + size);
    g_model_anims.overlay_params(unit, material, store);
    g_mirror.material_param(unit, material, param, store.data(), size);
}
HR_HOST_EXPORT void hr_host_apply_material_anim(uint64_t unit, uint64_t anim, float weight) {
    g_model_anims.apply(unit, *reinterpret_cast<const nn::g3d::MaterialAnimObj*>(anim), weight);
    static std::atomic<uint64_t> calls{0};
    if (++calls % 1000 == 0) hr_host_log(g_model_anims.report().c_str());
}
HR_HOST_EXPORT void hr_host_check_applied_anim(void) { g_model_anims.check_applied(); }
HR_HOST_EXPORT void hr_host_apply_bone_visibility_anim(uint64_t unit, uint64_t anim) {
    g_model_anims.apply(unit, *reinterpret_cast<const nn::g3d::BoneVisibilityAnimObj*>(anim));
}
HR_HOST_EXPORT void hr_host_unit_seed(uint64_t unit, float seed) { g_mirror.unit_seed(unit, seed); }
HR_HOST_EXPORT void hr_host_instance_seed(uint64_t record, float seed) { g_mirror.instance_seed(record, seed); }
HR_HOST_EXPORT void hr_host_model_cull_flags(uint64_t model, uint32_t flags) { g_mirror.model_cull_flags(model, flags); }
HR_HOST_EXPORT void hr_host_model_sphere(uint64_t model, const float* sphere) { g_mirror.model_sphere(model, sphere); }
HR_HOST_EXPORT void hr_host_model_shape_flags(uint64_t model, uint32_t unit_2fc, uint32_t count, const uint32_t* pairs) {
    g_mirror.model_shape_flags(model, unit_2fc, count, pairs);
}
HR_HOST_EXPORT void hr_host_engine_block(uint32_t bank, long long present, const uint8_t* bytes, uint32_t size) {
    if (bank == EB_GUEST_DELTA) return g_mirror.guest_delta(present, bytes, size);   // (applied to the copy, not held per present)
    if (bank == EB_WORLD_ENV_IN) {   // (run here, on the game's thread: every frame in its order)
        hr::MirrorEnv env = g_mirror.env();
        if (hr::world_env_port_frame(bytes, size, present, env)) g_mirror.env_computed(env);
        return;
    }
    g_mirror.engine_block(bank, present, bytes, size);
}
HR_HOST_EXPORT void hr_host_spine_procs(const spine_nvn* procs) {
    nvn::Procs table;
    table.CommandBufferCallCommands = procs->call_commands;
    nvn::SetProcs(table);
}
HR_HOST_EXPORT void hr_host_spine_layer_lists_call(void* holder, const void* lists, int32_t count) {
    agl::lyr::CallLayerLists(*static_cast<agl::JobHolder*>(holder), static_cast<const agl::lyr::LayerList* const*>(lists), count);
}
HR_HOST_EXPORT void hr_host_player_wind(const float* words) { g_mirror.player_wind(words); }
HR_HOST_EXPORT void hr_host_scene_clocks(const uint8_t* bytes) { g_mirror.scene_clocks(bytes); }
HR_HOST_EXPORT void hr_host_foliage_scene(const char* a, const char* b, const char* c, uint32_t kind_bits) {
    const std::string n[3] = {a ? a : "", b ? b : "", c ? c : ""};
    g_mirror.foliage_scene(n, kind_bits);
}
HR_HOST_EXPORT void hr_host_foliage_frame(const float* wind, float step, const uint8_t* flags) { g_mirror.foliage_frame(wind, step, flags); }

HR_HOST_EXPORT void hr_host_resource_model(uint64_t res_model, const char* file_name, const char* model_name) {
    g_mirror.resource_model(res_model, file_name ? file_name : "", model_name ? model_name : "");
}
HR_HOST_EXPORT void hr_host_model_resource(uint64_t model, uint64_t res_model) { g_mirror.model_resource(model, res_model); }
HR_HOST_EXPORT void hr_host_unit_lod(uint64_t model, const uint8_t* q, uint64_t owner, uint64_t vtable, const uint32_t* s) {
    hr::MirrorUnitLod u;
    std::memcpy(&u.q34, q + 0x34, 4), std::memcpy(&u.q38, q + 0x38, 4), std::memcpy(&u.q3c, q + 0x3c, 4);
    std::memcpy(&u.q40, q + 0x40, 4), std::memcpy(&u.q44, q + 0x44, 4), std::memcpy(&u.q48, q + 0x48, 4);
    u.q84 = (int8_t)q[0x84], u.kind = q[0x87];
    std::memcpy(&u.q88, q + 0x88, 4);
    hr::MirrorLodOwner o;
    if (owner) {
        o.owner = owner, o.vtable = vtable, o.e20 = s[0], o.e30 = s[1], o.e36 = s[2];
        std::memcpy(&o.d84, s + 3, 4), std::memcpy(&o.d88, s + 4, 4), std::memcpy(&o.d8c, s + 5, 4), std::memcpy(&o.d90, s + 6, 4);
        std::memcpy(&o.s1510, s + 7, 4), std::memcpy(&o.s1514, s + 8, 4), std::memcpy(o.s1518, s + 9, 16);
    }
    g_mirror.unit_lod(model, u, o);
}

HR_HOST_EXPORT void hr_host_unit_lod_coef(uint64_t model, uint32_t q40, uint32_t q44) {
    float a, b;
    std::memcpy(&a, &q40, 4), std::memcpy(&b, &q44, 4);
    g_mirror.unit_lod_coef(model, a, b);
}

HR_HOST_EXPORT void hr_host_unit_info(uint64_t model, uint32_t flags, float display_radius, float half_diagonal) {
    g_mirror.unit_info(model, flags, display_radius, half_diagonal);
}

HR_HOST_EXPORT void hr_host_model_views(uint64_t model, uint32_t views) { g_mirror.model_views(model, views); }
HR_HOST_EXPORT void hr_host_instance_shown(uint64_t record, int shown) { g_mirror.instance_shown(record, shown != 0); }
HR_HOST_EXPORT void hr_host_group_flags(uint64_t group, uint32_t flags) { g_mirror.group_flags(group, (uint8_t)flags); }
HR_HOST_EXPORT void hr_host_group_released(uint64_t group) { g_mirror.group_released(group); }
HR_HOST_EXPORT void hr_host_model_view_bit0(uint64_t model, int on) { g_mirror.model_view_bit0(model, on != 0); }
HR_HOST_EXPORT void hr_host_walk_add(uint64_t group, uint8_t list) { g_mirror.walk_add(group, list); }
HR_HOST_EXPORT void hr_host_walk_frame(void) {
    g_model_anims.next_frame();
    g_mirror.walk_frame();
}
HR_HOST_EXPORT void hr_host_check_walk(uint64_t group, uint8_t list) { g_mirror.check_walk(group, list); }
HR_HOST_EXPORT void hr_host_check_walk_end(void) { g_mirror.check_walk_end(); }
HR_HOST_EXPORT void hr_host_terrain_scene(uint64_t scene, const char* path) { g_mirror.terrain_scene(scene, path ? path : ""); }
HR_HOST_EXPORT void hr_host_terrain_view(uint64_t scene, uint32_t view, float lod_scale) { g_mirror.terrain_view(scene, view, lod_scale); }
HR_HOST_EXPORT void hr_host_terrain_centre_set(uint64_t scene, uint64_t entry, const float* centre) { g_mirror.terrain_centre_set(scene, entry, centre); }
HR_HOST_EXPORT void hr_host_terrain_centre_take(uint64_t scene, uint64_t entry) { g_mirror.terrain_centre_take(scene, entry); }
HR_HOST_EXPORT void hr_host_terrain_scene_placed(uint64_t scene, const float* o, const char* bake_variant) { g_mirror.terrain_scene_placed(scene, o, bake_variant); }
HR_HOST_EXPORT void hr_host_terrain_scene_unload(uint64_t scene) { g_mirror.terrain_scene_unload(scene); }

HR_HOST_EXPORT void hr_host_model_skeleton(uint64_t model, uint64_t skeleton) { g_mirror.model_skeleton(model, skeleton); }
HR_HOST_EXPORT void hr_host_pose_record(uint64_t skeleton, uint32_t bone, uint32_t flags, const float rows[12], const float scale[3]) {
    g_mirror.pose_record(skeleton, bone, flags, rows, scale);
}
static hr::AnimPoses g_poses;
static hr::AnimPoses::Record pose_record_of(uint64_t skeleton) {
    return [skeleton](uint32_t bone, const nn::g3d::BoneBillboardState& s) {
        const float rows[12] = {s.rotation[0].x, s.rotation[1].x, s.rotation[2].x, s.translation.x,
                                s.rotation[0].y, s.rotation[1].y, s.rotation[2].y, s.translation.y,
                                s.rotation[0].z, s.rotation[1].z, s.rotation[2].z, s.translation.z};
        const float scale[3] = {s.scale.x, s.scale.y, s.scale.z};
        g_mirror.pose_record(skeleton, bone, s.flags, rows, scale);
    };
}
static void pose_report() {
    static std::atomic<uint64_t> calls{0};
    if (++calls % 1000 == 0) hr_host_log(g_poses.report().c_str());
}
HR_HOST_EXPORT int hr_host_pose_anim(uint64_t anim, uint64_t skeleton) {
    const bool ok = g_poses.compute(*reinterpret_cast<const nn::g3d::SkeletalAnimObj*>(anim),
                                    *reinterpret_cast<const nn::g3d::SkeletonObj*>(skeleton), pose_record_of(skeleton));
    pose_report();
    return ok;
}
HR_HOST_EXPORT void hr_host_pose_bind(uint64_t anim, uint64_t made_for) {
    g_poses.bind(*reinterpret_cast<const nn::g3d::SkeletalAnimObj*>(anim), reinterpret_cast<const nn::g3d::ResSkeleton*>(made_for));
}
HR_HOST_EXPORT void hr_host_pose_callback(uint64_t anim) { g_poses.callback(*reinterpret_cast<const nn::g3d::SkeletalAnimObj*>(anim)); }
static const nn::g3d::SkeletalAnimBlender& blender_of(uint64_t blender) { return *reinterpret_cast<const nn::g3d::SkeletalAnimBlender*>(blender); }
HR_HOST_EXPORT void hr_host_blend_clear(uint64_t blender) { g_poses.blend_clear(blender_of(blender)); }
HR_HOST_EXPORT void hr_host_blend_begin(uint64_t blender, uint32_t is_difference, uint32_t rotation_blend) {
    g_poses.blend_begin(blender_of(blender), is_difference != 0, rotation_blend);
}
HR_HOST_EXPORT void hr_host_blend_add(uint64_t blender, float weight, uint64_t anim, uint64_t reference) {
    g_poses.blend_add(blender_of(blender), weight, *reinterpret_cast<const nn::g3d::SkeletalAnimObj*>(anim),
                      reinterpret_cast<const nn::g3d::SkeletalAnimObj*>(reference));
}
HR_HOST_EXPORT void hr_host_blend_weight(int32_t bone, float weight) { g_poses.blend_weight(bone, weight); }
HR_HOST_EXPORT void hr_host_blend_end(uint64_t blender) { g_poses.blend_end(blender_of(blender)); }
HR_HOST_EXPORT void hr_host_blend_callback(uint64_t blender) { g_poses.blend_callback(blender_of(blender)); }
HR_HOST_EXPORT void hr_host_blend_apply(uint64_t blender) { g_poses.blend_apply(blender_of(blender)); }
HR_HOST_EXPORT int hr_host_blend_result(uint64_t blender, uint64_t skeleton) {
    const bool ok = g_poses.blend_result(blender_of(blender), *reinterpret_cast<const nn::g3d::SkeletonObj*>(skeleton), pose_record_of(skeleton));
    pose_report();
    return ok;
}
HR_HOST_EXPORT void hr_host_check_bone_world(uint64_t model, uint32_t bone, const float rows[12]) {
    g_mirror.check_bone_world(model, bone, rows);
}

HR_HOST_EXPORT void hr_host_frame_begin(int64_t frame) { g_mirror.frame_begin(frame); }
HR_HOST_EXPORT void hr_host_group_state(const hr_host_group* in) {
    hr::MirrorGroupState g;
    g.id = in->group, g.scene = in->scene, g.custom_placement = in->custom_placement != 0;
    std::copy(in->world, in->world + 12, g.world);
    std::copy(in->scale, in->scale + 3, g.scale);
    g.models.resize(in->nmodels);
    for (uint32_t i = 0; i < in->nmodels; i++) {
        const hr_host_model& s = in->models[i];
        hr::MirrorModel& m = g.models[i];
        m.id = s.model, m.group = in->group, m.name = s.name ? s.name : "", m.impl = s.impl, m.node = s.node;
        m.parent = s.parent, m.parent_bone = s.parent_bone, m.node_flags = s.node_flags, m.scene_id = s.scene_id;
        std::copy(s.shape_bits, s.shape_bits + 4, m.shape_bits);
        std::copy(s.bone_bits, s.bone_bits + 8, m.bone_bits);
        m.unit_flags = s.unit_flags;
        g_model_anims.overlay_visibility(s.model, m.bone_bits, 256, m.shape_bits, 128);
        hr::MirrorLighting::Animated look;
        std::copy(m.shape_bits, m.shape_bits + 4, look.material_bits), std::copy(m.bone_bits, m.bone_bits + 8, look.bone_bits);
        look.textures = g_model_anims.textures(s.model);
        g_mirror.animated(s.model, std::move(look));
        m.placed_by_group = s.placed_by_group != 0, m.instanced = s.instanced != 0, m.instance_slots = s.instance_slots;
        std::copy(s.world.world, s.world.world + 12, m.world.world);
        m.instances.resize(s.ninstances);
        for (uint32_t k = 0; k < s.ninstances; k++) std::copy(s.instances[k].world, s.instances[k].world + 12, m.instances[k].world);
    }
    g_mirror.group_state(std::move(g));
}
HR_HOST_EXPORT void hr_host_frame_end(int dump) {
    g_mirror.frame_end();
    hr_host_log(g_model_anims.report().c_str());
    if (dump) g_mirror.dump(mirror_line);
}
HR_HOST_EXPORT void hr_host_mirror_draw(const char* out_dir, int64_t present) {
    if (g_state.load() == 2 && g_args.mirror_draw) hrhost::mirror_draw_frame(out_dir ? out_dir : ".", present);
}

HR_HOST_EXPORT void hr_host_cmp_config(int64_t present, int64_t every, const char* out_dir) {
    if (g_state.load() == 2 && g_args.mirror_draw) hrhost::mirror_draw_cmp_config(present, every, out_dir ? out_dir : "");
    else if (present >= 0) logf("hr host: the comparator needs hr.mirror_draw (and the host up): off");
}
HR_HOST_EXPORT void hr_host_cmp_game_target(const hr_cmp_target* t) {
    if (g_state.load() == 2 && g_args.mirror_draw) hrhost::mirror_draw_cmp_game_target(t);
}
HR_HOST_EXPORT void hr_host_cmp_game_done(int64_t present) {
    if (g_state.load() == 2 && g_args.mirror_draw) hrhost::mirror_draw_cmp_game_done(present);
}

HR_HOST_EXPORT void hr_host_status(int64_t present) {
    const int st = g_state.load();
    const bool up = st == 2;   // (the device's counters are written only by the validation callback once it is up)
    logf("hr host at present %lld: %s; validation: %u errors, %u warnings%s%s", (long long)present,
         up ? "up" : st == 1 ? "initialising" : st < 0 ? "failed" : "not started", up ? g_dev->validation_errors : 0,
         up ? g_dev->validation_warnings : 0, up && !g_dev->validation_last.empty() ? "; last: " : "",
         up ? g_dev->validation_last.c_str() : "");
}

// ---- the module's table, handed to the executable at load (hr_host.h): the executable looks nothing up by name
namespace {
#define HR_HOST_API_ENTRY_(n) hr_host_##n,
const hr_host_api k_api = {sizeof(hr_host_api), HR_HOST_API(HR_HOST_API_ENTRY_)};
#undef HR_HOST_API_ENTRY_
__attribute__((constructor)) void register_with_executable() {
    if (hr_host_register) hr_host_register(&k_api);   // (a weak import: absent when the module is opened elsewhere)
}
}  // namespace
