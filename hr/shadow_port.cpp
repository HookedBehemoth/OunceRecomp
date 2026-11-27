// The sun shadow's cascade records on the ports (shadow_port.h).
#include "shadow_port.h"

#include <cstring>

#include "port/shadow/depth_shadow_types.h"
#include "port/shadow/sun_shadow_cascade_ranges.h"
#include "port/shadow/sun_shadow_cascade_setup.h"
#include "port/shadow/sun_shadow_lispsm_fit.h"
#include "port/shadow/sun_shadow_record_refit.h"

namespace hr {
namespace {
uint32_t g_depth_mode = 0;
const float kUp[3] = {0, 0, 1};   // [g_84c9e680]: the vector (0, 0, 1) in the image (kType2's basis)

// (model_mirror.c mirror_shadow_ranges' layout)
constexpr size_t kHead = 0x190, kRecs = 8, kItems = 32, kBody = 2 * (8 + kItems * 8), kRec = 0x628 + kBody;

template <class T>
void get(const uint8_t* p, size_t off, T& v) { std::memcpy(&v, p + off, sizeof v); }
}  // namespace
}  // namespace hr

namespace hr::port::shadow {
/// [[g_84ca5858]]: the word the view update's block took
uint32_t graphics_depth_mode() { return hr::g_depth_mode; }
/// sun_shadow_cascade_ranges' hook: x1 = F+0x152c (the ranges pass &SunShadowView::fit_state, the field that holds
/// the state's address), x2 / x3 the camera view and projection
void sun_shadow_cascade_setup(float near_distance, float far_distance, float epsilon, CascadeFitRecord* record,
                              void* fit_state, const void* a1, const void* a2) {
    const CascadeFitState& state = **static_cast<CascadeFitState* const*>(fit_state);
    cascade_record_setup(*record, state, static_cast<const float*>(a1), static_cast<const float*>(a2), near_distance,
                         far_distance, epsilon, reinterpret_cast<uint64_t>(hr::kUp));
}
}  // namespace hr::port::shadow

namespace hr {

struct ShadowPort::State {
    port::shadow::SunShadowView f;
    port::shadow::CascadeFitState fit_state;
    std::vector<port::shadow::CascadeFitRecord> records;
    std::vector<float> splits, margins;
    std::vector<std::unique_ptr<port::shadow::ShadowBodyPolygon[]>> polygons;
    std::vector<std::unique_ptr<port::shadow::ShadowBodyPolygon*[]>> items;
    std::vector<std::unique_ptr<float[][3]>> vertices;
};

bool shadow_port_run(const std::vector<uint8_t>& block, ShadowPort& out, std::string& why) {
    namespace ps = port::shadow;
    out.state = std::make_shared<ShadowPort::State>();
    ShadowPort::State& o = *out.state;
    if (block.size() < kHead) return why = "the ranges block is short", false;
    const uint8_t* b = block.data();
    int32_t n = 0, bct = 0;
    uint32_t nrec = 0, cfg_1a58 = 0, ef8_on = 0;
    uint8_t u1528 = 0;
    float eps = 0;
    get(b, 0x00, n), get(b, 0x04, bct), get(b, 0x08, eps), get(b, 0x0c, nrec), get(b, 0x10, u1528);
    get(b, 0x14, out.depth_mode), get(b, 0x18, cfg_1a58), get(b, 0x20, ef8_on);
    out.f_83566020_calls = __builtin_popcount(cfg_1a58 & 0xf) + ef8_on;
    if (nrec == 0 || nrec > kRecs || block.size() < kHead + nrec * kRec) return why = "the record count is past the block's", false;
    const int32_t nc = n > 1 ? n : 1;
    if (nc > 15) return why = "the cascade count is past the block's splits", false;
    float view[12], proj[16];
    get(b, 0x28, view), get(b, 0x58, proj);
    get(b, 0x98, o.fit_state.view), get(b, 0x98 + 0x30, o.fit_state.proj), get(b, 0x98 + 0x70, o.fit_state.fit_type);
    o.splits.assign(17, 0), o.margins.assign(16, 0);
    std::memcpy(o.splits.data(), b + 0x110, 0x40), std::memcpy(o.margins.data(), b + 0x150, 0x40);
    o.records.assign(nrec, {});
    for (uint32_t k = 0; k < nrec; k++) {
        const uint8_t* r = b + kHead + k * kRec;
        ps::CascadeFitRecord& R = o.records[k];
        get(r, 0x38, R.sphere_fn), get(r, 0x48, R.box_fn), get(r, 0x70, R.matrix_calc_type);
        std::memcpy(R.body.unk_00, r + 0x80, sizeof R.body.unk_00);
        get(r, 0x80 + 0x48, R.body.current), get(r, 0x80 + 0x4c, R.body.corners), get(r, 0x80 + 0xac, R.body.diameter);
        get(r, 0x130, R.same_point_epsilon), get(r, 0x138, R.corner_min), get(r, 0x144, R.near_distance);
        get(r, 0x148, R.corner_max), get(r, 0x154, R.far_distance), get(r, 0x158, R.light_view), get(r, 0x188, R.light_proj);
        get(r, 0x1c8, R.warp_view), get(r, 0x1f8, R.warp_proj), get(r, 0x238, R.planes_view), get(r, 0x268, R.planes_proj);
        get(r, 0x2e8, R.camera_view), get(r, 0x318, R.camera_proj), get(r, 0x358, R.boxes);
        get(r, 0x490, R.planes.plane_count), get(r, 0x494, R.planes.planes), get(r, 0x614, R.fit_type);
        get(r, 0x618, R.fit_offset), get(r, 0x620, R.fit_scale);
        // (the body's lists: the capacities and counts as read, the storage host memory)
        const uint8_t* bl = r + 0x628;
        for (int l = 0; l < 2; l++, bl += 8 + kItems * 8) {
            ps::ShadowBodyPolygonList& L = R.body.lists[l];
            get(bl, 0, L.capacity), get(bl, 4, L.count);
            if (L.capacity > kItems) return why = "a body list's capacity is past the block's", false;
            if (!L.capacity) continue;
            auto polys = std::make_unique<ps::ShadowBodyPolygon[]>(L.capacity);
            auto items = std::make_unique<ps::ShadowBodyPolygon*[]>(L.capacity);
            for (uint32_t i = 0; i < L.capacity; i++) {
                ps::ShadowBodyPolygon& P = polys[i];
                get(bl, 8 + 8 * i, P.capacity), get(bl, 8 + 8 * i + 4, P.count);
                auto v = std::make_unique<float[][3]>(P.capacity ? P.capacity : 1);
                P.vertices = v.get();
                o.vertices.push_back(std::move(v));
                items[i] = &P;
            }
            L.items = items.get();
            o.polygons.push_back(std::move(polys)), o.items.push_back(std::move(items));
        }
    }
    ps::SunShadowView& f = o.f;
    f.cascade_count = n, f.bounding_calc_type = (ps::BoundingCalcType)bct, f.same_point_epsilon = eps;
    f.cascade_near = o.splits.data(), f.near_far_margin = o.margins.data();
    f.record_count = nrec, f.records = o.records.data(), f.unk_1528 = u1528, f.fit_state = &o.fit_state;
    g_depth_mode = out.depth_mode;
    ps::sun_shadow_cascade_ranges(f, view, proj);   // 0x80731464
    for (int32_t k = 0; k < f.cascade_count; k++)   // 0x807314c8..0x807314fc
        ps::sun_shadow_record_refit(o.records[(uint32_t)k < f.record_count ? k : 0]);
    out.planes.resize(nrec);
    for (uint32_t k = 0; k < nrec; k++) out.planes[k] = o.records[k].planes;
    out.cascade_count = f.cascade_count, out.fit_type = o.fit_state.fit_type;
    port::cull::SunShadow& c = out.cull;
    c.box_test_fn = f.box_test_fn, c.box_test_adj = f.box_test_adj;
    c.sphere_test_fn = f.sphere_test_fn, c.sphere_test_adj = f.sphere_test_adj;
    c.cascade_count = f.cascade_count, c.unk_2b0 = (int32_t)f.bounding_calc_type;
    c.planes_count = nrec, c.cascade_planes = out.planes.data();
    return true;
}

}  // namespace hr
