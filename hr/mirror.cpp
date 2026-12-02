// The model mirror (mirror.h)
#include "mirror.h"
#include "game/game_PreActorBakes.h"
#include "gsys/gsys_BakeEntry.h"

#include <cmath>
#include <cstring>
#include <algorithm>
#include <cstdio>
#include <set>

namespace hr {

static bool same(const float* a, const float* b, int n) {
    for (int i = 0; i < n; i++)
        if (a[i] != b[i]) return false;
    return true;
}

void Mirror::model_created(uint64_t model) {
    std::lock_guard<std::mutex> l(lock_);
    models_[model] = Model{};   // (a reused handle starts over)
    counts_.created++;
    drop_calls(model);
}

void Mirror::model_destroyed(uint64_t model) {
    std::lock_guard<std::mutex> l(lock_);
    auto it = models_.find(model);
    if (it == models_.end()) return;
    if (auto g = groups_.find(it->second.group); g != groups_.end()) {
        auto& v = g->second.models;
        v.erase(std::remove(v.begin(), v.end(), model), v.end());
    }
    models_.erase(it);
    counts_.destroyed++;
    drop_calls(model);
}

void Mirror::drop_calls(uint64_t model) {
    Shard& s = shard(model);
    std::lock_guard<std::mutex> l(s.lock);
    s.models.erase(model);
}

void Mirror::model_call(uint64_t model, const MirrorCall& c) {
    Shard& s = shard(model);
    std::lock_guard<std::mutex> l(s.lock);
    MirrorCallState& m = s.models[model];
    m.calls[c.slot]++;
    const float* v = c.values;
    switch (c.slot) {
    case kWorld:
        if (c.nvalues < 15) break;
        if (!m.grouped) m.world_before_group++;
        m.has_world = true;
        std::copy(v, v + 12, m.world);
        std::copy(v + 12, v + 15, m.world_scale);
        break;
    case kBoneLocal:
    case kBoneLocalMatrix:
    case kBoneLocalScale: {
        MirrorCallState::Bone& b = m.bones[c.a];
        if (c.slot != kBoneLocalScale && c.nvalues >= 12) b.has_matrix = true, std::copy(v, v + 12, b.matrix);
        if (c.slot == kBoneLocal && c.nvalues >= 15) b.has_scale = true, std::copy(v + 12, v + 15, b.scale);
        if (c.slot == kBoneLocalScale && c.nvalues >= 3) b.has_scale = true, std::copy(v, v + 3, b.scale);
        // (f_835b6280 (+0x50) and f_835b6360 (+0x60) clear bits 24-27 of the record's flags; +0x58 taken the same (I))
        b.flags &= 0xf0ffffffu;
        break;
    }
    case kBoneWorld: {
        MirrorCallState::Bone& b = m.bones[c.a];
        if (c.nvalues >= 12) b.has_world = true, std::copy(v, v + 12, b.world);
        break;
    }
    case kBoneWorldWrite: m.bones[c.a].world_writes++; break;
    case kBoneReset: {
        MirrorCallState::Bone& b = m.bones[c.a];
        b.has_matrix = b.has_scale = false;   // (the bind pose: the resource's, which the calls do not carry)
        b.resets++;
        break;
    }
    case kBoneVisible: m.bone_visible[c.a] = c.b & 1; break;
    case kShapeVisible: m.shape_visible[c.a] = c.b & 1; break;
    case kMaterialVisible: m.material_visible[(uint64_t)c.a << 32 | c.b] = c.nvalues && c.values[0] != 0; break;
    case kMaterialReset:
        for (auto it = m.params.begin(); it != m.params.end();)
            it = (it->first >> 24 & 0xffffff) == c.a ? m.params.erase(it) : std::next(it);
        break;
    case kMaterialCopy: break;   // (the source's parameters: known from its own calls; counted only for now)
    default:
        if (c.slot >= kParamU32 && c.slot <= kParamFloatAt)
            m.params[(uint64_t)c.slot << 48 | (uint64_t)(c.a & 0xffffff) << 24 | (c.b & 0xffffff)].assign(v, v + c.nvalues);
        break;
    }
}

void Mirror::instance(uint64_t model, uint64_t record, const float rows[12], const float scale[3], uint16_t flags) {
    Shard& s = shard(model);
    std::lock_guard<std::mutex> l(s.lock);
    MirrorCallState::Instance i;
    i.record = record, i.flags = flags;
    std::copy(rows, rows + 12, i.world);
    std::copy(scale, scale + 3, i.scale);
    s.models[model].pending.push_back(i);
}

void Mirror::instances_commit(uint64_t model) {
    Shard& s = shard(model);
    std::lock_guard<std::mutex> l(s.lock);
    MirrorCallState& m = s.models[model];
    m.instances.swap(m.pending);
    m.pending.clear();
    m.instance_sets++;
}

void Mirror::camera_view(uint64_t camera, uint64_t view_object, const float rows[12], const float eye[3], const float at[3],
                         const float up[3]) {
    std::lock_guard<std::mutex> l(lock_);
    MirrorCamera& c = cameras_[camera];
    c.view_object = view_object, c.has_view = true, c.view_updates++;
    std::copy(rows, rows + 12, c.view);
    std::copy(eye, eye + 3, c.eye), std::copy(at, at + 3, c.at), std::copy(up, up + 3, c.up);
}

void Mirror::camera_projection(uint64_t camera, uint64_t projection_object, float near_, float far_, float fovy, float aspect,
                               const float offset[2]) {
    std::lock_guard<std::mutex> l(lock_);
    MirrorCamera& c = cameras_[camera];
    c.projection_object = projection_object, c.has_projection = true, c.projection_updates++;
    c.near_ = near_, c.far_ = far_, c.fovy = fovy, c.aspect = aspect, c.offset[0] = offset[0], c.offset[1] = offset[1];
}

bool Mirror::main_camera(MirrorCamera& out) const {
    std::lock_guard<std::mutex> l(lock_);
    // (the V game logic bound to the main layer (index 0; I: the engine's [pipeline+0x5f0] is that entry, which
    // check_camera's bind check confirms per frame); before any bind, the engine's take)
    const auto m = layers_.find(0);
    const uint64_t v = m != layers_.end() ? m->second.view_object : main_view_object_;
    for (const auto& [id, c] : cameras_)
        if (v && c.view_object == v) return out = c, true;
    return false;
}

void Mirror::camera_bind(uint64_t layer, uint32_t index, uint64_t view_object, uint64_t projection_object, uint32_t slot) {
    std::lock_guard<std::mutex> l(lock_);
    Layer& L = layers_[index];
    L.layer = layer, L.view_object = view_object, L.projection_object = projection_object, L.slot = slot, L.binds++;
}

void Mirror::env_set(uint64_t scene, bool main, const std::string& name, uint32_t set, uint32_t data_set) {
    (void)scene, (void)set, (void)data_set;
    std::lock_guard<std::mutex> l(lock_);
    env_set_applies_++;
    if (main) main_env_set_ = name;
}

std::string Mirror::main_env_set() const {
    std::lock_guard<std::mutex> l(lock_);
    return main_env_set_;
}

void Mirror::env_palette(const uint32_t* value_index, const float* values, uint32_t n_values, const uint32_t* color_index,
                         const float* colors, uint32_t n_colors, uint32_t flags, const float* words, uint32_t n_words) {
    std::lock_guard<std::mutex> l(lock_);
    MirrorEnv& e = env_;
    e.have = true, e.applies++;
    for (uint32_t i = 0; i < n_values; i++) e.value[value_index[i]] = values[i];
    for (uint32_t i = 0; i < n_colors; i++)
        for (int k = 0; k < 4; k++) e.color[color_index[i]][k] = colors[4 * i + k];
    e.hemi_link = flags & 1;
    // (the words, in the patch's order: W+0x6b0, +0x6b4, +0x6bc, +0xb2c, +0xb30, +0xb34, +0x8a4, +0x2ec, +0xb5c, the
    // rendering mode)
    float w[10] = {0, 0, 1, 0, 0, 0, 0, 0, 0, 0};
    for (uint32_t i = 0; i < n_words && i < 10; i++) w[i] = words[i];
    e.ev_adapted = w[0], e.ev = w[1], e.exposure_adapted = w[2];
    e.light[0] = w[3], e.light[1] = w[4], e.light[2] = w[5];
    e.min_elevation = w[6], e.weight = w[7];
    e.sky_clock = w[8], e.rendering_mode = (int)w[9];
    // (flags bits 1..4: 0x10 VolumeFogIsEnabled, 0x11 VolumeFogDisableScatterFog, 0x18 / 0x19 VolumeFogEnableFog1 / 2;
    // words 10.. the two sets' 0x74 bytes each: 8 flag bytes, 27 floats)
    VolumeFogPalette& f = e.fog;
    f.enabled = flags >> 1 & 1, f.disable_scatter = flags >> 2 & 1, f.fog_on[0] = flags >> 3 & 1, f.fog_on[1] = flags >> 4 & 1;
    e.have_fog = n_words >= 10 + 2 * 29;
    if (e.have_fog)
        for (int i = 0; i < 2; i++) {
            const uint8_t* b = reinterpret_cast<const uint8_t*>(words + 10 + 29 * i);
            std::memcpy(f.set[i].flag, b, 8), std::memcpy(f.set[i].v, b + 8, sizeof f.set[i].v);
        }
}

void Mirror::env_computed(const MirrorEnv& c) {
    std::lock_guard<std::mutex> l(lock_);
    MirrorEnv e = c;
    e.have = env_.have, e.applies = env_.applies, e.rendering_mode = env_.rendering_mode;
    e.world_param = env_.world_param, e.probe_folder = env_.probe_folder;
    env_ = e;
}

void Mirror::world_param(const std::string& name) {
    std::lock_guard<std::mutex> l(lock_);
    env_.world_param = name;
}

void Mirror::shape_param(uint64_t unit, uint32_t index, const uint32_t words[4]) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    lighting_.shape_param_calls++;
    std::copy(words, words + 4, lighting_.shape_params[unit][index].begin());
    // (shape_bake_words_reset: the unit's file left, or its memory is another model's now)
    if (index != 6 && index != 7 && words[1] == gsys::BakeWords::None && words[2] == gsys::BakeWords::None) lighting_.bake_key_erased += lighting_.unit_bake_key.erase(unit);
}
void Mirror::instance_probe(uint64_t instance, uint32_t slot) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    lighting_.instance_probe_calls++;
    lighting_.instance_probe[instance] = slot;
}
void Mirror::probe_point(uint32_t slot, const float point[3]) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    lighting_.probe_point_calls++;
    std::copy(point, point + 3, lighting_.probe_points[slot].begin());
}
void Mirror::instance_bake(uint64_t record, uint32_t index, uint32_t w0, uint32_t w1) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    lighting_.instance_bake_calls++;
    lighting_.instance_bake[record] = {index, w0, w1};
}
void Mirror::bake_option(uint32_t row, const char* name, uint32_t enabled) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    lighting_.bake_options[row] = {name, enabled};
}
void Mirror::bake_key(uint64_t owner, int kind, uint64_t guid, uint32_t check) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    if (kind >= 0 && kind < 3) lighting_.bake_key_calls[kind]++;
    if (kind == 2) {
        const gsys::BakeKey key = game::MakeBakeKey(guid, 0);
        lighting_.unit_bake_key[owner] = {key.guid, key.check};
        return;
    }
    (kind == 1 ? lighting_.instance_bake_key : lighting_.unit_bake_key)[owner] = {guid, check};
}
void Mirror::stream_position(uint32_t which, const float p[3]) {
    if (which > 1) return;
    std::lock_guard<std::mutex> l(lighting_lock_);
    lighting_.have_position[which] = true;
    std::copy(p, p + 3, lighting_.position[which]);
}
void Mirror::material_param(uint64_t unit, uint32_t material, uint32_t param, const uint8_t* bytes, uint32_t size) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    lighting_.material_param_calls++;
    lighting_.material_params[unit][{material, param}].assign(bytes, bytes + size);
}
void Mirror::animated(uint64_t unit, MirrorLighting::Animated&& look) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    lighting_.animated[unit] = std::move(look);
}
void Mirror::unit_seed(uint64_t unit, float seed) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    lighting_.unit_seed[unit] = seed;
}
void Mirror::instance_seed(uint64_t record, float seed) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    lighting_.instance_seed[record] = seed;
}
void Mirror::model_cull_flags(uint64_t model, uint32_t flags) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    lighting_.cull_flags[model] = flags;
}
void Mirror::model_shape_flags(uint64_t model, uint32_t unit_2fc, uint32_t count, const uint32_t* pairs) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    MirrorLighting::ShapeFlags& f = lighting_.shape_flags[model];
    f.unit_2fc = (uint16_t)unit_2fc;
    f.has_instance_set = unit_2fc >> 31 & 1;
    f.path_flags.clear(), f.instanced_items.clear();
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t idx = pairs[2 * i] & 0x7fffffffu;
        f.path_flags[idx] = pairs[2 * i + 1];
        if (pairs[2 * i] >> 31) f.instanced_items.insert(idx);
    }
}
void Mirror::model_sphere(uint64_t model, const float sphere[4]) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    std::copy(sphere, sphere + 4, lighting_.model_spheres[model].begin());
}
void Mirror::engine_block(uint32_t bank, long long present, const uint8_t* bytes, uint32_t size) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    auto& m = lighting_.engine_blocks[bank];
    m[present].assign(bytes, bytes + size);
    while (m.size() > 8) m.erase(m.begin());
}
void Mirror::guest_delta(long long present, const uint8_t* bytes, uint32_t size) {
    std::lock_guard<std::mutex> l(frame_objects_lock_);
    GuestDeltaStats s;
    s.ok = frame_objects_.apply_delta(bytes, size, s.head);
    s.head.present = present;
    for (const auto& [a, r] : frame_objects_.ranges)
        if (a < GuestObjects::kRecordBase) s.held++, s.held_bytes += r.bytes.size();
    frame_stats_.push_back(s);
    if (frame_stats_.size() > 32) frame_stats_.erase(frame_stats_.begin());
}
GuestObjects Mirror::frame_objects(std::vector<GuestDeltaStats>* stats) const {
    std::lock_guard<std::mutex> l(frame_objects_lock_);
    if (stats) *stats = frame_stats_;
    return frame_objects_;
}
void Mirror::player_wind(const float w[19]) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    std::memcpy(lighting_.player_wind, w, sizeof lighting_.player_wind);
    lighting_.have_player_wind = true;
}
void Mirror::scene_clocks(const uint8_t b[48]) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    MirrorLighting& m = lighting_;
    std::memcpy(&m.clock_w3b14, b, 4), std::memcpy(&m.clock_w3b18, b + 4, 4);
    std::memcpy(&m.clock_f3b3c, b + 8, 4), std::memcpy(&m.clock_f3b40, b + 12, 4), std::memcpy(m.clocks, b + 16, 32);
    m.have_clocks = true;
}
void Mirror::foliage_scene(const std::string names[3], uint32_t kind_bits) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    foliage_.have_scene = true, foliage_.kind_bits = kind_bits;
    for (int i = 0; i < 3; i++) foliage_.names[i] = names[i];
}
void Mirror::foliage_frame(const float wind[8], float step, const uint8_t flags[0x32]) {
    std::lock_guard<std::mutex> l(lighting_lock_);
    foliage_.frames++, foliage_.step = step;
    std::copy(wind, wind + 8, foliage_.wind);
    std::copy(flags, flags + 0x32, foliage_.flags);
}
MirrorFoliage Mirror::foliage() const {
    std::lock_guard<std::mutex> l(lighting_lock_);
    return foliage_;
}
MirrorLighting Mirror::lighting() const {
    std::lock_guard<std::mutex> l(lighting_lock_);
    return lighting_;
}
std::map<uint32_t, std::map<long long, std::vector<uint8_t>>> Mirror::engine_blocks() const {
    std::lock_guard<std::mutex> l(lighting_lock_);
    return lighting_.engine_blocks;
}

void Mirror::probe_folder(const std::string& path) {
    std::lock_guard<std::mutex> l(lock_);
    env_.probe_folder = path;
}

VolumeFogPalette mirror_fog_palette(const MirrorEnv& e, std::vector<std::string>& missing) {
    VolumeFogPalette f = e.fog;
    if (!e.have_fog) missing.push_back("the fog sets");
    const auto v = [&](uint32_t i, float& out) {
        const auto it = e.value.find(i);
        if (it != e.value.end()) return void(out = it->second);
        char n[16];
        std::snprintf(n, sizeof n, "value %#x", i);
        missing.push_back(n);
    };
    v(0x12, f.main_light_scale);   // (VolumeFogMainLightScale)
    for (int k = 0; k < 4; k++) v(0x13 + k, f.light_params[k]);   // (the probe bake / sky / bounce and dynamic light scales)
    return f;
}

PaletteScene mirror_palette_scene(const MirrorEnv& e) {
    PaletteScene s;
    const auto v = [&](uint32_t i, float d) {
        const auto it = e.value.find(i);
        if (it != e.value.end()) return it->second;
        char n[16];
        std::snprintf(n, sizeof n, "value %#x", i);
        s.missing.push_back(n);
        return d;
    };
    const auto c = [&](uint32_t i, float out[4], int n) {
        const auto it = e.color.find(i);
        if (it == e.color.end()) {
            char m[16];
            std::snprintf(m, sizeof m, "colour %#x", i);
            s.missing.push_back(m);
            return;
        }
        for (int k = 0; k < n; k++) out[k] = it->second[k];
    };
    double m[9];
    white_balance(v(0x2e, 6500), v(0x2f, 0), m);   // (0x2e WhiteBalanceTemperature (the getter clamps it), 0x2f WhiteBalanceTint)
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) s.tonemap_m[4 * r + k] = (float)m[3 * r + k];
    s.ev = e.ev, s.ev_adapted = e.ev_adapted;   // (W+0x6b4, +0x6b0: the wm update's EV and EV')
    s.adaptation = v(2, 0) != 0 || v(1, 0) != 0;   // (2 ExposureBakeLightCorrect, 1 ExposureShadowCorrect)
    c(5, s.sun_color, 3);                          // (5: BgDifColor, or BgDifTemperature's colour with BgDifUseTemperature)
    s.sun_intensity = v(6, 0);                     // (6 BgDifIntensity)
    float top[4] = {}, bottom[4] = {};
    c(0x72, top, 3), c(0x73, bottom, 3);           // (HemiLightColorTop, HemiLightColorBottom)
    float hemi = v(0x74, 0);                       // (HemiLightIntensity; x 2^-EV' (W+0x6bc) with flag 0x75, 0x803dac1c..0x803dac28)
    if (e.hemi_link) hemi *= e.exposure_adapted;
    for (int k = 0; k < 3; k++) s.sky_ambient[k] = top[k] * hemi, s.ground_ambient[k] = bottom[k] * hemi;
    s.bloom_clamp = v(0x30, 10), s.bloom_threshold = v(0x31, 0), s.bloom_intensity = v(0x32, 0);
    s.bounce_directional = v(0xc, 1), s.bounce_sky = v(0xd, 1);   // (DirectionalLightBounceScale, SkyLightBounceScale)
    c(0x52, s.cube_ambient, 4);                                   // (CubeMapAmbientColor)
    s.sky_adhoc = v(0xe, 1);                                      // (SkyLightAdhocScale)
    s.af_grd = v(0x4f, 1), s.af_sky = v(0x50, 1);                 // (AfParam_attenuationForGrd / ForSky)
    c(0x4c, s.fog_color, 4);                                      // (FogColor)
    s.rain_exposure = v(0x5e, 0), s.humidity_wet = v(0x7e, 0);    // (RainExposureRate, HumidityWetRatio)
    // (the light set's intensities: 7 CharaLightIntensity, 8 SubCharaLightIntensity, 9 FieldObjCharaLightIntensity, 0xa
    // AddSpecLightIntensity (the getter switch's inherit bytes +0x257..+0x25a, the visitor's getters f_83457540,
    // f_834576f0, f_834578a0, f_83457a50). The getter always yields a value (the chain's root's field when no palette
    // sets it), so the palette's stands for every light here; whether the light objects take it is
    // STOPGAP(light-palette-intensity))
    s.chara_light = v(7, NAN), s.sub_chara_light = v(8, NAN), s.field_obj_light = v(9, NAN), s.add_spec_light = v(0xa, NAN);
    return s;
}

void mirror_sun_travel(const MirrorEnv& e, float out[3]) {
    const float y = std::max(e.light[1], std::sin(e.min_elevation));
    const float n = std::sqrt(e.light[0] * e.light[0] + y * y + e.light[2] * e.light[2]);
    out[0] = -e.light[0] / n, out[1] = -y / n, out[2] = -e.light[2] / n;
}

void mirror_sky_values(const MirrorEnv& e, SkyValues& v, std::vector<std::string>& missing) {
    v = SkyValues{};
    const auto val = [&](uint32_t i, float& out) {
        const auto it = e.value.find(i);
        if (it != e.value.end()) out = it->second;
        else {
            char n[16];
            std::snprintf(n, sizeof n, "value %#x", i);
            missing.push_back(n);
        }
    };
    const auto col = [&](uint32_t i, float out[4]) {
        const auto it = e.color.find(i);
        if (it != e.color.end()) std::copy(it->second.begin(), it->second.end(), out);
        else {
            char n[16];
            std::snprintf(n, sizeof n, "colour %#x", i);
            missing.push_back(n);
        }
    };
    val(0x3c, v.v3c), val(0x3d, v.v3d), val(0x3e, v.v3e);
    col(0x3b, v.sun);
    for (uint32_t k = 0; k < 7; k++) col(0x6b + k, v.arbitrary[k]);
    v.p860 = e.sky_clock;
    val(0x43, v.sf_near), val(0x44, v.sf_far), val(0x45, v.sf_density), val(0x46, v.sf_attenuation), val(0x47, v.sf_horizontal);
    val(0x4d, v.fog_start), val(0x4e, v.fog_end), val(0x4f, v.af_grd), val(0x50, v.af_sky);
    col(0x4c, v.fog);
    val(0xf, v.cube_coef), val(0x53, v.cube_fog_density), val(0x81, v.opposition);
}

MirrorEnv Mirror::env() const {
    std::lock_guard<std::mutex> l(lock_);
    return env_;
}

void Mirror::terrain_scene(uint64_t scene, const std::string& path) {
    std::lock_guard<std::mutex> l(lock_);
    MirrorTerrainScene& t = terrain_[scene];
    t.id = scene, t.path = path;
}

namespace {
// (the view update in progress on this thread: its scene and view index, for the centre it takes)
thread_local uint64_t t_terrain_scene = 0;
thread_local uint32_t t_terrain_view = 0;
}  // namespace

void Mirror::terrain_view(uint64_t scene, uint32_t view, float lod_scale) {
    t_terrain_scene = scene, t_terrain_view = view;
    std::lock_guard<std::mutex> l(lock_);
    const auto it = terrain_.find(scene);
    if (it == terrain_.end()) return;
    it->second.lod_scale[view] = lod_scale, it->second.view_updates++;
}

void Mirror::terrain_centre_set(uint64_t scene, uint64_t entry, const float centre[3]) {
    (void)scene;
    std::lock_guard<std::mutex> l(lock_);
    terrain_pending_[entry] = {centre[0], centre[1], centre[2]};
}

void Mirror::terrain_centre_take(uint64_t scene, uint64_t entry) {
    std::lock_guard<std::mutex> l(lock_);
    const auto it = terrain_.find(scene);
    const auto p = terrain_pending_.find(entry);
    if (it == terrain_.end() || p == terrain_pending_.end() || t_terrain_scene != scene) return;
    it->second.centre[t_terrain_view] = p->second;
}

void Mirror::terrain_scene_placed(uint64_t scene, const float offset[3], const char* bake_variant) {
    std::lock_guard<std::mutex> l(lock_);
    MirrorTerrainScene& t = terrain_[scene];
    t.id = scene;
    std::copy(offset, offset + 3, t.offset.begin());
    t.placed = true, t.bake_variant = bake_variant;
}
void Mirror::terrain_scene_unload(uint64_t scene) {
    std::lock_guard<std::mutex> l(lock_);
    terrain_.erase(scene);
}

std::vector<MirrorTerrainScene> Mirror::terrain_scenes() const {
    std::lock_guard<std::mutex> l(lock_);
    std::vector<MirrorTerrainScene> out;
    for (const auto& [id, t] : terrain_) out.push_back(t);
    return out;
}

void Mirror::check_camera(uint64_t view_object, const float rows[12], uint64_t projection_object, const float params[6]) {
    std::lock_guard<std::mutex> l(lock_);
    main_view_object_ = view_object;
    if (const auto m = layers_.find(0); m != layers_.end())   // (the bind check: the engine took the V bound to layer 0)
        (m->second.view_object == view_object && m->second.projection_object == projection_object ? bind_check_.same : bind_check_.differ)++;
    const MirrorCamera* c = nullptr;
    for (const auto& [id, k] : cameras_)
        if (k.view_object == view_object) c = &k;
    if (!c || !c->has_view || !c->has_projection || c->projection_object != projection_object) {
        camera_check_.unknown++;
        return;
    }
    const float mine[6] = {c->near_, c->far_, c->fovy, c->aspect, c->offset[0], c->offset[1]};
    const bool ok = same(c->view, rows, 12) && same(mine, params, 6);
    (ok ? camera_check_.same : camera_check_.differ)++;
    if (!ok && camera_check_.first.empty()) {
        char s[320];
        std::snprintf(s, sizeof s, "camera: handed t %g %g %g near %g far %g fovy %g aspect %g; engine took t %g %g %g near %g far %g fovy %g aspect %g",
                      c->view[3], c->view[7], c->view[11], c->near_, c->far_, c->fovy, c->aspect, rows[3], rows[7], rows[11], params[0],
                      params[1], params[2], params[3]);
        camera_check_.first = s;
    }
}

void Mirror::check_note(std::string s) {
    if (check_.first.size() < 40) check_.first.push_back(std::move(s));
}

void Mirror::check_begin() {
    std::lock_guard<std::mutex> l(lock_);
    check_ = Check{};
    bone_worlds_.clear();
    bone_records_.clear();
}

void Mirror::check_bone(uint64_t model, uint32_t bone, const float rows[12], const float scale[3], uint32_t flags) {
    {
        std::lock_guard<std::mutex> l(lock_);
        std::array<float, 16>& r = bone_records_[model][bone];
        std::memcpy(&r[0], &flags, 4);
        std::copy(rows, rows + 12, r.begin() + 1);
        std::copy(scale, scale + 3, r.begin() + 13);
    }
    MirrorCallState::Bone b;
    bool known = false;
    {
        const Shard& s = shard(model);
        std::lock_guard<std::mutex> l(s.lock);
        if (auto it = s.models.find(model); it != s.models.end())
            if (auto bi = it->second.bones.find(bone); bi != it->second.bones.end()) b = bi->second, known = true;
    }
    std::lock_guard<std::mutex> l(lock_);
    if (!known || (!b.has_matrix && !b.has_scale)) {
        (known && b.resets ? check_.bones_reset : check_.bones_no_call)++;
        return;
    }
    // (the flag bits the world pass reads, 24-27, when a pose writer set them)
    const bool ok = (!b.has_matrix || same(b.matrix, rows, 12)) && (!b.has_scale || same(b.scale, scale, 3)) &&
                    (!b.has_flags || ((b.flags ^ flags) & 0x0f000000u) == 0);
    if (b.poses) check_.bones_posed++;
    (ok ? check_.bones_same : check_.bones_differ)++;
    if (!ok) {
        char s[256];
        std::snprintf(s, sizeof s, "bone local of %#llx bone %u: calls t %g %g %g s %g %g %g, fields t %g %g %g s %g %g %g",
                      (unsigned long long)model, bone, b.matrix[3], b.matrix[7], b.matrix[11], b.scale[0], b.scale[1], b.scale[2],
                      rows[3], rows[7], rows[11], scale[0], scale[1], scale[2]);
        check_note(s);
    }
}

void Mirror::check_visibility(uint64_t model, const uint32_t* bone_bits, uint32_t nbone_words, const uint32_t* shape_bits,
                              uint32_t nshape_words) {
    std::map<uint32_t, bool> bones, shapes;
    {
        const Shard& s = shard(model);
        std::lock_guard<std::mutex> l(s.lock);
        auto it = s.models.find(model);
        if (it == s.models.end()) return;
        bones = it->second.bone_visible, shapes = it->second.shape_visible;
    }
    std::lock_guard<std::mutex> l(lock_);
    auto cmp = [&](const std::map<uint32_t, bool>& calls, const uint32_t* bits, uint32_t nwords, const char* what) {
        for (const auto& [i, on] : calls) {
            if (i / 32 >= nwords) continue;
            const bool field = bits[i / 32] >> (i % 32) & 1;
            (field == on ? check_.vis_same : check_.vis_differ)++;
            if (field != on) {
                char s[160];
                std::snprintf(s, sizeof s, "%s %u of %#llx: calls %d, fields %d", what, i, (unsigned long long)model, on, field);
                check_note(s);
            }
        }
    };
    cmp(bones, bone_bits, nbone_words, "bone visibility");
    cmp(shapes, shape_bits, nshape_words, "shape visibility");
}

void Mirror::model_grouped(uint64_t group, uint64_t model, bool owned, const char* name, uint64_t impl) {
    std::unique_lock<std::mutex> l(lock_);
    Model& m = models_[model];
    m.group = group, m.owned = owned, m.impl = impl;
    if (name && *name) m.name = name;
    auto& v = groups_[group].models;
    if (std::find(v.begin(), v.end(), model) == v.end()) v.push_back(model);
    counts_.grouped++;
    {
        Shard& s = shard(model);
        std::lock_guard<std::mutex> sl(s.lock);
        s.models[model].grouped = true;
    }
}

void Mirror::resource_model(uint64_t res_model, const std::string& file_name, const std::string& model_name) {
    std::lock_guard<std::mutex> l(lock_);
    // (the bfres's own name is the file's: <project>.<model>, as Model/<it>.bfres.zs)
    res_models_[res_model] = {"Model/" + file_name + ".bfres.zs", model_name};
}

void Mirror::model_resource(uint64_t model, uint64_t res_model) {
    std::unique_lock<std::mutex> l(lock_);
    const auto r = res_models_.find(res_model);
    if (r == res_models_.end()) return;
    Model& m = models_[model];
    const bool fresh = m.file != r->second.first;
    m.file = r->second.first, m.res_name = r->second.second;
    if (m.name.empty()) m.name = m.res_name;
    if (fresh && on_named_) {
        const std::string f = m.file;
        const auto cb = on_named_;
        l.unlock();
        cb(model, f);
    }
}

void Mirror::unit_info(uint64_t model, uint32_t flags, float display_radius, float half_diagonal) {
    std::lock_guard<std::mutex> l(lock_);
    Model& m = models_[model];
    m.has_info = true, m.info_flags = flags, m.display_radius = display_radius, m.half_diagonal = half_diagonal;
}

void Mirror::unit_lod(uint64_t model, const MirrorUnitLod& q, const MirrorLodOwner& owner) {
    std::lock_guard<std::mutex> l(lock_);
    MirrorUnitLod& m = models_[model].lod;
    const uint64_t w = m.writes, cw = m.coef_writes;
    m = q, m.have = true, m.writes = w + 1, m.coef_writes = cw;   // (Q+0x40 / +0x44 as they stand now; a later store overwrites them)
    if (owner.owner) {
        lod_owners_.insert(owner.owner);
        const uint64_t units = lod_owner_.units;
        lod_owner_ = owner, lod_owner_.have = true, lod_owner_.units = units + 1, lod_owner_.owners_seen = (uint32_t)lod_owners_.size();
    }
}

void Mirror::unit_lod_coef(uint64_t model, float q40, float q44) {
    std::lock_guard<std::mutex> l(lock_);
    MirrorUnitLod& m = models_[model].lod;
    m.q40 = q40, m.q44 = q44, m.coef_writes++;
}

MirrorLodOwner Mirror::lod_owner() const {
    std::lock_guard<std::mutex> l(lock_);
    return lod_owner_;
}

std::vector<MirrorDrawItem> Mirror::draw_set(std::vector<MirrorHeld>* held) const {
    std::vector<MirrorDrawItem> out;
    std::lock_guard<std::mutex> l(lock_);
    for (const auto& [gid, g] : groups_) {
        if (!g.scene) continue;
        // (G1: the group was not requested into a walk list in the frame's window: game logic appends the groups it
        // wants drawn each frame (model_group_walk_list_add), docs/graphics/injection.md "Who puts a group in the walk lists")
        const auto wr = walk_requested_.find(gid);
        // (G2: job_calc_runner 0x8009a828..0x8009a83c skips a group with g+0x240 bit 3 or g+0x241 bit 0)
        const bool g2 = (g.flags & 8) || g.released;
        for (uint64_t id : g.models) {
            const auto mi = models_.find(id);
            if (mi == models_.end() || mi->second.group != gid) continue;   // (it moved on to another group)
            MirrorDrawItem d;
            d.id = id, d.name = mi->second.name.empty() ? mi->second.res_name : mi->second.name, d.file = mi->second.file;
            d.has_info = mi->second.has_info, d.info_flags = mi->second.info_flags;
            d.display_radius = mi->second.display_radius, d.half_diagonal = mi->second.half_diagonal;
            d.lod = mi->second.lod;
            auto hold = [&](const char* t) {
                if (held) held->push_back({id, d.name, t});
            };
            if (wr == walk_requested_.end()) {
                hold("G1");
                continue;
            }
            d.walk_list = wr->second;
            if (g2) {
                hold("G2");
                continue;
            }
            // (N3: w[mu+8] & the active views' mask is 0. The writers: the model component (0xffffffff or 0) and
            // actor_model_state_update (bit 0, the main view). hr draws the main view, whose mask V+0x3b2c is 1 << b[view+8]
            // = 1 (I: the census of mirror_draw_8 read 1; STOPGAP main-view-mask))
            if ((mi->second.views & 1u) == 0) {
                hold("N3");
                continue;
            }
            const Shard& s = shard(id);
            std::lock_guard<std::mutex> sl(s.lock);
            const auto it = s.models.find(id);
            if (it == s.models.end()) {
                hold("-");
                continue;
            }
            const MirrorCallState& c = it->second;
            auto place = [](const float r[12], const float sc[3]) {
                std::array<float, 12> w;
                for (int i = 0; i < 3; i++)
                    for (int j = 0; j < 4; j++) w[i * 4 + j] = r[i * 4 + j] * (j < 3 ? sc[j] : 1.0f);
                return w;
            };
            if (c.instance_sets) {
                d.instanced = true;
                if (c.has_world) d.has_unit_world = true, d.unit_world = place(c.world, c.world_scale);
                for (const MirrorCallState::Instance& in : c.instances)
                    if (in.flags & 1) {
                        d.worlds.push_back(place(in.world, in.scale));
                        std::array<float, 12> r;
                        std::copy(in.world, in.world + 12, r.begin());
                        d.rows.push_back(r);
                        d.scales.push_back({in.scale[0], in.scale[1], in.scale[2]});
                        d.records.push_back(in.record);
                    }
                if (d.worlds.empty()) hold("M3");
            } else if (c.has_world) {
                d.worlds.push_back(place(c.world, c.world_scale));
            } else {
                hold("-");
            }
            if (!d.worlds.empty()) out.push_back(std::move(d));
        }
    }
    return out;
}

void Mirror::model_skeleton(uint64_t model, uint64_t skeleton) {
    if (!skeleton) return;
    std::lock_guard<std::mutex> l(lock_);
    skeletons_[skeleton] = model;
}

void Mirror::pose_record(uint64_t skeleton, uint32_t bone, uint32_t flags, const float rows[12], const float scale[3]) {
    uint64_t model = 0;
    {
        std::lock_guard<std::mutex> l(lock_);
        const auto it = skeletons_.find(skeleton);
        if (it == skeletons_.end()) return;
        model = it->second;
    }
    Shard& s = shard(model);
    std::lock_guard<std::mutex> l(s.lock);
    MirrorCallState::Bone& b = s.models[model].bones[bone];
    b.has_matrix = b.has_scale = b.has_flags = true;
    std::copy(rows, rows + 12, b.matrix);
    std::copy(scale, scale + 3, b.scale);
    b.flags = flags;
    b.poses++;
}

bool Mirror::call_state(uint64_t model, MirrorCallState& out) const {
    const Shard& s = shard(model);
    std::lock_guard<std::mutex> l(s.lock);
    const auto it = s.models.find(model);
    if (it == s.models.end()) return false;
    out = it->second;
    return true;
}

void Mirror::check_bone_world(uint64_t model, uint32_t bone, const float rows[12]) {
    std::lock_guard<std::mutex> l(lock_);
    std::array<float, 12> r;
    std::copy(rows, rows + 12, r.begin());
    bone_worlds_[model][bone] = r;
}

std::map<uint64_t, std::map<uint32_t, std::array<float, 16>>> Mirror::checked_bone_records() const {
    std::lock_guard<std::mutex> l(lock_);
    return bone_records_;
}

std::map<uint64_t, std::map<uint32_t, std::array<float, 12>>> Mirror::checked_bone_worlds() const {
    std::lock_guard<std::mutex> l(lock_);
    return bone_worlds_;
}

void Mirror::model_view_bit0(uint64_t model, bool on) {
    std::lock_guard<std::mutex> l(lock_);
    uint32_t& v = models_[model].views;
    v = (v & ~1u) | (on ? 1u : 0u);
}

void Mirror::walk_add(uint64_t group, uint8_t list) {
    std::lock_guard<std::mutex> l(lock_);
    walk_adding_[group] = list;
}

void Mirror::walk_frame() {
    std::lock_guard<std::mutex> l(lock_);
    walk_requested_.swap(walk_adding_);
    walk_adding_.clear();
}

void Mirror::check_walk(uint64_t group, uint8_t list) {
    std::lock_guard<std::mutex> l(lock_);
    check_.walk_seen.insert(group);
    const auto it = walk_requested_.find(group);
    if (it == walk_requested_.end()) {
        check_.walk_engine_only++;
        char s[160];
        std::snprintf(s, sizeof s, "walk: group %#llx in the engine's list %u, not requested in the mirror's window", (unsigned long long)group, list);
        if (check_.walk_first.size() < 24) check_.walk_first.push_back(s);
    } else {
        (it->second == list ? check_.walk_same : check_.walk_list_differ)++;
    }
}

void Mirror::check_walk_end() {
    std::lock_guard<std::mutex> l(lock_);
    for (const auto& [g, k] : walk_requested_)
        if (!check_.walk_seen.count(g)) {
            check_.walk_mirror_only++;
            char s[160];
            std::snprintf(s, sizeof s, "walk: group %#llx requested into list %u in the mirror's window, not in the engine's", (unsigned long long)g, k);
            if (check_.walk_first.size() < 24) check_.walk_first.push_back(s);
        }
}

void Mirror::model_views(uint64_t model, uint32_t views) {
    std::lock_guard<std::mutex> l(lock_);
    models_[model].views = views;
}

void Mirror::instance_shown(uint64_t record, bool shown) {
    for (Shard& s : shards_) {
        std::lock_guard<std::mutex> l(s.lock);
        for (auto& [id, m] : s.models) {
            for (auto* v : {&m.instances, &m.pending})
                for (MirrorCallState::Instance& in : *v)
                    if (in.record == record) in.flags = (uint16_t)((in.flags & ~1u) | (shown ? 1u : 0u));
        }
    }
}

void Mirror::group_flags(uint64_t group, uint8_t flags) {
    std::lock_guard<std::mutex> l(lock_);
    Group& g = groups_[group];
    g.flags = flags, g.released = false;
}

void Mirror::group_released(uint64_t group) {
    std::lock_guard<std::mutex> l(lock_);
    groups_[group].released = true;
}

void Mirror::group_shown(uint64_t group, uint64_t scene) {
    std::lock_guard<std::mutex> l(lock_);
    groups_[group].scene = scene;
    (scene ? counts_.shown : counts_.hidden)++;
}

void Mirror::group_destroyed(uint64_t group) {
    std::lock_guard<std::mutex> l(lock_);
    auto g = groups_.find(group);
    if (g == groups_.end()) return;
    for (uint64_t m : g->second.models)
        if (auto it = models_.find(m); it != models_.end() && it->second.group == group) it->second.group = 0;
    groups_.erase(g);
    counts_.groups_destroyed++;
}

void Mirror::group_cleared(uint64_t group) {
    std::lock_guard<std::mutex> l(lock_);
    auto g = groups_.find(group);
    if (g == groups_.end()) return;
    for (uint64_t m : g->second.models)
        if (auto it = models_.find(m); it != models_.end() && it->second.group == group) it->second.group = 0;
    g->second.models.clear();
    counts_.groups_cleared++;
}

std::string Mirror::membership_diff() const {
    // (over all shown groups: a model the pre-actor manager's two groups both hold has one .group, so per group the
    // sets differ by design; draw_set takes each model once, from the group its .group names)
    std::lock_guard<std::mutex> l(lock_);
    std::set<uint64_t> walk, hooks;
    for (const MirrorGroupState& g : last_)
        for (const MirrorModel& m : g.models) walk.insert(m.id);
    for (const auto& [gid, g] : groups_) {
        if (!g.scene) continue;
        for (uint64_t id : g.models)
            if (const auto mi = models_.find(id); mi != models_.end() && mi->second.group == gid) hooks.insert(id);
    }
    auto name = [&](uint64_t id) {
        const auto mi = models_.find(id);
        return mi == models_.end() ? std::string("?") : mi->second.name.empty() ? mi->second.res_name : mi->second.name;
    };
    size_t only_hooks = 0, only_walk = 0;
    std::string a, b;
    for (uint64_t id : hooks)
        if (!walk.count(id) && only_hooks++ < 12) a += " " + name(id);
    for (uint64_t id : walk)
        if (!hooks.count(id) && only_walk++ < 12) b += " " + name(id);
    if (!only_hooks && !only_walk) return {};
    return std::to_string(only_hooks) + " models only in the hooks' groups:" + a + "; " + std::to_string(only_walk) + " only in the fence walk:" + b;
}

std::vector<uint64_t> Mirror::shown_groups() const {
    std::lock_guard<std::mutex> l(lock_);
    std::vector<uint64_t> out;
    for (const auto& [id, g] : groups_)
        if (g.scene) out.push_back(id);
    return out;
}

void Mirror::frame_begin(int64_t frame) {
    std::lock_guard<std::mutex> l(lock_);
    frame_ = frame;
    building_.clear();
}

void Mirror::group_state(MirrorGroupState&& g) {
    std::lock_guard<std::mutex> l(lock_);
    // (the cross-check of the world matrix: a model the group places got it through kWorld, as the group's matrix
    // times its scale; an instanced one draws at its instances and is not compared)
    for (const MirrorModel& m : g.models) {
        if (m.instanced) {
            // (the instances: each live one the engine holds must be one handed over, as its rows x scale)
            std::vector<MirrorCallState::Instance> handed;
            bool any = false;
            {
                const Shard& s = shard(m.id);
                std::lock_guard<std::mutex> sl(s.lock);
                if (auto it = s.models.find(m.id); it != s.models.end() && it->second.instance_sets) handed = it->second.instances, any = true;
            }
            if (!any) {
                check_.inst_models_no_handover++;
                continue;
            }
            size_t found = 0;
            for (const MirrorPlacement& p : m.instances) {
                for (const MirrorCallState::Instance& h : handed) {
                    float w[12];
                    for (int i = 0; i < 3; i++)
                        for (int j = 0; j < 4; j++) w[i * 4 + j] = h.world[i * 4 + j] * (j < 3 ? h.scale[j] : 1.0f);
                    if (same(w, p.world, 12)) {
                        found++;
                        break;
                    }
                }
            }
            check_.inst_live += m.instances.size(), check_.inst_live_found += found;
            const bool ok = found == m.instances.size();
            (ok ? check_.inst_models_same : check_.inst_models_differ)++;
            if (!ok) {
                char s[256];
                std::snprintf(s, sizeof s, "instances of %#llx %s: %zu live, %zu of them handed over (%zu handed)", (unsigned long long)m.id,
                              m.name.c_str(), m.instances.size(), found, handed.size());
                check_note(s);
            }
            continue;
        }
        if (!m.placed_by_group) continue;
        MirrorCallState c;
        bool known = false;
        {
            const Shard& s = shard(m.id);
            std::lock_guard<std::mutex> sl(s.lock);
            if (auto it = s.models.find(m.id); it != s.models.end() && it->second.has_world) c = it->second, known = true;
        }
        if (!known) {
            check_.world_no_call++;
            if (m.unit_flags & 0x100) check_.world_no_call_pending++;
            continue;
        }
        if (c.calls[kWorld] == c.world_before_group) check_.world_only_before_group++;
        float w[12];
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 4; j++) w[i * 4 + j] = c.world[i * 4 + j] * (j < 3 ? c.world_scale[j] : 1.0f);
        const bool ok = same(w, m.world.world, 12);
        (ok ? check_.world_same : check_.world_differ)++;
        if (!ok) {
            char s[256];
            std::snprintf(s, sizeof s, "world of %#llx %s: calls t %g %g %g s %g %g %g, fields t %g %g %g", (unsigned long long)m.id,
                          m.name.c_str(), w[3], w[7], w[11], c.world_scale[0], c.world_scale[1], c.world_scale[2], m.world.world[3],
                          m.world.world[7], m.world.world[11]);
            check_note(s);
        }
    }
    building_.push_back(std::move(g));
}

void Mirror::frame_end() {
    std::lock_guard<std::mutex> l(lock_);
    last_.swap(building_);
    building_.clear();
    last_frame_ = frame_;
}

Mirror::Counts Mirror::counts() const {
    std::lock_guard<std::mutex> l(lock_);
    Counts c = counts_;
    c.live_models = models_.size(), c.live_groups = groups_.size();
    for (const auto& [id, g] : groups_) c.shown_groups += g.scene != 0;
    return c;
}

void Mirror::dump(void (*line)(const char*)) const {
    std::lock_guard<std::mutex> l(lock_);
    char s[1536];
    size_t models = 0, instances = 0, unnamed = 0, repeats = 0;
    std::set<std::string> names;
    std::set<uint64_t> seen;   // (a model two shown groups hold, as the pre-actor manager's two groups do: once)
    for (const MirrorGroupState& g : last_) {
        std::snprintf(s, sizeof s, "mirror: frame %lld group %#llx scene %#llx%s t %g %g %g scale %g %g %g nodes %zu",
                      (long long)last_frame_, (unsigned long long)g.id, (unsigned long long)g.scene,
                      g.custom_placement ? " (places its nodes itself)" : "", g.world[3], g.world[7], g.world[11], g.scale[0],
                      g.scale[1], g.scale[2], g.models.size());
        line(s);
        for (const MirrorModel& m : g.models) {
            if (!seen.insert(m.id).second) {
                repeats++;
                continue;
            }
            models++;
            unnamed += m.name.empty();
            names.insert(m.name);
            int k = std::snprintf(s, sizeof s,
                                  "mirror:   model %#llx %s impl %#llx node %u parent %u bone %u flags %#x scene id %d shapes %08x %08x %08x %08x bones %08x%s",
                                  (unsigned long long)m.id, m.name.empty() ? "?" : m.name.c_str(), (unsigned long long)m.impl, m.node, m.parent,
                                  m.parent_bone, m.node_flags, m.scene_id, m.shape_bits[0], m.shape_bits[1], m.shape_bits[2], m.shape_bits[3],
                                  m.bone_bits[0], m.placed_by_group ? " placed" : "");
            {
                // (the calls' state: the world matrix as the last kWorld call left it, times its scale)
                const Shard& sh = shard(m.id);
                std::lock_guard<std::mutex> sl(sh.lock);
                auto it = sh.models.find(m.id);
                if (it != sh.models.end()) {
                    const MirrorCallState& c = it->second;
                    k += std::snprintf(s + k, sizeof s - k, " calls");
                    for (const auto& [slot, n] : c.calls)
                        if (k < (int)sizeof s - 32) k += std::snprintf(s + k, sizeof s - k, " +%#x:%llu", slot, (unsigned long long)n);
                } else
                    k += std::snprintf(s + k, sizeof s - k, " no calls");
                if (m.instanced)
                    k += std::snprintf(s + k, sizeof s - k, " instanced %zu live of %u", m.instances.size(), m.instance_slots);
                else if (it != sh.models.end() && it->second.has_world) {
                    const MirrorCallState& c = it->second;
                    float w[12];
                    for (int i = 0; i < 3; i++)
                        for (int j = 0; j < 4; j++) w[i * 4 + j] = c.world[i * 4 + j] * (j < 3 ? c.world_scale[j] : 1.0f);
                    k += std::snprintf(s + k, sizeof s - k, " world %g %g %g %g | %g %g %g %g | %g %g %g %g", w[0], w[1], w[2], w[3], w[4],
                                       w[5], w[6], w[7], w[8], w[9], w[10], w[11]);
                } else if (m.placed_by_group)
                    k += std::snprintf(s + k, sizeof s - k, " group world %g %g %g %g | %g %g %g %g | %g %g %g %g", m.world.world[0],
                                       m.world.world[1], m.world.world[2], m.world.world[3], m.world.world[4], m.world.world[5],
                                       m.world.world[6], m.world.world[7], m.world.world[8], m.world.world[9], m.world.world[10],
                                       m.world.world[11]);
            }
            line(s);
            {
                // (the instances game logic handed over, drawn ones; the engine's live ones only when none was handed over)
                std::vector<MirrorCallState::Instance> handed;
                bool any = false;
                {
                    const Shard& sh = shard(m.id);
                    std::lock_guard<std::mutex> sl(sh.lock);
                    if (auto it = sh.models.find(m.id); it != sh.models.end() && it->second.instance_sets) handed = it->second.instances, any = true;
                }
                size_t i = 0;
                for (const MirrorCallState::Instance& h : handed) {
                    if (!(h.flags & 1)) continue;
                    float w[12];
                    for (int r = 0; r < 3; r++)
                        for (int j = 0; j < 4; j++) w[r * 4 + j] = h.world[r * 4 + j] * (j < 3 ? h.scale[j] : 1.0f);
                    std::snprintf(s, sizeof s, "mirror:     instance %#llx %s %zu world %g %g %g %g | %g %g %g %g | %g %g %g %g",
                                  (unsigned long long)m.id, m.name.empty() ? "?" : m.name.c_str(), i++, w[0], w[1], w[2], w[3], w[4], w[5],
                                  w[6], w[7], w[8], w[9], w[10], w[11]);
                    line(s);
                    instances++;
                }
                if (!any)
                    for (size_t k = 0; k < m.instances.size(); k++) {
                        const float* w = m.instances[k].world;
                        std::snprintf(s, sizeof s, "mirror:     field instance %#llx %s %zu world %g %g %g %g | %g %g %g %g | %g %g %g %g",
                                      (unsigned long long)m.id, m.name.empty() ? "?" : m.name.c_str(), k, w[0], w[1], w[2], w[3], w[4], w[5],
                                      w[6], w[7], w[8], w[9], w[10], w[11]);
                        line(s);
                    }
            }
        }
    }
    std::snprintf(s, sizeof s,
                  "mirror: frame %lld: %zu shown groups, %zu models (%zu names, %zu unnamed; %zu held by a second group), %zu drawn instances handed over; lifetime: %llu created, "
                  "%llu destroyed, %llu grouped, %llu shown, %llu hidden, %llu groups destroyed, %llu cleared in place; live %zu models, %zu groups",
                  (long long)last_frame_, last_.size(), models, names.size(), unnamed, repeats, instances, (unsigned long long)counts_.created,
                  (unsigned long long)counts_.destroyed, (unsigned long long)counts_.grouped, (unsigned long long)counts_.shown,
                  (unsigned long long)counts_.hidden, (unsigned long long)counts_.groups_destroyed, (unsigned long long)counts_.groups_cleared, models_.size(), groups_.size());
    line(s);
    std::snprintf(s, sizeof s,
                  "mirror: cross-check at frame %lld (the calls' state against the engine's fields): world against the group matrix x scale rule of f_802d0a70 %llu same, %llu differ, "
                  "%llu placed without a call (%llu of them with the model's placement pending, h[mu+0x12] bit 8), %llu whose world calls all came before it joined a group; "
                  "instanced models %llu same, %llu differ, %llu without a handover (live instances %llu, %llu of them handed over); bone local %llu same, %llu differ, %llu without a call, %llu reset (%llu with a pose record); visibility %llu same, %llu differ",
                  (long long)last_frame_, (unsigned long long)check_.world_same, (unsigned long long)check_.world_differ,
                  (unsigned long long)check_.world_no_call, (unsigned long long)check_.world_no_call_pending,
                  (unsigned long long)check_.world_only_before_group, (unsigned long long)check_.inst_models_same,
                  (unsigned long long)check_.inst_models_differ, (unsigned long long)check_.inst_models_no_handover,
                  (unsigned long long)check_.inst_live, (unsigned long long)check_.inst_live_found, (unsigned long long)check_.bones_same, (unsigned long long)check_.bones_differ,
                  (unsigned long long)check_.bones_no_call, (unsigned long long)check_.bones_reset, (unsigned long long)check_.bones_posed,
                  (unsigned long long)check_.vis_same,
                  (unsigned long long)check_.vis_differ);
    line(s);
    for (const auto& [id, c] : cameras_) {
        std::snprintf(s, sizeof s,
                      "mirror: camera %#llx%s: view object %#llx (%llu updates) eye %g %g %g at %g %g %g up %g %g %g view t %g %g %g; projection "
                      "object %#llx (%llu updates) near %g far %g fovy %g aspect %g offset %g %g",
                      (unsigned long long)id, c.view_object && c.view_object == main_view_object_ ? " (the main view's)" : "",
                      (unsigned long long)c.view_object, (unsigned long long)c.view_updates, c.eye[0], c.eye[1], c.eye[2], c.at[0], c.at[1],
                      c.at[2], c.up[0], c.up[1], c.up[2], c.view[3], c.view[7], c.view[11], (unsigned long long)c.projection_object,
                      (unsigned long long)c.projection_updates, c.near_, c.far_, c.fovy, c.aspect, c.offset[0], c.offset[1]);
        line(s);
    }
    std::snprintf(s, sizeof s, "mirror: camera cross-check (each time the engine's main view took its camera): %llu same, %llu differ, %llu unknown%s%s",
                  (unsigned long long)camera_check_.same, (unsigned long long)camera_check_.differ, (unsigned long long)camera_check_.unknown,
                  camera_check_.first.empty() ? "" : "; first: ", camera_check_.first.c_str());
    line(s);
    for (const auto& [index, L] : layers_) {
        std::snprintf(s, sizeof s, "mirror: layer %u (%#llx): camera slot %u bound, view object %#llx, projection object %#llx (%u binds)", index,
                      (unsigned long long)L.layer, L.slot, (unsigned long long)L.view_object, (unsigned long long)L.projection_object, L.binds);
        line(s);
    }
    std::snprintf(s, sizeof s, "mirror: layer bind cross-check (the engine's main view took layer 0's bound camera): %llu same, %llu differ; env set: Main %s (%llu applies)",
                  (unsigned long long)bind_check_.same, (unsigned long long)bind_check_.differ, main_env_set_.empty() ? "(none)" : main_env_set_.c_str(),
                  (unsigned long long)env_set_applies_);
    line(s);
    for (const std::string& d : check_.first) {
        std::snprintf(s, sizeof s, "mirror:   differs: %s", d.c_str());
        line(s);
    }
    std::snprintf(s, sizeof s,
                  "mirror: walk-list cross-check (the groups requested in the frame's window against the engine's three walk lists at the fence): "
                  "%llu same, %llu in another list, %llu only in the engine's, %llu only requested in the mirror (%zu requested)",
                  (unsigned long long)check_.walk_same, (unsigned long long)check_.walk_list_differ, (unsigned long long)check_.walk_engine_only,
                  (unsigned long long)check_.walk_mirror_only, walk_requested_.size());
    line(s);
    for (const std::string& d : check_.walk_first) {
        std::snprintf(s, sizeof s, "mirror:   differs: %s", d.c_str());
        line(s);
    }
}

}  // namespace hr
