// The sun shadow's cascade records on the ports (shadow_port.h).
#include "shadow_port.h"

#include <cmath>
#include <cstring>

#include "port/shadow/depth_shadow_types.h"
#include "port/shadow/sun_shadow_cascade_ranges.h"
#include "port/shadow/sun_shadow_cascade_setup.h"
#include "port/shadow/sun_shadow_lispsm_fit.h"
#include "port/shadow/sun_shadow_record_refit.h"
#include "port/shadow/sun_shadow_split_update.h"
#include "port/shadow/view_focus_smooth.h"
#include "palette.h"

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
/// f_80494020 (F+0x398): the shadow target's descriptor refresh. Its outputs (the target's description) are read by the
/// target allocation, which hr does not run: nothing here
void split_target_refresh(uint8_t*) {}
/// f_80037f60: formats into a stack string the code drops (no effect)
void split_debug_print(SplitPrint, int32_t, uint32_t, const double[8]) {}
/// math_powf 0x85751000 (sdk powf): the host powf
float focus_powf(float x, float y) { return std::pow(x, y); }
/// mtx34_inverse 0x8035d5a0 as hr/palette.h ports it; a singular matrix leaves out as it was
void focus_mtx34_inverse(float out[3][4], const float in[3][4]) { hr::mtx34_inverse(&in[0][0], &out[0][0]); }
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
    // (the split update's objects)
    port::shadow::SunShadowQuality q;
    std::unique_ptr<port::shadow::SplitContext> k;
    std::vector<port::shadow::SplitSunShadow> shadows;
    std::vector<port::shadow::SplitCascadeRecord> split_records;
    std::vector<port::shadow::SplitClipPlane> clip_planes;
    std::vector<float> split_splits;
    std::vector<uint32_t> split_margins;
    port::shadow::SunFocusView q_views[4];
    port::shadow::SplitCamera camera;
    port::shadow::SplitDepthRange range;
    std::unique_ptr<port::shadow::SplitDepthSource> source;
    port::shadow::SplitB28 b28;
    std::vector<port::shadow::SplitB28Record> b28_records;
    // (the focus smoothing's)
    port::shadow::FocusSet d;
    port::shadow::FocusView d_views[4];
    port::shadow::FocusMatrixObject transform, attachment_obj, default_obj;
    uint8_t attachment[0x40] = {};
    port::shadow::FocusOwner owner;
};

namespace {
/// view_focus_smooth on its block (0x20800 | view): the focus D+0x10 view +0 the env update copies into Q's record;
/// false: no block
bool focus_stage(const std::vector<uint8_t>* block, ShadowPort::State& o, float& focus, std::string& why) {
    namespace ps = port::shadow;
    if (!block) return false;
    if (block->size() < 0x168) return why = "the focus block is short", false;
    const uint8_t* b = block->data();
    ps::FocusSet& d = o.d;
    get(b, 0x08, d.view_count), get(b, 0x18, d.smoothing), get(b, 0x20, d.mode), get(b, 0x21, d.flags);
    if (d.view_count == 0 || d.view_count > 4) return why = "the focus set's view count is past the block's", false;
    std::memcpy(o.d_views, b + 0x38, sizeof o.d_views);
    d.views = o.d_views;
    uint32_t view = 0;
    float step = 0;
    get(b, 0x28, view), get(b, 0x2c, step);
    get(b, 0xd8, o.transform.matrix), get(b, 0x138, o.default_obj.matrix);
    std::memcpy(o.attachment + 0x10, b + 0x108, 0x30);
    o.owner.transform = b[0x31] ? &o.transform : nullptr;
    o.owner.attachment = b[0x32] ? o.attachment : nullptr;
    get(b, 0x34, o.owner.flags);
    ps::view_focus_smooth(d, view, b[0x30] ? &o.owner : nullptr, step, &o.default_obj);
    focus = d.views[view < d.view_count ? view : 0].focus;
    return true;
}
}  // namespace

bool shadow_port_run(const std::vector<uint8_t>& block, const std::vector<uint8_t>* split,
                     const std::vector<uint8_t>* focus_block, ShadowPort& out, std::string& why) {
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
    get(b, 0x14, out.depth_mode), get(b, 0x26, out.vsm), get(b, 0x18, cfg_1a58), get(b, 0x20, ef8_on);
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
    // (the split update (0x20700 | view) and the focus (0x20800 | view) before the view update: F+0x250, the margins,
    // the records' matrix calc types, the skip limits; the splits when A+0x234 bit 1 is set (else the view update
    // writes them from the config: the block's))
    out.split_run = false;
    if (split) {
        if (split->size() < 0x360) return why = "the split block is short", false;
        const uint8_t* sb = split->data();
        uint32_t view = 0, ns = 0, srec = 0, ncp = 0, rflags = 0, hb = 0, nb = 0, fi = 0;
        float rmax = 0, src = 0;
        get(sb, 0x108, view), get(sb, 0x10c, ns), get(sb, 0x110, srec), get(sb, 0x114, ncp), get(sb, 0x118, rflags);
        get(sb, 0x11c, rmax), get(sb, 0x120, src), get(sb, 0x124, hb), get(sb, 0x128, nb), get(sb, 0x12c, fi);
        if (ns == 0 || ns > 4 || srec != nrec || ncp > 64 || nb > 16) return why = "the split block's counts are past the host's", false;
        std::memcpy(&o.q, sb, 0x108);
        o.k = std::make_unique<ps::SplitContext>();
        o.q.context = o.k.get();
        std::memcpy(o.q_views, sb + 0x130, sizeof o.q_views);
        if (o.q.view_count == 0 || o.q.view_count > 4) return why = "Q's view count is past the block's", false;
        o.q.views = o.q_views;
        float focus = 0;
        if (focus_stage(focus_block, o, focus, why)) {
            out.focus_run = true, out.focus = focus;
            out.focus_engine = o.q_views[view < o.q.view_count ? view : 0].focus;
            o.q_views[view < o.q.view_count ? view : 0].focus = focus;   // (the env update's copy, 0x804987f0..)
        } else if (!why.empty())
            return false;
        o.shadows.assign(ns, {});
        o.split_records.assign(nrec, {});
        for (uint32_t r = 0; r < nrec; r++) o.split_records[r].matrix_calc_type = o.records[r].matrix_calc_type;
        o.split_splits.assign(17, 0), o.split_margins.assign(16, 0);
        for (ps::SplitSunShadow& F : o.shadows)
            F.splits = o.split_splits.data(), F.margins = o.split_margins.data(), F.record_count = nrec, F.records = o.split_records.data();
        o.k->shadow_count = ns, o.k->shadows = o.shadows.data();
        o.clip_planes.assign(ncp ? ncp : 1, {});
        o.k->clip_plane_count = ncp, o.k->clip_planes = o.clip_planes.data();
        std::memcpy(&o.camera, sb + 0x170, 0x1e4);
        o.range.flags = rflags, o.range.depth_max = rmax;
        o.source = std::make_unique<ps::SplitDepthSource>();
        o.source->depth = src;
        o.b28_records.assign(nb ? nb : 1, {});
        o.b28.record_count = nb, o.b28.records = o.b28_records.data();
        ps::sun_shadow_split_update(o.q, view, o.camera, &o.range, *o.source, hb ? &o.b28 : nullptr);
        const ps::SplitSunShadow& F = o.shadows[fi];
        // (check values: the view update's state against the port's)
        uint32_t same = F.cascade_count == n;
        const int32_t m = F.cascade_count > 1 ? F.cascade_count : 1;
        for (int32_t k = 0; k < m && k < 16; k++) same += !std::memcmp(&F.margins[k], &o.margins[k], 4);
        for (uint32_t r = 0; r < nrec; r++) same += F.records[r].matrix_calc_type == o.records[r].matrix_calc_type;
        out.split_checks = (uint32_t)(1 + std::min(m, 16) + nrec), out.split_equal = same;
        n = F.cascade_count;
        for (int32_t k = 0; k < 16; k++) std::memcpy(&o.margins[k], &F.margins[k], 4);
        for (uint32_t r = 0; r < nrec; r++) o.records[r].matrix_calc_type = F.records[r].matrix_calc_type;
        uint16_t a234 = 0;
        get(b, 0x24, a234);
        out.splits_from_split = (a234 >> 1) & 1;
        if (out.splits_from_split) std::memcpy(o.splits.data(), F.splits, 17 * 4);
        for (int32_t k = 0; k < 16; k++) out.skip_limit[k] = o.k->cascade_skip_limit[2 * k];
        out.skip_count = std::min(m, 16), out.shadow_count = ns, out.split_run = true;
        if ((n > 1 ? n : 1) > 15) return why = "the split update's cascade count is past the host's", false;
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
