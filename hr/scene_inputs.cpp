// The blank scene (scene_inputs.h). Every offset comes from layouts.h (generated from tools/dump/block_layouts.json);
// each value the game's writer gives (named at its store), or a neutral or captured value tagged STOPGAP(<id>)
// (docs/graphics/zoo-inputs.md lists the ids).
#include "scene_inputs.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "bfres.h"
#include "cull_shapes_port.h"
#include "layouts.h"
#include "map.h"
#include "port/block/param_convert.h"
#include "port/block/param_dirty.h"
#include "port/block/types.h"
#include "port/env/env_update.h"
#include "port/render/cull_cpu_shapes.h"
#include "port/render/job_scheduler.h"
#include "port/view/types.h"
#include "romfs.h"
#include "sky.h"

namespace hr {

/// The c4 block shape_world_block_write maps (port::block::map_shape_slot), set around the call
uint8_t* g_shape_block = nullptr;

/// The handover the environment update runs on (the env hooks read it), set around the call
EnvHandover* g_env_handover = nullptr;

namespace {
namespace ctx = layout::context;
namespace env = layout::environment;
namespace shp = layout::shape;

void put(std::vector<uint8_t>& b, uint32_t off, const void* v, size_t n) {
    if (off + n <= b.size()) std::memcpy(b.data() + off, v, n);
}
void putf(std::vector<uint8_t>& b, uint32_t off, std::initializer_list<float> v) {
    uint32_t o = off;
    for (float x : v) put(b, o, &x, 4), o += 4;
}
void putu(std::vector<uint8_t>& b, uint32_t off, std::initializer_list<uint32_t> v) {
    uint32_t o = off;
    for (uint32_t x : v) put(b, o, &x, 4), o += 4;
}

struct V3 {
    float x, y, z;
};
V3 sub(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 norm(V3 a) {
    const float l = std::sqrt(dot(a, a));
    return l > 0 ? V3{a.x / l, a.y / l, a.z / l} : a;
}

/// The camera's matrices, row-major, a point transformed as dot(row, (p, 1)) (gsys_context m0, C)
struct Matrices {
    float view[12], inv_view[12], proj[16], view_proj[16], inv_proj[16];
};
Matrices matrices_of(const Camera& c, float aspect) {
    Matrices m{};
    const V3 eye{c.eye[0], c.eye[1], c.eye[2]}, tgt{c.target[0], c.target[1], c.target[2]}, up{c.up[0], c.up[1], c.up[2]};
    const V3 z = norm(sub(eye, tgt)), x = norm(cross(up, z)), y = cross(z, x);   // (view space: +x right, +y up, -z forward)
    const V3 axes[3] = {x, y, z};
    for (int r = 0; r < 3; r++) {
        m.view[4 * r + 0] = axes[r].x, m.view[4 * r + 1] = axes[r].y, m.view[4 * r + 2] = axes[r].z, m.view[4 * r + 3] = -dot(axes[r], eye);
        m.inv_view[4 * r + 0] = x.x * (r == 0) + x.y * (r == 1) + x.z * (r == 2);
        m.inv_view[4 * r + 1] = y.x * (r == 0) + y.y * (r == 1) + y.z * (r == 2);
        m.inv_view[4 * r + 2] = z.x * (r == 0) + z.y * (r == 1) + z.z * (r == 2);
    }
    m.inv_view[3] = eye.x, m.inv_view[7] = eye.y, m.inv_view[11] = eye.z;
    // (the projection: clip z in -w..w, NVN's depth mode the game runs with (depth_minus_w; the translated vertex stage
    // converts it to 0..1), y up in clip space (the draw's viewport flips it)
    const float t = std::tan(c.fovy / 2), n = c.near, f = c.far;
    m.proj[0] = 1 / (aspect * t), m.proj[5] = 1 / t;
    m.proj[10] = (f + n) / (n - f), m.proj[11] = 2 * f * n / (n - f);
    m.proj[14] = -1;
    // (its inverse, for the perspective form above: x = cx / P00, y = cy / P11, and z, w from rows 2 and 3)
    m.inv_proj[0] = aspect * t, m.inv_proj[5] = t;
    m.inv_proj[11] = -1;
    m.inv_proj[14] = 1 / m.proj[11], m.inv_proj[15] = m.proj[10] / m.proj[11];
    for (int r = 0; r < 4; r++)
        for (int col = 0; col < 4; col++) {
            float s = 0;
            for (int k = 0; k < 3; k++) s += m.proj[4 * r + k] * m.view[4 * k + col];
            if (col == 3) s += m.proj[4 * r + 3];
            m.view_proj[4 * r + col] = s;
        }
    return m;
}
}  // namespace

Camera cube_face_camera(int face, const float eye[3], float near, float far) {
    static const float kDir[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, -1}, {0, 0, 1}};
    static const float kUp[6][3] = {{0, 1, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, -1}, {0, 1, 0}, {0, 1, 0}};
    Camera c;
    for (int k = 0; k < 3; k++) c.eye[k] = eye[k], c.target[k] = eye[k] + kDir[face][k], c.up[k] = kUp[face][k];
    c.fovy = 1.57079637f, c.near = near, c.far = far;
    return c;
}

void camera_matrices(const Camera& c, float aspect, float view[12], float proj[16]) {
    const Matrices m = matrices_of(c, aspect);
    std::memcpy(view, m.view, sizeof m.view), std::memcpy(proj, m.proj, sizeof m.proj);
}

void project_point(const Camera& c, uint32_t width, uint32_t height, const float p[3], float& x, float& y, float& depth) {
    const Matrices m = matrices_of(c, (float)width / (float)height);
    float clip[4];
    for (int r = 0; r < 4; r++) clip[r] = m.view_proj[4 * r] * p[0] + m.view_proj[4 * r + 1] * p[1] + m.view_proj[4 * r + 2] * p[2] + m.view_proj[4 * r + 3];
    x = (clip[0] / clip[3] * 0.5f + 0.5f) * (float)width;
    y = (0.5f - clip[1] / clip[3] * 0.5f) * (float)height;   // (clip y up; the image's rows top down)
    depth = (clip[2] / clip[3] + 1) * 0.5f;
}

Camera frame_box(const float lo[3], const float hi[3], float aspect, float fill, int view) {
    Camera c;
    const V3 center{(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2};
    static const V3 kDirs[kFrameViews] = {{0.55f, 0.4f, 1.0f}, {0.55f, -0.4f, 1.0f}, {-0.55f, 0.4f, -1.0f}, {-0.55f, -0.4f, -1.0f}};
    const V3 dir = norm(kDirs[view >= 0 && view < kFrameViews ? view : 0]);   // (view 0: from the front right, a little above)
    std::copy(&center.x, &center.x + 3, c.target);
    // (the distance at which every corner of the box falls inside `fill` of the frame: each corner's view-space x and y
    // against its depth)
    c.eye[0] = center.x + dir.x, c.eye[1] = center.y + dir.y, c.eye[2] = center.z + dir.z;
    const Matrices m = matrices_of(c, aspect);
    const float t = std::tan(c.fovy / 2) * fill;
    float dist = 0, r2 = 0;
    for (int i = 0; i < 8; i++) {
        const V3 p{i & 1 ? hi[0] : lo[0], i & 2 ? hi[1] : lo[1], i & 4 ? hi[2] : lo[2]};
        const V3 q = sub(p, center);
        r2 = std::max(r2, dot(q, q));
        // (view-space offset from the target, the camera's axes are the view rows)
        const float vx = m.view[0] * q.x + m.view[1] * q.y + m.view[2] * q.z;
        const float vy = m.view[4] * q.x + m.view[5] * q.y + m.view[6] * q.z;
        const float vz = m.view[8] * q.x + m.view[9] * q.y + m.view[10] * q.z;   // (+: towards the camera)
        dist = std::max({dist, std::fabs(vx) / (aspect * t) + vz, std::fabs(vy) / t + vz});
    }
    const float r = std::sqrt(r2);
    dist = std::max(dist, r * 1.05f);
    c.eye[0] = center.x + dir.x * dist, c.eye[1] = center.y + dir.y * dist, c.eye[2] = center.z + dir.z * dist;
    c.near = std::max(dist - 2 * r, dist * 0.01f), c.far = dist + 2 * r;
    return c;
}

Camera frame_points(const float* xyz, size_t n, float aspect, float fill, float zoom) {
    Camera c;
    if (!n) return c;
    float lo[3] = {xyz[0], xyz[1], xyz[2]}, hi[3] = {xyz[0], xyz[1], xyz[2]};
    for (size_t i = 0; i < n; i++)
        for (int k = 0; k < 3; k++) lo[k] = std::min(lo[k], xyz[3 * i + k]), hi[k] = std::max(hi[k], xyz[3 * i + k]);
    const V3 box_c{(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2};
    const V3 dir = norm(V3{0.55f, 0.4f, 1.0f});   // (frame_box's view 0)
    c.eye[0] = box_c.x + dir.x, c.eye[1] = box_c.y + dir.y, c.eye[2] = box_c.z + dir.z;
    std::copy(&box_c.x, &box_c.x + 3, c.target);
    const Matrices m = matrices_of(c, aspect);
    // (the points in the camera's axes about the box centre: the silhouette's middle in x and y becomes the target)
    float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f, r2 = 0;
    std::vector<float> v(3 * n);
    for (size_t i = 0; i < n; i++) {
        const V3 q = sub(V3{xyz[3 * i], xyz[3 * i + 1], xyz[3 * i + 2]}, box_c);
        for (int r = 0; r < 3; r++) v[3 * i + r] = m.view[4 * r] * q.x + m.view[4 * r + 1] * q.y + m.view[4 * r + 2] * q.z;
        x0 = std::min(x0, v[3 * i]), x1 = std::max(x1, v[3 * i]), y0 = std::min(y0, v[3 * i + 1]), y1 = std::max(y1, v[3 * i + 1]);
        r2 = std::max(r2, dot(q, q));
    }
    const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
    const float t = std::tan(c.fovy / 2) * fill;
    float dist = 0;
    for (size_t i = 0; i < n; i++)   // (a point at view-plane offset (x, y) and towards-camera z fits when |x| <= (d - z) aspect t)
        dist = std::max({dist, std::fabs(v[3 * i] - cx) / (aspect * t) + v[3 * i + 2], std::fabs(v[3 * i + 1] - cy) / t + v[3 * i + 2]});
    dist /= std::max(zoom, 1e-3f);
    const float r = std::sqrt(r2);
    // (not inside the model: at least a little past the nearest point)
    float zmax = 0;
    for (size_t i = 0; i < n; i++) zmax = std::max(zmax, v[3 * i + 2]);
    dist = std::max(dist, zmax + 0.02f * std::max(r, 1e-3f));
    V3 tgt = box_c;
    const V3 ax{m.view[0], m.view[1], m.view[2]}, ay{m.view[4], m.view[5], m.view[6]};
    tgt = V3{tgt.x + ax.x * cx + ay.x * cy, tgt.y + ax.y * cx + ay.y * cy, tgt.z + ax.z * cx + ay.z * cy};
    std::copy(&tgt.x, &tgt.x + 3, c.target);
    c.eye[0] = tgt.x + dir.x * dist, c.eye[1] = tgt.y + dir.y * dist, c.eye[2] = tgt.z + dir.z * dist;
    c.near = std::max(dist - 2 * r, dist * 0.001f), c.far = dist + 2 * r;
    return c;
}

BlankScene::BlankScene() {
    // (the sun's direction comes from the world's WorldParam (main_light_travel), the palette's values from apply
    // (palette_scene); until then the light travels straight down, white, intensity 1, EV = 0)
    sun_travel[1] = -1;
    for (float& c : sun_color) c = 1;
    // (k and p from the captured HdrComposeParam: the capture settles k = p = 1; the Model shaders apply the exposure)
    exposure_k = layout::kSageRoomHdrComposeParam[14], bloom_p = layout::kSageRoomHdrComposeParam[13];
}

void BlankScene::apply(const PaletteScene& p) {
    std::copy(p.tonemap_m, p.tonemap_m + 12, tonemap_m);
    ev = p.ev, ev_adapted = p.ev_adapted;
    std::copy(p.sun_color, p.sun_color + 3, sun_color);
    sun_intensity = p.sun_intensity;
    std::copy(p.sky_ambient, p.sky_ambient + 3, sky_ambient);
    std::copy(p.ground_ambient, p.ground_ambient + 3, ground_ambient);
    hemi_alpha[0] = p.hemi_alpha[0], hemi_alpha[1] = p.hemi_alpha[1];
    bounce[0] = p.bounce_directional, bounce[1] = p.bounce_sky;
    std::copy(p.cube_ambient, p.cube_ambient + 4, cube_ambient);
    rain_exposure = p.rain_exposure, humidity_wet = p.humidity_wet;
    // (the cube mean, +0x80..+0x8c: zeros, the words exposure_light_readback zeroes; cube_map_probe_analyze adds into them
    // on the GPU when the renderer runs the env cube (env_cube_exposure_pass 0x802952b0, from pass_env_cube_compute
    // 0x80295060))
    std::fill(cube_mean, cube_mean + 4, 0.0f);
    bloom_threshold = p.bloom_threshold, bloom_intensity = p.bloom_intensity, bloom_clamp = p.bloom_clamp;
}

std::string BlankScene::apply_lights(const LightSet& ls, const PaletteScene& p) {
    std::string list;
    const auto set = [&](SetLight& L, const EnvLight& e, float palette) {
        if (!e.have) return;
        const float I = std::isnan(palette) ? e.intensity : palette;
        L.have = true, L.view = e.view_coordinate;
        for (int k = 0; k < 4; k++) L.color[k] = e.color[k] * I;
        std::copy(e.direction, e.direction + 3, L.direction);
        char b[96];
        std::snprintf(b, sizeof b, "%s%s x %g%s", list.empty() ? "" : ", ", e.name.c_str(), I, std::isnan(palette) ? "" : " (palette)");
        list += b;
    };
    set(light_sub, ls.entry[2], p.sub_chara_light);
    set(light_field_obj, ls.entry[3], p.field_obj_light);
    set(light_item, ls.entry[4], NAN);
    set(light_item_sub, ls.entry[5], NAN);
    set(light_add_spec, ls.entry[8], p.add_spec_light);
    return list;
}

size_t BlankScene::block_size(const UniformBlock& blk) {
    if (blk.name == "gsys_context") return ctx::kBound;
    if (blk.name == "gsys_environment") return env::kBound;
    if (blk.name == "gsys_shape") return shp::kBound;
    if (blk.name == "gsys_skeleton") return 13440;   // (the size of the skeleton palette the game binds: 280 3x4 matrices)
    return std::max<size_t>(blk.size, 256);
}

bool BlankScene::system_handle(const std::string& sampler, uint32_t& handle) {
    const auto it = systex_handles.find(sampler);
    if (it == systex_handles.end()) return false;
    handle = it->second;
    return true;
}

void BlankScene::material(const UniformBlock& blk, const DrawContext& d, std::vector<uint8_t>& bytes) {
    // (region G on the port wrote the material's copy of the frame (ubo_material_copy_write 0x8009b7b0 on the handed-over
    // material, hr/cull_shapes_port.h PortUnitBlocks::materials): the block as the engine's copy holds it)
    if (d.unit_material && !d.unit_material->empty()) {
        std::memcpy(bytes.data(), d.unit_material->data(), std::min(bytes.size(), d.unit_material->size()));
        return;
    }
    // (the material's block as ubo_param_dirty_write 0x814f2c80 writes it, hr/port/block/param_dirty.h: every param with a
    // place in the block, through its converter (f_814ec300's table by type) or the plain copy, from the material's value
    // store: the file's param data with the setter calls game logic made on the instance's unit over it
    // (model_unit_material_param_set 0x80513400 stores the value at the record's +0x10 offset). I: the copy holds the
    // writes of every param by the frame (the setup writes them all once); the other words stay the archive's defaults)
    if (d.res_material && d.res_material->assign && d.res_material->param_data) {
        const Material& rm = *d.res_material;
        const ShaderAssign& a = *rm.assign;
        const size_t n = a.params.size();
        std::vector<uint8_t> store(rm.param_data, rm.param_data + a.param_size);
        if (const auto u = material_params.find(d.instance); u != material_params.end())
            for (const auto& [k, v] : u->second)
                if (k.first == d.material && k.second < n && a.params[k.second].offset + v.size() <= store.size())
                    std::memcpy(store.data() + a.params[k.second].offset, v.data(), v.size());
        // (the unit's value store as the mirror read it at the hand-over, parameter ~0: every write since the unit's
        // creation, over the setter calls the mirror saw)
        if (const auto u = material_params.find(d.instance); u != material_params.end())
            if (const auto w = u->second.find({d.material, ~0u}); w != u->second.end())
                std::memcpy(store.data(), w->second.data(), std::min(w->second.size(), store.size()));
        std::vector<port::block::ParamRecord> recs(n);
        std::vector<int32_t> dst(n, -1);
        std::vector<uint32_t> mask((n + 31) / 32, 0), none((n + 31) / 32, 0);
        for (size_t i = 0; i < n; i++) {
            const ShaderParam& sp = a.params[i];
            recs[i].value_offset = sp.offset, recs[i].type = (uint8_t)sp.type;
            if (sp.type >= 0x1c && sp.type - 0x1c < 4) recs[i].converter = port::block::kConverterByType[sp.type - 0x1c];
            // (M+0x60: the param's offset in the block, by the archive's reflection: the member of its name)
            for (const BlockMember& bm : blk.members)
                if (bm.name == sp.name && bm.offset >= 0) dst[i] = bm.offset;
            if (dst[i] >= 0 && (size_t)dst[i] < bytes.size()) mask[i >> 5] |= 1u << (i & 31);
        }
        port::block::ParamTable table;
        table.records = recs.data(), table.count = (uint16_t)n;
        const port::block::ParamTable* tp = &table;
        port::block::MaterialShading shading;
        shading.table = &tp, shading.block_offsets = dst.data(), shading.shared_mask = none.data();
        port::block::Material pm;
        pm.shading = &shading, pm.values = store.data();
        // (the writer writes up to 0x30 bytes a param: room past the block's end, cut after)
        const size_t size = bytes.size();
        bytes.resize(size + 0x40, 0);
        const std::vector<uint8_t> before(bytes.begin(), bytes.begin() + size);
        port::block::ubo_param_dirty_write(pm, bytes.data(), mask.data());
        bytes.resize(size);
        // (gsys_alpha_test_ref_value keeps the model load's word: the render info gsys_alpha_test_value over the param,
        // hr/model.cpp after material_block (C: every game block read holds the render info's value))
        for (const BlockMember& bm : blk.members)
            if (bm.name == "gsys_alpha_test_ref_value" && bm.offset >= 0 && (size_t)bm.offset + 4 <= size)
                std::memcpy(bytes.data() + bm.offset, before.data() + bm.offset, 4);
    }
    // (a baked instance: gsys_material_id = the shape's material index, which selects its record (bake.h))
    if (const auto b = bake_words.find(d.instance); b != bake_words.end() && (b->second.first >> 30 == 2 || b->second.second >> 30 == 2))
        for (const BlockMember& m : blk.members)
            if (m.name == "gsys_material_id" && m.offset >= 0 && (size_t)m.offset + 4 <= bytes.size()) std::memcpy(bytes.data() + m.offset, &d.material, 4);
    if (!captured_material || !d.label) return;
    const auto it = captured_draws.find({d.instance, *d.label});
    if (it == captured_draws.end()) return;
    for (const BlockMember& m : blk.members)
        if ((m.name == "gsys_material_id" || m.name == "p_world_wind_affect_ratio" || m.name == "p_stop_effect_color_scale") && m.offset >= 0 &&
            (size_t)m.offset + 4 <= bytes.size() && (size_t)m.offset + 4 <= it->second.c5.size())
            std::memcpy(bytes.data() + m.offset, it->second.c5.data() + m.offset, 4);
}

void BlankScene::block(const UniformBlock& blk, const FrameContext& f, const DrawContext& d, std::vector<uint8_t>& out) {
    // (--captured-storage also takes the frame-wide blocks by name: gsys_context, gsys_environment)
    if (const auto it = captured_storage.find(blk.name); it != captured_storage.end()) {
        std::copy_n(it->second.begin(), std::min(it->second.size(), out.size()), out.begin());
        return;
    }
    // (debugging aid: ZOO_PATCH="gsys_context:0x940-0x980,gsys_environment:0x700-0x720" copies those byte ranges
    // from the --captured-storage entry "cap_<block>" over the zoo's block; blocks: gsys_context, gsys_environment,
    // gsys_scene_material)
    auto patch = [&](const std::string& name) {
        const char* e = std::getenv("ZOO_PATCH");
        const auto c = captured_storage.find("cap_" + name);
        if (!e || c == captured_storage.end()) return;
        std::string s = e;
        for (size_t p = 0; p < s.size();) {
            size_t q = s.find(',', p);
            if (q == std::string::npos) q = s.size();
            const std::string item = s.substr(p, q - p);
            p = q + 1;
            const size_t colon = item.find(':'), dash = item.find('-');
            if (colon == std::string::npos || dash == std::string::npos || item.substr(0, colon) != name) continue;
            const size_t lo = std::stoul(item.substr(colon + 1, dash - colon - 1), nullptr, 0), hi = std::stoul(item.substr(dash + 1), nullptr, 0);
            for (size_t i = lo; i < hi && i < out.size() && i < c->second.size(); i++) out[i] = c->second[i];
        }
    };
    if (blk.name == "gsys_context") return context(f, out), patch(blk.name);
    if (blk.name == "gsys_environment") {
        environment(out);
        if (captured_env) put(out, 0, layout::sage_room_capture::kEnvWords, sizeof layout::sage_room_capture::kEnvWords);
        patch(blk.name);
        return;
    }
    if (blk.name == "gsys_scene_material" && captured_env) {
        put(out, 0, layout::sage_room_capture::kSceneMaterialC7Words, sizeof layout::sage_room_capture::kSceneMaterialC7Words);
        return;
    }
    if (blk.name == "gsys_shape") {   // (the world matrix, and zeros: record index and flags 0 skip the storage lookups)
        put(out, shp::world__world, d.world, sizeof d.world);
        put(out, shp::world_offset__world_offset, d.world_offset, sizeof d.world_offset);
        put(out, shp::f34, &d.shape_seed, 4);   // (f_800a9540 0x800a97c8..0x800a9864: the per-model random)
        // (a unit's shape without skin weights: f_8009ba60 shape_world_write_units writes the world rows (+0x00..+0x2c) as the
        // transpose of the bone's world matrix, +0x30 = b[res+0x5a] (FSHP +0x5a, the skin weight count) and the world offset
        // from the staging (+0x40), through f_814e86b0 (hr/port/block/shape_world_block.h); the bone's world is the draw's world (the
        // instance's root times the shape's bone, less the offset). A skinned shape's words stay the ones above. I:
        // [model+0x78] bit 0 is 0 (not handed over); the per-view (billboard) shapes, b[item+0xd], are not told apart here)
        if (d.unit_block && out.size() >= 0x100) {
            // (cull_cpu_shapes region G on the port wrote the unit's block for the frame (hr/cull_shapes_port.h
            // cull_port_unit_blocks): shape_world_write_units' words from the bone world the game's skeleton pass left)
            std::memcpy(out.data(), d.unit_block, 0x34);
            std::memcpy(out.data() + 0x40, d.unit_block + 0x40, std::min<size_t>(d.unit_staging, 0xc0));
        } else if (d.res_shape) {
            const Shape& rs = *d.res_shape;
            port::block::ShapeRes res;
            res.bone = rs.bone, res.block_word_30 = rs.skin_count;
            port::block::ShapeItem item;
            item.res = &res, item.enabled = 1, item.staging = (const uint8_t*)d.world_offset, item.staging_size = sizeof d.world_offset;
            std::vector<port::block::Mat44> world((size_t)rs.bone + 1);
            for (int r = 0; r < 3; r++)
                for (int j = 0; j < 4; j++) world[rs.bone].c[j][r] = d.world[4 * r + j];
            world[rs.bone].c[3][3] = 1;
            port::block::Skeleton skel;
            skel.world = world.data();
            port::block::ShapeModel model;
            model.shape_count = 1, model.skeleton = &skel, model.items = &item;
            if (out.size() >= 0x100) {
                g_shape_block = out.data();
                port::render::shape_world_write_units(model, 0);
                g_shape_block = nullptr;
            }
        }
        // (+0x90 and +0xf0: (1, 1, 1, 1) in every colour-pass draw of the Sage Room capture (C: texdump2_sage, 234 draws of
        // 9 materials). +0xf0 scales the lit colour: left 0, the props' and floors' colour was black but for their
        // emission (found by bisecting with --captured-shape); its name is not in the layout)
        const float one4[4] = {1, 1, 1, 1};
        put(out, shp::extra + 0x10, one4, sizeof one4);
        put(out, shp::extra + 0x70, one4, sizeof one4);
        put(out, shp::f60, one4, 4);   // (1 in every captured draw; left 0, the far water's and the water cubes' colour is black)
        if (const auto b = bake_words.find(d.instance); b != bake_words.end()) {   // (the bake's records, bake.h)
            put(out, shp::extra__user2_record_d0, &b->second.first, 4);
            put(out, shp::extra__user2_record_d1, &b->second.second, 4);
        }
        if (captured_shape && d.label)
            if (auto it = captured_draws.find({d.instance, *d.label}); it != captured_draws.end() && !it->second.c4.empty()) {
                std::vector<uint8_t> c4 = it->second.c4;   // (the game's world rows are relative to its +0x40 offset: both taken)
                c4.resize(std::min(c4.size(), out.size()));
                for (uint32_t o : {0x84u, 0x88u})
                    if (o + 4 <= c4.size()) std::memcpy(c4.data() + o, out.data() + o, 4);
                std::memcpy(out.data(), c4.data(), c4.size());
            }
        return;
    }
    if (blk.name == "gsys_scene_material") {   // (c7: the neutrals by the archive's member names; the rest 0)
        // (p_dynamic_exposure = min(EV'/18 + 1/9, 1), exposure_env_set f_803e16a0, C)
        const float dyn = std::min(ev_adapted / 18 + 1.0f / 9, 1.0f);
        for (const layout::NamedValue& v : layout::kSceneMaterialNeutral)
            for (const BlockMember& m : blk.members)
                if (m.name == v.name && m.offset >= 0) put(out, (uint32_t)m.offset, m.name == "p_dynamic_exposure" ? &dyn : &v.value, 4);
        patch(blk.name);
        return;
    }
    if (blk.name == "gsys_skeleton" && d.palette) {   // (the palette: 3x4 row-major entries, 48 bytes each)
        put(out, 0, d.palette->data(), std::min(out.size(), d.palette->size() * 4));
        return;
    }
    // (the rest: zeros)
}

void BlankScene::context(const FrameContext& f, std::vector<uint8_t>& out) const {
    const float aspect = (float)f.width / (float)f.height;
    // (a cube face (face_camera): the face camera's matrices and scalars, not the sample's or the capture's)
    const Camera& camera = face_camera ? *face_camera : this->camera;
    const Matrices m = matrices_of(camera, aspect);
    // m0 and m4 (last frame's m0: a static camera)
    for (uint32_t base : {ctx::matrices, ctx::prev_matrices}) {
        put(out, base - ctx::matrices + ctx::matrices__view, m.view, sizeof m.view);
        put(out, base - ctx::matrices + ctx::matrices__view_proj, m.view_proj, sizeof m.view_proj);
        put(out, base - ctx::matrices + ctx::matrices__proj, m.proj, sizeof m.proj);
        put(out, base - ctx::matrices + ctx::matrices__inv_view, m.inv_view, sizeof m.inv_view);
    }
    // m1: depth and projection scalars
    const float n = camera.near, fa = camera.far, t = std::tan(camera.fovy / 2), a = aspect;
    putf(out, ctx::depth_params__near, {n});
    putf(out, ctx::depth_params__far, {fa});
    putf(out, ctx::depth_params__near_over_far, {n / fa});
    putf(out, ctx::depth_params__one_minus_near_over_far, {1 - n / fa});
    putf(out, ctx::depth_params__inv_far_minus_near, {1 / (fa - n)});
    putf(out, ctx::depth_params__near_over_far_minus_near, {n / (fa - n)});
    putf(out, ctx::depth_params__aspect, {a});
    putf(out, ctx::depth_params__inv_aspect, {1 / a});
    putf(out, ctx::depth_params__far_minus_near, {fa - n});
    putf(out, ctx::depth_params__inv_one_minus_near_over_far, {1 / (1 - n / fa)});
    putf(out, ctx::depth_params__minus_one_or_inv_range, {-1.0f});   // (STOPGAP(cam-range-sign): -1 when g_84e9f6c0 == 0, else 1 / (f - n); the
                                                                     // global's writer is untraced, taken as 0)
    putf(out, ctx::depth_params__inv_tan_half_fov_x, {1 / (a * t)});
    putf(out, ctx::depth_params__tan_half_fov_x, {a * t});
    putf(out, ctx::depth_params__tan_half_fov_y, {t});
    putf(out, ctx::depth_params__fovy, {camera.fovy});
    putf(out, ctx::depth_params__inv_tan_half_fov_y, {1 / t});
    // m2: the render and output sizes (the same: no dynamic resolution); m3 their ratios
    const float w = (float)f.width, h = (float)f.height;
    putf(out, ctx::target_size__render_size, {w, h, 1 / w, 1 / h});
    putf(out, ctx::target_size__output_size, {w, h, 1 / w, 1 / h});
    // m3 (the layout's "dynres_ratios"): four clock phases, job_scheduler 0x80082c60..0x80082cd8 writes t_i / P_i
    // (r+0x3bdc + 8i / r+0x3bd8 + 8i). dynres_a 0x8034de6c advances each t_i by the frame step, less P_i while t_i >= P_i;
    // P = (600, 3600, 216000, 120) (job_list_build_b 0x80c7dbc0, f_80dd9190). The sample's captured phases (history
    // state), else the start's (t = 0)
    putf(out, ctx::dynres_ratios, {clocks[0], clocks[1], clocks[2], clocks[3]});
    // (m5 / m6, the projection shadows: written below, after the final inverse view)
    putf(out, ctx::shadow_cascade_splits, {1e30f, 1e30f, 1e30f, 1e30f});   // (splits far beyond the scene)
    // m9: 1 / the cascade's size (C: 1/1600 captured): the zoo's cascade is the 1x1 neutral
    putf(out, ctx::shadow_texel_scale, {1.0f, 1.0f});
    // m12: cube decode (1, 1, 1, 1), as captured in both scenes (the code default is (1024, 4, 1, 1)), a black cube map
    putf(out, ctx::cube_decode__cube_scale, {1.0f, 1.0f, 1.0f, 1.0f});
    // m14 = 0; m15 (frame, 0); m16 (1, 0, 0, 0); m18 (0, 2.0). STOPGAP(m20-zero): m20 (0x920) stays 0; no writer is
    // found (captured {1/w, 1/h', 1, 1, 1, h'/h, 0, 1}, h' = 1088)
    putu(out, ctx::frame, {f.frame, 0});
    // (the game's clocks handed over: m3 and m15 as job_scheduler's B693 0x80082c60..0x80082d28 writes them,
    // hr/port/render/job_scheduler.h: the phases t_i / P_i, and the frame word, here hr's frame number in place of
    // w[[g_84e9fc78]+0xc])
    if (have_clock_scene && out.size() >= ctx::frame + 8) {
        port::view::MemberEntry entries[16] = {};
        entries[3].offset = ctx::dynres_ratios, entries[15].offset = ctx::frame;
        const port::view::MemberLayout members{entries};
        port::view::SceneView view;
        view.block.layout = &members, view.block.current_cpu = (uint64_t)(uintptr_t)out.data();
        port::render::ViewElement e;
        e.view = &view;
        port::render::SchedulerScene sched;
        sched.clocks = &clock_scene;
        port::render::SchedulerGlobals g;
        g.frame_counter = f.frame;
        port::render::view_block_clocks_write(sched, e, g);
    }
    putf(out, ctx::channel_select, {1, 0, 0, 0});
    putf(out, ctx::view_flags__view_2ec, {2.0f});
    // m19: the default (I: f_80364ee0's, which f_8007b3c0 overwrites for some views): 16 zero bytes and a 3x4 identity
    // (STOPGAP(m19-default): the Sage Room's captured words 0..15),
    // then 18 x (0, 0, 0, 1). The debug colour table the Sage Room's main view holds is per-view data, not the default
    put(out, ctx::m19_default_identity, layout::sage_room_capture::kCamera_m19, 16 * 4);
    for (uint32_t i = 0; i < 18; i++) putf(out, ctx::m19_default_identity + 16 * 4 + 16 * i, {0, 0, 0, 1});
    // m21: the light cluster grid's defaults, a 1x1x1 grid with no words per tile: no local light
    putu(out, ctx::light_cluster_grid__dim_y, {1, 1, 0, 0});
    putu(out, ctx::light_cluster_grid__dim_x, {1, 1});
    putf(out, ctx::light_cluster_grid__default_0p1, {0.1f});
    putf(out, ctx::light_cluster_grid + 0x40, {1.0f, 1.0f});
    putu(out, ctx::light_cluster_grid + 0x48, {1, 1});
    putf(out, ctx::light_cluster_grid__default_10000, {10000.0f, 1.0f});
    putf(out, ctx::light_cluster_grid__default_1000, {1000.0f, 1.0f});
    // m22: near, far, the projection (the meshlet task stage's culling; the model stages do not read it)
    putf(out, ctx::frustum_depth__near, {n, fa, a, 1 - n / fa});
    put(out, ctx::frustum_depth__view, m.view, sizeof m.view);
    put(out, ctx::frustum_depth__inv_view, m.inv_view, sizeof m.inv_view);
    put(out, ctx::frustum_depth__proj, m.proj, sizeof m.proj);
    put(out, ctx::frustum_depth__inv_proj, m.inv_proj, sizeof m.inv_proj);
    putf(out, ctx::frustum_depth__near_times_far, {n * fa});
    // (m22's scalars after near and far (the AglDepthBufferExView layout; the Sage Room capture's words
    // reproduce from n, f, the aspect and the fov): +0x08 aspect, +0x0c 1 - n/f, +0x18 f - n (mRange), +0x1c n/f, +0x20
    // 1 - n/f, +0x24 f/n - 1, +0x28 1/f (captured 4e-5 = 1/25000), +0x2c 1/(1 - n/f), +0x30 tan(fovx/2), +0x34
    // tan(fovy/2) (mTanFovyHalf), +0x38 fovy, +0x3c 1; +0x200 f, +0x204 -(f - n), +0x208 n, +0x20c 1/(1 - n/f), +0x210 -1,
    // +0x214 1 (the depth -> view distance: n f / (f - d (f - n)), with +0x220 = n f). The fog composite reads +0x18,
    // +0x1c, +0x34, +0x200, +0x204, +0x220)
    putf(out, ctx::frustum_depth + 0x08, {a, 1 - n / fa});
    // (+0x1c and +0x28 (C from the captured bytes): n/(f-n) and 1/(f-n),
    // mRangeInv, which the game's linear depth programs read; and +0x1e0..+0x1fc, which they and SSAO's detect read:
    // -2at, 2t, at(1 - P[0][2]), t(1 - P[1][2]), 1/a (0.5625 captured, I: which ratio), 1/(at), 1/t, mRawDepthDirection 1 (not reversed))
    putf(out, ctx::frustum_depth + 0x18, {fa - n, n / (fa - n), 1 - n / fa, fa / n - 1, 1 / (fa - n), 1 / (1 - n / fa), a * t, t, camera.fovy, 1});
    putf(out, ctx::frustum_depth + 0x1e0, {-2 * a * t, 2 * t, a * t * (1 - m.proj[2]), t * (1 - m.proj[6]), 1 / a, 1 / (a * t), 1 / t, 1});
    putf(out, ctx::frustum_depth + 0x200, {fa, -(fa - n), n, 1 / (1 - n / fa), -1, 1});
    // m23: the occlusion grid's default header
    putu(out, ctx::occlusion_depth_grid__grid_header, {1, 1});
    putf(out, ctx::occlusion_depth_grid__grid_scale, {1.0f, 1.0f});
    // (m24, m25: zeros, with the shadow textures bound as lit)
    if (shadows) {   // (the sun's shadow (sun_shadow_view_update f_80731040): c3 m7 = m25 +0 the cascades' view -> texture matrices (the 4th (0, .., 1)
                     // as captured), m8 = m25 +0x110 the splits, m25 +0x100 the map's size, m9 = m25 +0x120 the texel size)
        const float S = (float)SunShadow::kSize, inv = 1.0f / S;
        float m[4][16] = {};
        for (int i = 0; i < SunShadow::kCascades; i++) std::memcpy(m[i], shadow.tex_from_view[i], sizeof m[i]);
        m[3][15] = 1;
        put(out, ctx::shadow_cascade_matrices, m, sizeof m);
        put(out, ctx::shadow_block__cascade_matrices, m, sizeof m);
        putf(out, ctx::shadow_block__cascade_size, {S, S, inv, inv});
        put(out, ctx::shadow_block__cascade_splits, shadow.splits, sizeof shadow.splits);
        put(out, ctx::shadow_cascade_splits, shadow.splits, sizeof shadow.splits);
        putf(out, ctx::shadow_block__cascade_splits + 0x10, {inv, inv});   // (the PCF offset, 0x3160)
        putf(out, ctx::shadow_texel_scale, {inv, inv});
    }
    if (shadows && static_on)   // (the static depth shadow's world -> texture matrix: c3 0x3170, read by the mask's A)
        put(out, ctx::shadow_block__static_depth_shadow_proj, statics.tex, sizeof statics.tex);
    if (sample_camera && !captured_camera && !face_camera) {   // (the sample's m0; m22's view, inverse view and projection from it)
        put(out, ctx::matrices, sample_m0, sizeof sample_m0);
        put(out, ctx::prev_matrices, sample_m0, sizeof sample_m0);
        put(out, ctx::frustum_depth__view, sample_m0, 12 * 4);
        put(out, ctx::frustum_depth__inv_view, sample_m0 + 44, 12 * 4);
        put(out, ctx::frustum_depth__proj, sample_m0 + 28, 16 * 4);
    }
    if (captured_camera && !face_camera) {   // (the capture's matrices and depth scalars (near 0.1, far 25000, fovy 50 degrees, 16:9))
        namespace cap = layout::sage_room_capture;
        put(out, ctx::matrices, cap::kCamera_m0, sizeof cap::kCamera_m0);
        put(out, ctx::prev_matrices, cap::kCamera_m0, sizeof cap::kCamera_m0);
        put(out, ctx::depth_params, cap::kCamera_m1, sizeof cap::kCamera_m1);
        put(out, ctx::frustum_depth, cap::kCamera_m22, sizeof cap::kCamera_m22);
    }
    // (m5: an enabled item's world rows times the final inverse view, as [[mod+8]+0x1f58] == 1 in every capture; m6 its
    // weight. ubo_shadow_cascade_write 0x80425950: a disabled item has the identity rows (0x83e40760, 0x83e414a0,
    // 0x83e40ba0) and weight 1. A cube face's context holds neither: m5 and m6 are 0 in the HF capture's cube draws
    // (verify_hf_batch, every matched face draw); the writer that leaves them so is not read)
    if (face_camera) return;
    putf(out, ctx::projection_tex_params, {1, 1, 0, 0});
    const struct {
        bool on;
        const float* world;
        float weight;
        uint32_t at;
    } items[2] = {{proj_a_on, proj_a_world, proj_a_weight, ctx::projection_tex_matrices__projection0_uvw_rows},
                  {proj_b_on, proj_b_world, proj_b_weight, ctx::projection_tex_matrices__projection1_uvw_rows}};
    for (int i = 0; i < 2; i++) {
        if (!items[i].on) {
            putf(out, items[i].at, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0});
            continue;
        }
        float iv[12];
        std::memcpy(iv, out.data() + ctx::matrices__inv_view, sizeof iv);
        float rows[12];
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 4; c++) {
                const float* w = items[i].world + 4 * r;
                rows[4 * r + c] = w[0] * iv[c] + w[1] * iv[4 + c] + w[2] * iv[8 + c] + (c == 3 ? w[3] : 0.0f);
            }
        put(out, items[i].at, rows, sizeof rows);
        putf(out, ctx::projection_tex_params + 4 * i, {items[i].weight});
    }
    // (the main view's block as the engine computed it, handed over (engine-c3, docs/graphics/zoo-inputs.md
    // "Engine-computed inputs"): it replaces the words above. STOPGAP(c3-tail-words): +0x940..+0x99c keep hr's own (m21:
    // the renderer puts its cluster header there when W1 ran, Renderer::cluster_m21; the captures' default is the host's
    // two-frame lag: ubo_view_camera_write's copy follows ubo_model_scene_view_write's default in the same copy),
    // where the game drew 1 / 0 / 10000 / 1000 and the engine's copy holds other values)
    if (!engine_c3.empty()) {
        const size_t n = std::min(engine_c3.size(), out.size()), a = std::min<size_t>(0x940, n), b = std::min<size_t>(0x9a0, n);
        std::memcpy(out.data(), engine_c3.data(), a);
        if (n > b) std::memcpy(out.data() + b, engine_c3.data() + b, n - b);
    }
    if (shadows && shadow_words_on) {   // (the cascade words on the ports, hr/shadow_port.h: m25 whole, m7, m8, m9 from it)
        put(out, ctx::shadow_block__cascade_matrices, shadow_words, sizeof shadow_words);
        put(out, ctx::shadow_cascade_matrices, shadow_words, 0x100);
        put(out, ctx::shadow_cascade_splits, shadow_words + 0x110 / 4, 0x10);
        put(out, ctx::shadow_texel_scale, shadow_words + 0x120 / 4, 8);
    }
}

uint32_t BlankScene::shadow_words_engine_equal(const float* w, uint32_t& n, std::string* detail) const {
    uint32_t eq = 0;
    n = 0;
    auto cmp = [&](const char* name, uint32_t at, const void* p, size_t len) {
        n++;
        if (engine_c3.size() < at + len) return;
        if (!std::memcmp(engine_c3.data() + at, p, len)) return void(eq++);
        if (!detail) return;
        int shown = 0;
        *detail += std::string(" ") + name + ":";
        for (size_t i = 0; i < len && shown < 4; i += 4) {
            uint32_t a, b;
            std::memcpy(&a, engine_c3.data() + at + i, 4), std::memcpy(&b, static_cast<const uint8_t*>(p) + i, 4);
            if (a == b) continue;
            float fa, fb;
            std::memcpy(&fa, &a, 4), std::memcpy(&fb, &b, 4);
            char t[96];
            std::snprintf(t, sizeof t, " +%#zx engine %.9g port %.9g", i, fa, fb);
            *detail += t, shown++;
        }
    };
    cmp("m7", ctx::shadow_cascade_matrices, w, 0x100);
    cmp("m8", ctx::shadow_cascade_splits, w + 0x110 / 4, 0x10);
    cmp("m9", ctx::shadow_texel_scale, w + 0x120 / 4, 8);
    cmp("m25", ctx::shadow_block__cascade_matrices, w, 0x128);
    return eq;
}

void BlankScene::prepare_shadow(float aspect) {
    shadows = true;
    ShadowCamera sc;
    if (captured_camera) {   // (the capture's m0 (view; projection at +0x70) and m1 (near, far))
        namespace cap = layout::sage_room_capture;
        std::memcpy(sc.view, cap::kCamera_m0, sizeof sc.view);
        std::memcpy(sc.proj, cap::kCamera_m0 + 28, sizeof sc.proj);
        std::memcpy(&sc.near, cap::kCamera_m1, 4), std::memcpy(&sc.far, cap::kCamera_m1 + 1, 4);
        // (the focus: the eye -> look-at distance, the look-at above the player (env m9 0x230) along the forward
        // (STOPGAP(shadow-focus): 3.5, as shadow_cascade_fit.py recovers it from the captures; the game's is the depth
        // grid's measured depth, smoothed over frames (shadows.md "Recipe: the focus distance"))
        float p[3], iv[12];
        std::memcpy(p, cap::kEnvWords + 0x230 / 4, sizeof p);
        std::memcpy(iv, cap::kCamera_m0 + 44, sizeof iv);
        const float fx = -sc.view[8], fzz = -sc.view[10];
        sc.focus = (fx * (p[0] - iv[3]) + fzz * (p[2] - iv[11])) / (fx * fx + fzz * fzz);
    } else {
        const Matrices m = matrices_of(camera, aspect);
        std::memcpy(sc.view, m.view, sizeof sc.view), std::memcpy(sc.proj, m.proj, sizeof sc.proj);
        if (sample_camera) std::memcpy(sc.view, sample_m0, sizeof sc.view), std::memcpy(sc.proj, sample_m0 + 28, sizeof sc.proj);
        sc.near = camera.near, sc.far = camera.far;
        const V3 d = sub(V3{camera.target[0], camera.target[1], camera.target[2]}, V3{camera.eye[0], camera.eye[1], camera.eye[2]});
        sc.focus = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        if (sample_camera && !std::isnan(sample_shadow_focus))   // (the sample's captured focus: history state)
            sc.focus = sample_shadow_focus;
        else if (sample_camera && sample_have_look_at) {   // (STOPGAP(shadow-focus): the look-at's distance along the forward)
            const float* iv = sample_m0 + 44;
            const float fx = -sc.view[8], fzz = -sc.view[10];
            sc.focus = (fx * (sample_look_at[0] - iv[3]) + fzz * (sample_look_at[2] - iv[11])) / (fx * fx + fzz * fzz);
        }
    }
    shadow_focus = sc.focus;
    const V3 travel = norm(V3{sun_travel[0], sun_travel[1], sun_travel[2]});
    const float t[3] = {travel.x, travel.y, travel.z};
    sun_shadow_setup(sc, t, shadow);
}

void BlankScene::cube_eye(float out[3]) const {
    // (STOPGAP(cube-eye). Entry +0x178: its writer is not found. The face cameras' eye is the unit's
    // +0x278 (env_cube_frame_setup 0x8035dbb0), = [[scene]+0xbf0]+0x20 (env_cube_unit_position 0x8034d910); that
    // object's writer is not found either. The captures put it at the camera's look-at
    // point as the sun shadow's focus finds it (prepare_shadow): the eye moved by the focus along the horizontal forward,
    // its y the eye's (the six env cube captures; sample_kokiri_day / sample_dekutree's cube sky view blocks). I)
    float view[12], e[3], look[3];
    if (captured_camera) {
        namespace cap = layout::sage_room_capture;
        std::memcpy(view, cap::kCamera_m0, sizeof view);
        for (int k = 0; k < 3; k++) std::memcpy(e + k, cap::kCamera_m0 + 44 + 3 + 4 * k, 4);
        std::memcpy(look, cap::kEnvWords + 0x230 / 4, sizeof look);
    } else {
        const Matrices m = matrices_of(camera, 1);
        std::memcpy(view, sample_camera ? sample_m0 : m.view, sizeof view);
        std::copy(camera.eye, camera.eye + 3, e);
        std::copy(sample_camera && sample_have_look_at ? sample_look_at : camera.target, (sample_camera && sample_have_look_at ? sample_look_at : camera.target) + 3, look);
    }
    const float fx = -view[8], fz = -view[10], h = fx * fx + fz * fz;
    const float focus = h > 0 ? (fx * (look[0] - e[0]) + fz * (look[2] - e[2])) / h : 0;
    out[0] = e[0] + focus * fx, out[1] = e[1], out[2] = e[2] + focus * fz;
}

bool BlankScene::eye(float out[3]) {
    if (captured_camera) {   // (the inverse view's translation, m0 +0xb0 rows)
        float iv[12];
        std::memcpy(iv, layout::sage_room_capture::kCamera_m0 + 44, sizeof iv);
        out[0] = iv[3], out[1] = iv[7], out[2] = iv[11];
        return true;
    }
    std::copy(camera.eye, camera.eye + 3, out);
    return true;
}

void BlankScene::environment(std::vector<uint8_t>& out) const {
    // (the procedural struct's defaults first (layout::kProceduralDefaults), then the words the CPU writes every frame)
    for (const layout::Word& wd : layout::kProceduralDefaults) putf(out, wd.offset, {wd.value});
    if (player_wind.have) {   // (scene_env_procedural_update's stores at 0x80494bbc..0x80494c6c and 0x804982c0..0x80498350)
        const PlayerWind& w = player_wind;
        const float* p = w.player_position;
        putf(out, env::procedural__player_or_focus_pos, {p[0], p[1], p[2], w.player_param});
        putf(out, env::procedural__player_or_focus_pos + 0x10, {w.b68[0], w.b68[1], w.b68[2], w.b68[3]});
        putf(out, env::procedural__player_or_focus_pos + 0x20, {w.b68[4], w.b68[5], w.b68[6], w.b68[7]});
        putf(out, env::procedural__player_or_focus_pos + 0x30, {w.wind_speed, w.wind_direction[0], w.wind_direction[1], w.wind_direction[2]});
        putf(out, env::procedural__player_or_focus_pos + 0x70, {w.eb4, w.eb4 / 24, w.wind_clock, w.g2ac});
    }
    const V3 travel = norm(V3{sun_travel[0], sun_travel[1], sun_travel[2]});
    // (the sun's intensity as the CPU writes it: BgDifIntensity x 2^-EV' (f_803da7d0; captured: 0x04c = 18 x
    // 0.125 = 2.25, and the colour fields' .w the same intensity))
    const float e = std::exp2(-ev), ea = std::exp2(-ev_adapted);
    const float I = sun_intensity * ea;
    const float c[3] = {sun_color[0] * I, sun_color[1] * I, sun_color[2] * I};
    // m5: the world-space direction the sun's light travels; m2[0].direction its view-space form, view3x3 x m5 (C, the
    // capture)
    Matrices vm = matrices_of(camera, 1.0f);
    if (sample_camera) std::memcpy(vm.view, sample_m0, sizeof vm.view);
    if (captured_camera) std::memcpy(vm.view, layout::sage_room_capture::kCamera_m0, sizeof vm.view);
    float tv[3];
    for (int r = 0; r < 3; r++) tv[r] = vm.view[4 * r] * travel.x + vm.view[4 * r + 1] * travel.y + vm.view[4 * r + 2] * travel.z;
    putf(out, env::dir0_view_vector__dir0_world_travel, {travel.x, travel.y, travel.z});
    putf(out, env::directional_lights__direction, {tv[0], tv[1], tv[2], I});
    putf(out, env::directional_lights__color_x_intensity, {c[0], c[1], c[2], I});
    putf(out, env::directional_lights__color_x_intensity_b, {c[0], c[1], c[2], I});
    putf(out, env::ambient_light__color_x_intensity, {0, 0, 0, 1});
    // (the light set's entries, scene_env_procedural_lights 0x80493480: colour x intensity, then the per-view direction
    // with w 0. The direction normalised as volume_fog_update does (I: the per-view array's writer is not read); a world
    // direction through the view's 3x3 after it)
    const auto unit = [](const float v[3], float o[3]) {
        const float l = std::sqrt(std::fma(v[2], v[2], std::fma(v[1], v[1], v[0] * v[0])));
        const float r = l > 9.09494702e-14f ? 1.0f / l : 0.0f;
        o[0] = r * v[0], o[1] = r * v[1], o[2] = r * v[2];
    };
    const auto view_dir = [&](const SetLight& L, float o[3]) {
        float d[3];
        unit(L.direction, d);
        if (L.view) return void(std::copy(d, d + 3, o));
        for (int r = 0; r < 3; r++) o[r] = vm.view[4 * r] * d[0] + vm.view[4 * r + 1] * d[1] + vm.view[4 * r + 2] * d[2];
    };
    const auto light = [&](const SetLight& L, uint32_t color, uint32_t direction) {
        if (!L.have) return;
        float d[3];
        view_dir(L, d);
        putf(out, color, {L.color[0], L.color[1], L.color[2], L.color[3]});
        putf(out, direction, {d[0], d[1], d[2], 0});
    };
    light(light_field_obj, 0x540, 0x550);   // ([+0x18] dir_chara_field_obj: S +0x330 / +0x340)
    light(light_sub, 0x560, 0x570);         // ([+0x10] dir_chara_sub: S +0x350 / +0x360)
    light(light_item, 0x580, 0x590);        // ([+0x20] dir_chara_item: S +0x370 / +0x380)
    light(light_item_sub, 0x5a0, 0x5b0);    // ([+0x28] dir_chara_item_sub: S +0x390 / +0x3a0)
    if (light_add_spec.have) {
        // ([+0x40] dir_add_spec: 0x470 its colour x intensity; 0x480 = normalise(lerp(d_main, d_add, [scene+0x1530])), w 0
        // (0x80493714..0x8049384c). STOPGAP(add-spec-blend): the weight 0, the field captures' (0x480 = the main light's
        // view direction); Deku's capture has d_add (the weight 1 or the byte [g_84e5e258]+0x2e5 exception; neither writer
        // is read))
        const SetLight& L = light_add_spec;
        putf(out, 0x470, {L.color[0], L.color[1], L.color[2], L.color[3]});
        float d[3];
        unit(tv, d);
        putf(out, 0x480, {d[0], d[1], d[2], 0});
    }
    if (caustics.have) {
        // (scene_env_procedural_update: 0x4b0 Dir x t / FrameCycle, 0x4bc UVScale; 0x4c0..0x4c8 Color x [scene+0xe78] (0x4cc
        // is the shadow strength, below); 0x4d0 ReflectionDir x t / ReflectionFrameCycle, 0x4dc ReflectionUVScale; 0x4e0
        // Color x [scene+0xe7c])
        const Caustics& c = caustics;
        const float t = c.clock;
        putf(out, 0x4b0, {c.dir[0] * t / c.cycle, c.dir[1] * t / c.cycle, c.dir[2] * t / c.cycle, c.uv_scale});
        putf(out, 0x4c0, {c.color[0] * c.intensity, c.color[1] * c.intensity, c.color[2] * c.intensity});
        putf(out, 0x4d0, {c.refl_dir[0] * t / c.refl_cycle, c.refl_dir[1] * t / c.refl_cycle, c.refl_dir[2] * t / c.refl_cycle, c.refl_uv_scale});
        putf(out, 0x4e0, {c.color[0] * c.refl_intensity, c.color[1] * c.refl_intensity, c.color[2] * c.refl_intensity, c.color[3] * c.refl_intensity});
    }
    putf(out, 0x770, {day_clock * (1.0f / 86400.0f)});   // (the day fraction, scene_env_wm_apply 0x803dcf00)
    if (have_env_words) {   // (the words the game hands over: STOPGAP(env-2d0-table), STOPGAP(wm-env-words))
        put(out, 0x2d0, table_2d0, sizeof table_2d0);
        put(out, 0x720, wm_a08, sizeof wm_a08);
        put(out, 0x780, wm_b7c, sizeof wm_b7c);
        put(out, 0x790, wm_9e0, sizeof wm_9e0);
    }
    // (no probe SH, no ambient blend, no fog, no volume, no local lights)
    // (the exposure words, exposure_env_set f_803e16a0 from f_803da7d0 (C): 0x380 = 2^-EV (scene+0xe20 bit 0x1000 clear, as in
    // both captures), 0x384 = 2^-EV', 0x388 = 0x380 / 0x384, 0x38c = EV')
    putf(out, env::procedural__exposure, {e});
    putf(out, env::procedural__exp2_neg_ev, {ea});
    putf(out, env::procedural__exposure_ratio, {e / ea});
    putf(out, env::procedural__ev, {ev_adapted});
    // (0x3c8 / 0x3cc the SSAO fade (ssao_fade), 0x3d0 / 0x3d4 the cloud shadow's fade-in (cloud_fade))
    putf(out, env::procedural__static_shadow_fade_start, {ssao_fade[0], ssao_fade[1], cloud_fade[0], cloud_fade[1]});
    if (shadows && static_on) {   // (the static depth shadow's words (scene_env_procedural_update f_80494700): 0x3f0..0x404 the mask's)
        putf(out, env::procedural__static_shadow_fine_radius, {statics.radius[0], statics.radius[1], statics.ramp[0], statics.ramp[1]});
        putf(out, env::procedural__static_shadow_coarse_start, {statics.blend[0], statics.blend[1]});
    }
    putf(out, env::procedural__sun_shadow_fade_start, {shadow_fade[0], shadow_fade[1], shadow_fade[2], shadow_fade[3]});   // (= 0x3e0: shadow_fade)
    // (0x390 / 0x3a0 the height map's words, cHeightMapParam0 / 1 (scene_env_procedural_update 0x80495d44); the Model FS
    // reads them at computed offsets with gsys_user2, the height map)
    constexpr uint32_t kHeightMap = 0x390;
    put(out, kHeightMap, fog_height_map, sizeof fog_height_map);
    // (the ambient probe's words (scene_env_procedural_update f_80494700): 0x220 the bake SH's weight (DirectionalLightBounceScale), 0x224 the
    // sky SH L0's (SkyLightBounceScale); 0x440 = 1: the Model FS takes its diffuse ambient from the SH branch (bake
    // lightmap x sky SH + the bake's light) and drops the diffuse cube, 0x444 = 1 (the fade factor's lerp); both 1 in all
    // six captures (from the Volume0..7 flags, whose source is not read). 0x460 the SH colour (CubeMapAmbientColor, I).
    // 0x610 the cube's level count - 1 (the game's 8-mip probe cube; the zoo's 1x1 neutral clamps any LOD to its level)
    constexpr uint32_t kShColor = 0x460;
    putf(out, env::procedural__sh_l0_scale, {bounce[0], bounce[1]});
    // (STOPGAP(volume-flags): 0x440 = Volume3 ? 0 : Volume1 ? 1 : (scene+0x1178 bit 5) ? 1 : 0; 0x444 = Volume0 && !Volume2
    // (scene_env_procedural_update 0x8049815c / 0x80498180; f_80b021e0 reads the flags, what fills its map is untraced))
    putf(out, env::procedural__ambient_blend, {1, 1});
    // (the wet words, scene_env_procedural_update 0x80494cc0..0x80494d3c: 0x370 [scene+0xdcc] RainExposureRate (STOPGAP(rain-exposure-weather):
    // the palette's; a weather influence adds to it, untraced), 0x374 [scene+0xdd0] HumidityWetRatio, 0x378 ModelSceneEnvParam
    // RainFallIntensity x clamp([scene+0xe58] x [scene+0xe5c] / 1080, 0.5, 1) (STOPGAP(rain-fall-intensity): 0.2 x 1, the
    // captures'; the class default and [scene+0xe5c] are not read), 0x37c 0)
    constexpr uint32_t kWet = 0x370;
    putf(out, kWet, {rain_exposure, humidity_wet, 0.2f, 0});
    putf(out, kShColor, {cube_ambient[0], cube_ambient[1], cube_ambient[2], cube_ambient[3]});
    putf(out, env::procedural__cube_lod_scale, {cube_lod});
    if (shadows) {   // (the mask pass's words: margins, far fade, normal offset; the Model programs' shadow weight
                     // 0x4cc; STOPGAP(shadow-env-words))
        constexpr uint32_t kMargin = 0x410, kFade = 0x420, kOffsetScale = 0x428, kOffsetLight = 0x700;
        put(out, kMargin, shadow.margin, sizeof shadow.margin);
        put(out, kFade, shadow.fade, sizeof shadow.fade);
        put(out, kOffsetScale, &shadow.offset_scale, 4);
        put(out, kOffsetLight, shadow.offset_light, sizeof shadow.offset_light);
        constexpr uint32_t kLocalOffset = 0x430;
        put(out, kLocalOffset, shadow.local_offset, sizeof shadow.local_offset);
        constexpr uint32_t kStrength = 0x4cc;
        put(out, kStrength, &shadow.strength, 4);
    }
    // (0x408 / 0x40c: [scene+0xe20] bits 41 / 40 (e20_bit41 / e20_bit40))
    constexpr uint32_t kE20Bits = 0x408;
    putf(out, kE20Bits, {e20_bit41, e20_bit40});
    // (env 0x710, procedural +0x500: u32 1000, stored by the struct's initialiser f_80dd8840 0x80dd89d4..0x80dd89f0, not by
    // scene_env_procedural_update; the Model FS runs min(a cluster tile's light count, it) + 1 loop iterations)
    putu(out, env::procedural__max_lights_per_tile, {1000u});
    if (volume_fog_on && fog.enabled) {
        // (the fog words (both captures): cSkySunDir +0x5e0 the sun's travel; cVolumeFogParams +0x5f0 (start,
        // end, z power, 1); cResolutionScale +0x600 (xyz, 0))
        constexpr uint32_t kSunDir = 0x5e0, kVolume = 0x5f0, kRes = 0x600;
        putf(out, kSunDir, {travel.x, travel.y, travel.z, 0});
        putf(out, kVolume, {fog.start, fog.end, fog.zpow, 1});
        putf(out, kRes, {fog.res_scale[0], fog.res_scale[1], fog.res_scale[2], 0});
    }
    if (sky_fog_on) {   // (the sky fog, scene_env_procedural_update 0x80494700 (sky_fog_words): env 0x640..0x68c, 0x7f0..0x83c)
        constexpr uint32_t kSkyFog = 0x640, kItem = 0x7f0;
        put(out, kSkyFog, sky_fog_env, sizeof sky_fog_env);
        put(out, kItem, sky_fog_item, sizeof sky_fog_item);
    }
    // (the hemisphere ambient: albedo x lerp(ground, sky, 0.5 + 0.5 N.y))
    putf(out, env::procedural__hemi_sky_color, {sky_ambient[0], sky_ambient[1], sky_ambient[2], hemi_alpha[0]});
    putf(out, env::procedural__hemi_ground_color, {ground_ambient[0], ground_ambient[1], ground_ambient[2], hemi_alpha[1]});
    // (the update's inputs handed over: c6 +0x210.. is the item scene_env_procedural_update 0x80494700 phase 0 leaves for the
    // main view (hr/port/env/env_update.h), the item's other words as its entry image holds them, i.e. their
    // writers' last stores before the call. STOPGAP(env-hook-words): the words the update's callees write that the port
    // has as hooks (scene_env_procedural_lights, the height map params, sky_atmosphere_update, f_8048fee0, the shadow
    // updates; hr/port/env/env_update.h) keep the entry image's bytes)
    if (env_handover) {
        if (env_item.empty()) {
            EnvHandover& h = *env_handover;
            g_env_handover = &h;
            const port::env::UpdateArgs a{&h.frame, &h.view, 0};
            port::env::scene_env_procedural_update(h.scene, a, h.globals);
            g_env_handover = nullptr;
            const uint32_t idx = h.view.index;
            const port::env::Item& it = h.scene.items[h.scene.item_count > idx ? idx : 0];
            const uint8_t* ib = reinterpret_cast<const uint8_t*>(&it);
            env_item.assign(ib, ib + offsetof(port::env::Item, unk_650) + sizeof it.unk_650);
        }
        // (item +0..+0x1f is the item's header, not c6: c6 +0x1f0..+0x20f keep hr's own)
        if (out.size() > 0x210 && env_item.size() > 0x20)
            std::memcpy(out.data() + 0x210, env_item.data() + 0x20, std::min(env_item.size() - 0x20, out.size() - 0x210));
    }
    // (the main view's environment item as the engine's scene_env_procedural_update 0x80494700 left it, handed over
    // (engine-c6, docs/graphics/zoo-inputs.md "Engine-computed inputs"): item + k = c6 +0x1f0 + k for k >= 0x20; it
    // replaces the words above from c6 +0x210 on)
    if (engine_c6.size() > 0x20 && out.size() > 0x210)
        std::memcpy(out.data() + 0x210, engine_c6.data() + 0x20, std::min(engine_c6.size() - 0x20, out.size() - 0x210));
}

bool BlankScene::volume_fog(const FrameContext& f, std::vector<uint8_t>& out) {
    if (!volume_fog_on || !fog.enabled) return false;
    namespace vf = layout::volume_fog_scene_context;
    // (volume_fog_update 0x80491580, its stores in order, into S = the CPU copy [fog+0x1250].
    // +0x00 the view's rows and the row g_83e40770 (0, 0, 0, 1); +0x40 the projection [cam+0x1a8]; +0x80 the inverse
    // view's rows and the row; +0xc0 math_mtx44_inverse(projection); +0x100..+0x17f the previous frame's +0..+0x7f (a still
    // camera: the same))
    UniformBlock b3;
    b3.name = "gsys_context";
    std::vector<uint8_t> c3(block_size(b3), 0);
    context(f, c3);
    const float row3[4] = {0, 0, 0, 1};
    float proj[16], inv_proj[16] = {};
    std::memcpy(proj, c3.data() + ctx::matrices__proj, 64);
    mtx44_inverse(proj, inv_proj);
    for (uint32_t base : {(uint32_t)vf::matrices__view, (uint32_t)vf::matrices__prev_view}) {
        put(out, base, c3.data() + ctx::matrices__view, 48), put(out, base + 48, row3, 16);
        put(out, base + (vf::matrices__proj - vf::matrices__view), proj, 64);
    }
    put(out, vf::matrices__inv_view, c3.data() + ctx::matrices__inv_view, 48), put(out, vf::matrices__inv_view + 48, row3, 16);
    put(out, vf::matrices__inv_proj, inv_proj, 64);
    // (+0x180 max(start, g_83e60aac 0.01), +0x184 end, +0x188 the clock, +0x18c the slice power (fog +0x11a8: the WorldParam's
    // constant with VolumeFogEnableConstantZPow, else the run's dynamic one))
    const float start = std::max(fog.start, 0.00999999978f);
    const float zpow = fog.constant_zpow ? fog.zpow : fog_state.zpow;
    putf(out, vf::frame__params, {start, fog.end, fog_state.clock, zpow});
    // (+0x190 the light colour: [scene+0x9a8]+0x128.. (the sun's colour x intensity) x +0x178 (2^-EV'), the fog's own
    // (1, 1, 1) when its byte +0x1277 is set (not by wm_apply); +0x19c value 0x12 (VolumeFogMainLightScale))
    const float I = sun_intensity * std::exp2(-ev_adapted);
    putf(out, vf::frame__light_color, {sun_color[0] * I, sun_color[1] * I, sun_color[2] * I, fog.main_light_scale});
    // (+0x1a0 the sun's travel [scene+0x9a8]+0x198 normalized as the code does (0x80491eec): s = sqrt(x x + y y + z z) fused,
    // 0 at or below g_83e604ac, else x / s as (1 / s) x; +0x1ac the previous frame's slice power (fog +0x11ac))
    {
        const float x = sun_travel[0], y = sun_travel[1], z = sun_travel[2];
        const float l = std::sqrt(std::fma(z, z, std::fma(y, y, x * x)));
        float d[3] = {0, 0, 0};
        if (l > 9.09494702e-14f) {   // (the infinite case's rescale (g_83e60ccc) cannot occur for a unit travel)
            const float r = 1.0f / l;
            d[0] = r * x, d[1] = r * y, d[2] = r * z;
        }
        putf(out, vf::frame__light_direction, {d[0], d[1], d[2], fog.constant_zpow ? fog.zpow : fog_state.zpow_last});
    }
    // (+0x1b0 values 0x13..0x16; +0x1c0 the area count, +0x1c4 the frame, +0x1c8 the history bit: 0, the code's first frame
    // (STOPGAP(fog-history): the zoo renders one fog frame from cleared volumes; the game's word is 1 in every capture,
    // its history then a running one), +0x1cc 0)
    put(out, vf::frame__light_params, fog.light_params, 16);
    const uint32_t areas = (uint32_t)std::min<size_t>(fog_areas.size(), 32);
    putu(out, vf::frame__int_params, {areas, fog_state.frame, 0, 0});
    // (+0x1d0 / +0x1e0 the height map (scene_env_procedural_update 0x80495d68 / 0x80495d74, after volume_fog_update: the
    // previous frame's words, the same for a still); +0x1f0 the wind (fog +0x1198 += dt x speed x direction), w 1; +0x1fc
    // the exposure ratio (1: a steady exposure, STOPGAP(ev-adapted)); +0x200 the resolution scale (fog +0x1180 / +0x118c))
    put(out, 0x1d0, fog_height_map, sizeof fog_height_map);
    putf(out, vf::frame__wind_world_position, {fog_state.wind[0], fog_state.wind[1], fog_state.wind[2], 1});
    putf(out, vf::frame__resolution_scale, {fog.res_scale[0], fog.res_scale[1], fog.res_scale[2], 0});
    // (+0x210 the global record, volume_fog_record_pack(fog +0xc90); +0x5e0 + 0x1a0 i the areas, packed the same)
    volume_fog_record_pack(fog.global, out.data() + 0x210);
    for (uint32_t i = 0; i < areas; i++) volume_fog_record_pack(fog_areas[i], out.data() + 0x5e0 + 0x1a0 * i);
    // (+0x3b0 + 0x70 i the five water sets (scene_env_procedural_update 0x80498024..0x804980dc): not built (their stack sets
    // 0x804960e4.. are not traced): zeros, STOPGAP(fog-water-sets); the zoo has no water volume, so no froxel reads them)
    return true;
}

size_t BlankScene::storage_size(const std::string& name) {
    if (const auto it = captured_storage.find(name); it != captured_storage.end()) return std::max<size_t>(it->second.size(), 256);
    if (name == "gsys_user2") return std::max<size_t>(bake_records.size(), 64 * 1024);
    return name == "gsys_user1" ? 192 : 64 * 1024;   // (gsys_user1: the exposure record, 192 bytes)
}
void BlankScene::storage(const std::string& name, std::vector<uint8_t>& out) {
    // (gsys_view_proj_data: zeros, its tile lists hold no light. gsys_user1, the exposure record:
    // +0x10..+0x2c = 2^-EV (exposure_light_readback: env 0x380 x the exposure object's +0x3a8;
    // STOPGAP(exposure-tint): (1, 1, 1, 1) as in both captures; the writer is scene_env_wm_apply 0x803dab48, palette colour 0x52, I); +0x30..+0x6c the sky SH, +0x80..+0x8c the cube mean (sky_sh, cube_mean); the rest zeros)
    if (const auto it = captured_storage.find(name); it != captured_storage.end()) {
        std::copy_n(it->second.begin(), std::min(it->second.size(), out.size()), out.begin());
        return;
    }
    if (name == "gsys_user2") {   // (the bake's records; zeros without one)
        std::copy_n(bake_records.begin(), std::min(bake_records.size(), out.size()), out.begin());
        return;
    }
    if (name == "gsys_user5") {   // (the light probes' pointer table 0x823c0540; zeros without one)
        std::memcpy(out.data(), probe_table, std::min(sizeof probe_table, out.size()));
        return;
    }
    if (name != "gsys_user1") return;
    namespace cap = layout::sage_room_capture;
    for (uint32_t b = 0; b < 4; b++) putf(out, 0x30 + 0x10 * b, {sky_sh[b][0], sky_sh[b][1], sky_sh[b][2], 0});
    put(out, 0x80, cube_mean, sizeof cube_mean);
    const float e = std::exp2(-ev);
    for (uint32_t off = cap::exposure_user1_first; off <= cap::exposure_user1_last && off + 4 <= out.size(); off += 4)
        putf(out, off, {e});
}

void sage_capture_camera(float view[12], float proj[16], float eye[3], float near_far[2]) {
    namespace cap = layout::sage_room_capture;
    float m0[56];
    std::memcpy(m0, cap::kCamera_m0, sizeof m0);
    std::memcpy(view, m0, 48), std::memcpy(proj, m0 + 28, 64);
    eye[0] = m0[44 + 3], eye[1] = m0[44 + 7], eye[2] = m0[44 + 11];
    std::memcpy(near_far, cap::kCamera_m1, 8);
}

Neutral BlankScene::system_texture(const std::string& sampler) {
    // (the engine's dummies where the captures correct the table. STOPGAP(water-sim): gbuffer_shadow is the water surface
    // sim's texture (f_803503c0 at 0x803504ac, [scene+0xc58]) while its timer runs; the zoo has no sim, so the dummy.
    // the captures bind Black2D for gbuffer_shadow and sssss, Black2DArray for user2, and the water-volume dummy for
    // gbuffer_albedo (Sage Room))
    if (sampler == "gsys_gbuffer_shadow" || sampler == "gsys_sssss" || sampler == "gsys_user2") return Neutral::BlackOpaque;
    if (sampler == "gsys_gbuffer_albedo") return Neutral::WaterVolume;
    for (const layout::SystemTexture& s : layout::kSystemTextures)
        if (sampler == s.name) return (Neutral)s.neutral;
    return Neutral::Black;   // (STOPGAP(lightmap-slots): a name the table lacks (slots 30, 31: the lightmaps))
}

bool palette_selftest(const Romfs& romfs, std::string& report) {
    Palette pal;
    if (!pal.load(romfs, "SageRoom", report)) return false;
    const PaletteScene ps = palette_scene(pal);
    BlankScene sc;
    sc.apply(ps);
    Palette world;
    if (!world.load_world_param(romfs, "SageRoom", report)) return false;
    main_light_travel(world, 43200, sc.sun_travel);   // (SageRoom: no IsSolarMotion, the clock unused)
    namespace cap = layout::sage_room_capture;
    const auto word = [](uint32_t w) {
        float f;
        std::memcpy(&f, &w, 4);
        return f;
    };
    double worst = 0;
    std::string where;
    const auto check = [&](const char* what, uint32_t off, float got, float want) {
        const double d = std::fabs((double)got - (double)want);
        if (d >= worst) worst = d, where = std::string(what) + " +" + std::to_string(off);
        if (d > 1e-5) {
            char b[160];
            std::snprintf(b, sizeof b, "%s +0x%x: %.7g, captured %.7g; ", what, off, got, want);
            report += b;
        }
    };
    for (int k = 0; k < 12; k++) check("tonemap M", 4 * k, ps.tonemap_m[k], layout::kSageRoomHdrComposeParam[k]);
    // (the bloom mask's RegisterUBO as blocks2_sage captured it: -w, x and z)
    check("bloom cLuminanceWeight.w", 0x0c, -ps.bloom_threshold, 0.4f);
    check("bloom cThresholdParam.x", 0x10, ps.bloom_clamp, 10.0f);
    check("bloom cThresholdParam.z", 0x18, ps.bloom_intensity, 0.15f);
    UniformBlock blk;
    blk.name = "gsys_environment";
    std::vector<uint8_t> env(sc.block_size(blk), 0);
    sc.block(blk, FrameContext{640, 360, 0}, DrawContext{}, env);
    const auto envf = [&](uint32_t off) {
        float f;
        std::memcpy(&f, env.data() + off, 4);
        return f;
    };
    for (uint32_t off : {0x170u, 0x174u, 0x178u, 0x04cu, 0x050u, 0x054u, 0x058u, 0x05cu, 0x060u, 0x064u, 0x068u, 0x06cu, 0x380u, 0x384u, 0x388u, 0x38cu})
        check("env", off, envf(off), word(cap::kEnvWords[off / 4]));
    std::vector<uint8_t> user1(sc.storage_size("gsys_user1"), 0);
    sc.storage("gsys_user1", user1);
    for (uint32_t off = cap::exposure_user1_first; off <= cap::exposure_user1_last; off += 4) {
        float f;
        std::memcpy(&f, user1.data() + off, 4);
        check("gsys_user1", off, f, word(cap::kUser1Words[off / 4]));
    }
    UniformBlock c7;
    c7.name = "gsys_scene_material";
    c7.members.push_back({"p_dynamic_exposure", 24});   // (c7 +24, set by exposure_env_set f_803e16a0)
    std::vector<uint8_t> m(64, 0);
    sc.block(c7, FrameContext{}, DrawContext{}, m);
    float dyn;
    std::memcpy(&dyn, m.data() + 24, 4);
    check("c7 p_dynamic_exposure", 24, dyn, word(cap::kSceneMaterialC7Words[6]));
    const bool ok = report.empty();
    char b[200];
    std::snprintf(b, sizeof b, "%sworst difference %.2g (%s)%s", ok ? "" : "| ", worst, where.c_str(),
                  ps.missing.empty() ? "" : (", fields defaulted: " + std::to_string(ps.missing.size())).c_str());
    report += b;
    return ok;
}

static_assert((int)Neutral::Depth1 == (int)layout::SystemNeutral::Depth1 && (int)Neutral::FlatNormal == (int)layout::SystemNeutral::FlatNormal,
              "the neutral kinds in the generated table's order");

}  // namespace hr

// The hooks of the block-writer ports (hr/port/render/job_scheduler.h, view/types.h, block/param_convert.h,
// block/types.h) as BlankScene calls them: hr's blocks are host memory, so a "guest address" the ports pass is a host
// pointer.
namespace hr::port {

namespace render {
// (job_scheduler's m3 / m15 stores: into the block BlankScene::context fills)
void guest_store(uint64_t addr, const void* data, uint32_t n) { std::memcpy((void*)(uintptr_t)addr, data, n); }
// (the element loop, the work items, the element tail and the yield: hr calls the B693 write itself, not the loop)
void run_work_item(uint64_t, WorkItem*, ViewElement*) { std::abort(); }
void element_tail_work(SchedulerScene&, ViewElement*, int32_t) { std::abort(); }
void os_yield_thread() {}
}  // namespace render

namespace view {
void guest_memcpy(uint64_t dst, uint64_t src, int64_t size) { std::memcpy((void*)(uintptr_t)dst, (const void*)(uintptr_t)src, (size_t)size); }
// (the alignment slot's result is dropped in the m3 / m15 writes; hr's views use ubo_alignment_get's 0x100)
uint32_t block_alignment(uint64_t, const ViewBlock*) { return 0x100; }
}  // namespace view

namespace block {
// (a converter the port does not have: type 0x1f, or a texsrt mode >= 5; no file hr loads is expected to have one)
uint32_t call_unknown_param_converter(uint64_t fn, uint8_t*, const uint8_t*, const void*, uint64_t) {
    if (hr::g_material_copy_active) throw hr::UnportedConverter{fn};   // (region G's material copy drops the material)
    std::fprintf(stderr, "hr: material param converter %#llx is not ported\n", (unsigned long long)fn);
    std::abort();
}
// (the shape block writers as BlankScene::block calls shape_world_write_units: the slot record's mapping is the block
// being filled; the instance ring and the billboard modes are not reached. Else region G's run on the port
// (hr/cull_shapes_port.cpp): its host slot records hold the block's host address at +8 and a map counter (u32) at
// +0x10; a null record (an item without slots) maps a scratch block)
uint8_t* map_shape_slot(ShapeSlot* rec) {
    if (g_shape_block) return g_shape_block;
    static uint8_t scratch[0x100];
    if (!rec) return scratch;
    uint8_t* const r = reinterpret_cast<uint8_t*>(rec);
    uint8_t* blk;
    uint32_t n;
    std::memcpy(&blk, r + 8, 8), std::memcpy(&n, r + 0x10, 4);
    n++;
    std::memcpy(r + 0x10, &n, 4);
    if (!blk) std::abort();
    return blk;
}
void flush_shape_slot(ShapeSlot*, uint64_t, uint64_t) {}
void release_shape_slot(ShapeSlot*) {}
}  // namespace block

}  // namespace hr::port

// The hooks of scene_env_procedural_update (hr/port/env/env_update.h, env/types.h) as BlankScene::environment runs it:
// the handover's values for the virtual calls; the engine's updates the port does not have write nothing here
// (STOPGAP(env-hook-words), BlankScene::environment), but for the two whose results the update copies (the feeds).
namespace hr::port::env {
namespace {
EnvHandover& env_h() {
    if (!g_env_handover) {
        std::fprintf(stderr, "hr: an environment hook outside BlankScene::environment\n");
        std::abort();
    }
    return *g_env_handover;
}
}  // namespace

// (U: the guest's libm; the host's powf / log10f)
float math_powf(float x, float y) { return std::pow(x, y); }
float math_log10f(float x) { return std::log10(x); }
void libc_memcpy(void* dst, const void* src, uint64_t n) { std::memcpy(dst, src, n); }
void volume_fog_update(VolumeFog*, Frame*, View*) {}
void fluid_update(Fluid* fluid, Frame*, View*) {
    if (fluid && env_h().have_fluid) std::memcpy((void*)fluid->grid_words, env_h().fluid_2860, sizeof env_h().fluid_2860);
}
void water_surface_sim_update(const WaterSurface* water, Frame*, View*) {
    if (water && env_h().have_water) std::memcpy((void*)const_cast<WaterSurface*>(water)->words, env_h().water_1c0, sizeof env_h().water_1c0);
}
void sky_atmosphere_update(Sky*, uint32_t, const Camera*, float, float) {}
void scene_env_height_map_params(float, Raw<float>*, Raw<float>*, const void*, uint32_t) {}
void scene_env_height_map_params_b(float, uint8_t*, uint8_t*, const void*) {}
uint64_t util_hash_murmur64a_cstr(const char* str, uint64_t seed) {
    const auto it = env_h().murmur64a.find({str ? str : "", seed});
    if (it != env_h().murmur64a.end()) return it->second;
    std::fprintf(stderr, "hr: environment: no murmur64a of \"%s\" (seed %#llx) handed over\n", str ? str : "", (unsigned long long)seed);
    return 0;
}
bool release_queue_accepts(const void*, const ParamHandle* h) {
    const auto it = env_h().release_filter.find(h);
    return it != env_h().release_filter.end() && it->second;
}
uint64_t handle_hash_seed(const ParamObject* obj) {
    const auto it = env_h().hash_seeds.find(obj);
    return it != env_h().hash_seeds.end() ? it->second : 0;
}
int32_t flag_object_ready_count(const FlagObject* obj) {
    const auto it = env_h().table2_ready.find(obj);
    return it != env_h().table2_ready.end() ? it->second : 0;
}
const ParamNode* cast_param_object(const ParamObject* object, ParamType type) {
    const auto it = env_h().casts.find({object, (int)type});
    return it != env_h().casts.end() ? it->second : nullptr;
}
const void* cast_shadow_caster(const void* object) {
    const auto it = env_h().caster_cast.find(object);
    return it != env_h().caster_cast.end() ? it->second : nullptr;
}
float caster_value_30(const void* c) {
    const auto it = env_h().caster_f30_f20.find(c);
    return it != env_h().caster_f30_f20.end() ? it->second.first : 0;
}
float caster_value_20(const void* c) {
    const auto it = env_h().caster_f30_f20.find(c);
    return it != env_h().caster_f30_f20.end() ? it->second.second : 0;
}
void scene_env_procedural_lights(Scene*, Item*, uint32_t) {}
void light_set_consume(const void*, uint32_t, LightSet*, View*) {}
void ef8_object_update(const void*, Frame*, View*) {}
void view_setup_refresh(View*, const void*, const void*) {}
void phase3_update(const void*, Frame*, View*) {}
void phase4_update(const void*, View*, const void*, const void*) {}
void phase4_c10_update(C10Object*, uint32_t) {}
void sun_shadow_split_update(Sun*, uint32_t, const uint8_t*, uint8_t*, CascadeRecord*, B28Object*) {}
void d60_record_update(uint8_t*) {}
void light_local_shadow_update(LocalDepthShadow*, View*, uint32_t, const uint8_t*, uint8_t*, const float[3], float, float) {}
void ca8_update(void*, uint32_t) {}
void view_blocks_update(const void*, View*, const void*) {}
void phase4_object_view0_update(const void*) {}
void mutex_lock(const void*) {}
void mutex_unlock(const void*) {}
void ubo_view_small_block_write(void*) {}
}  // namespace hr::port::env
