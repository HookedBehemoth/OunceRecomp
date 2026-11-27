// The model's view loop (cull_model_views_*, the table 0x84c30038); the overview is in cull/model_views.h. Addresses
// are entry 31's (0x8365d720..0x8365dfc8, index bits 0..4: every call), entry 0's (0x8364f5d0) where a bit drops a
// part; the parts a bit selects are `if constexpr`. Exactness: the view depth's fmadds keep the engine's order, the
// screen size's b.pl takes >= 0 and unordered, the fade's two fcsel keep their NaN results (gt / mi: a NaN t stays).
#include "port/cull/model_views.h"

#include <array>
#include <cmath>
#include <cstring>
#include <utility>

#include "port/cull/camera_aabb.h"

namespace hr::port::cull {

namespace {

const ViewCamera& camera_of(const ViewCullRecord& r) { return *r.view->cameras[r.model_params->camera_index]; }

/// mov 3 / lsl 1, b22; csel eq: the record's view bits
uint32_t record_view_bits(uint8_t camera_index) {
    return camera_index == 0 ? ViewMask::kCamera0Views : 1u << (camera_index & 31);
}

/// The model-level record's query words at the record's exits (index bits 0 and 1)
template <bool B0, bool B1>
void query_tail(ViewsModel& model, ModelLodBlock& T, uint32_t view, int32_t count, const ViewsGlobals& g) {
    if constexpr (B0 && B1) {
        cull_query_rotate(model.self, T.record, T.query_tail, view, count, true, g.query);   // 0x8365de58 / 0x8365df34
    } else if constexpr (B0) {
        cull_query_rotate(model.self, T.record, T.query_tail, view, count, false, g.query);
    } else if constexpr (B1) {
        T.query_tail.result_sum = 0;                                                 // stp xzr, xzr [T+0x80]
        T.query_tail.result_ratio = 0;
        T.query_tail.readback_frame = 0;
        const int32_t slots = (int32_t)((uint32_t)model_query_count(model.self) * (uint32_t)count);
        T.record.query_slot_count = (uint32_t)slots;
        T.record.query_block =
            slots >= 1 ? query_block_handle(query_block_alloc(*g.query.pool, slots, *g.query.alloc, *g.query.hooks)) : 0;
    } else {
        T.record.query_slot_count = 0;                                               // 0x8364fa54 / 0x8364fa78
        T.record.query_block = 0;
        T.query_tail.result_sum = 0;
        T.query_tail.result_ratio = 0;
        T.query_tail.readback_frame = 0;
    }
}

/// 0x8365dea8..0x8365df20: the model's read-back request (the record's main view bit, no occluder bits)
void request_model_readback(const ViewsModel& model, const ModelLodBlock& T, const CullCalc& k, uint32_t view) {
    if (!(T.record.visibility_mask & ViewMask::kView) || T.record.occluder_bits != 0) return;
    ReadbackRecord& rr = k.readback[k.readback_count > view ? view : 0];             // csel hi
    if ((kReadbackRequested & ~(uint32_t)rr.flags) != 0) return;                     // bics
    ReadbackQueue& q = rr.queues[rr.queue_index];
    const uint32_t slot = q.counter;                                                 // ldadd
    q.counter = slot + 1;
    if (slot >= q.capacity) return;                                                  // b.hs
    ReadbackEntry& e = q.entries[(int32_t)slot];
    e.kind = ReadbackKind::kModel;
    e.subject = model.self;
}

}  // namespace

/// Phases: the views of the mask; the query object gates; per view the record's full mask and flags and the query
/// objects' view bit cleared; then the instance set path (the box tests, the cascade box, the instance cull) or the
/// model sphere path (depth, screen size, the sphere tests, the LOD, the read-back request, the query tail); a kept
/// record's finish. The query objects' moves: the sphere's copy is the one tested, the box's copies are not read back
/// (C).
template <uint32_t Index>
uint32_t cull_model_views(ViewsModel& model, const CullView* views, int32_t count, ViewCullRecord* recs, CullCalc* k,
                          uint32_t mask, uint64_t flags, int32_t arena, const ViewsGlobals& g) {
    constexpr bool B0 = Index & 1, B1 = Index & 2, B2 = Index & 4, B3 = Index & 8, B4 = Index & 16, B5 = Index & 32;
    constexpr uint32_t group = Index & 31;
    const uint32_t F = (uint32_t)flags & 0xffff;                                     // w19

    // 0x8365d768..0x8365d7b8: the views to test
    int32_t idx[64];
    int32_t n = 0;
    if (count >= 1 && !(model.flags >> ModelFlag::kNoViewsBit & 1)) {
        const CullView* V = views;
        for (uint64_t i = 0; i != (uint32_t)count; i++, V++)
            if ((mask >> (V->view_index & 31)) & 1) idx[n++] = (int32_t)i;
    }

    const int32_t lodn = (F & CullFlag::kLodCount) ? model.lod_count : 1;            // csinc ne
    const uint32_t g1 = query_object_gate(model.query_object);                       // 0x8365d7dc
    const uint32_t flags_a = model.query_flags;
    const uint32_t g2 = query_object_gate(model.query_object);                       // 0x8365d7f4
    const uint32_t flags_b = model.query_flags;
    ViewsInstanceSet* X = model.instance_set;                                        // read once
    float copy[4] = {};                                                              // sp+0xb0 (zeroed)
    if (n - 1 < 0) {                                                                 // b.lt 0x8365df8c
        recs[0].view = nullptr;
        return mask;
    }
    [[maybe_unused]] const uint32_t move_box = g2 & ((flags_b & ModelQueryFlag::kMoveBox) >> ModelQueryFlag::kMoveBoxBit);
    const uint32_t move_sphere = g1 & ((flags_a & ModelQueryFlag::kMoveSphere) >> ModelQueryFlag::kMoveSphereBit);
    uint8_t base_flags;                                                              // [sp+0x44]
    if constexpr (B5 && B3) base_flags = RecordFlag::kFlags8Bits;
    else if constexpr (B5) base_flags = RecordFlag::kFlags8Bit3;
    else if constexpr (B3) base_flags = (F >> CullFlag::kRecordFlags8Bit & 1) ? RecordFlag::kFlags8Bits : 0;   // sbfx, & 0x18
    else base_flags = (uint8_t)((F >> CullFlag::kRecordFlags8Bit & 1) << RecordFlag::kFlags8Bit3Bit);

    uint32_t result = mask;                                                          // sp+0x78
    int64_t cnt = 0;                                                                 // sp+0x80
    for (int64_t kk = 0; kk != n; kk++) {
        // 0x8365d878..0x8365d99c: the record
        const CullView& V = views[idx[kk]];
        const ModelCullParams* params = model.params;
        const uint32_t view = V.view_index;
        const ViewCamera* C = V.cameras[params->camera_index];
        const float* sph = X ? model.instance_set->sphere : model.sphere;            // csel eq ([model+0x48] re-read)
        if (move_sphere) {                                                           // 0x8365d8ac
            std::memcpy(copy, sph, sizeof copy);
            sph = copy;
            ModelQuery a;
            a.kind = QueryKind::kSphere;
            a.model = &model;
            a.view_index = view;
            a.camera = C;
            a.sphere = copy;
            query_object_adjust(model.query_object, a);
            params = model.params;                                                   // 0x8365d8ec
        }
        ModelLodBlock* blocks = model.lod_blocks;                                    // 0x8365d8fc
        ViewCullRecord& R = recs[cnt];
        R.view = &V;
        R.model_params = params;
        R.screen_size = 0;                                                           // w28 = 0 (the word)
        R.min_lod = 0;
        R.occluder_bits = 0;
        uint32_t full = record_view_bits(params->camera_index);
        R.full_mask = full;
        const uint32_t model_bits = params->cull_bits;
        const uint32_t view_bits = V.cull_bits;
        if ((params->flags >> ModelCullFlag::kSecondCameraBit & 1) && (V.flags >> ViewFlag::kSecondCameraBit & 1)) {   // 0x8365df48
            full |= ViewMask::kSecondCamera;
            R.full_mask = full;
        }
        const uint32_t cull_bits = view_bits & model_bits;
        if (cull_bits >> ViewCullBit::kCascadesBit & 1) {
            full = (params->cull_bits & kModelCascadeBits) << ViewMask::kCascade0Bit | full;       // ubfiz #5, #4
            R.full_mask = full;
        }
        if (cull_bits >> ViewCullBit::kMaskBit9Bit & 1) {                            // 0x8365df3c
            full |= ViewMask::kBit9;
            R.full_mask = full;
        }
        R.lod = 0;
        R.unk_18 = V.unk_03 & params->unk_31;
        R.max_depth = -3.40282347e+38f;                                              // -FLT_MAX (0xff7fffff)
        R.fade = 1.0f;
        R.mask = full;
        R.unk_14 = kRecordUnk14Initial;
        R.flags = (uint8_t)(base_flags | (cull_bits >> ViewCullBit::kCascadesBit & 1) << RecordFlag::kCascadeTestBit |
                            (V.flags >> ViewFlag::kRecordFlag5Bit & 1) << RecordFlag::kView5Bit);

        // 0x8365d9a0..0x8365da04: the query objects lose the view's bit
        const uint32_t bit = 1u << (view & 31);
        if (model_query_count(model.self) >= 1) {
            int32_t j = 0;
            do {
                QueryObject* o = model_query_object(model.self, j);
                j = j + 1;
                o->passed_views &= ~bit;
                o->passed_views_second &= ~bit;
            } while (j < model_query_count(model.self));
        }
        ModelLodBlock& T = blocks[view];                                             // 0x8365da08
        bool keep;
        if (X) {
            // 0x8365da10..0x8365dc64: the instance set
            keep = false;
            if (X->instance_count != 0) {
                const float* lo = X->box;                                            // x19 = X+0x74
                const float* hi = X->box + 3;                                        // [sp+0x68] = X+0x80
                if constexpr (B4) {
                    if (move_box) {                                                  // 0x8365da24
                        float clo[3], chi[3];                                        // sp+0xa0, sp+0x90
                        std::memcpy(clo, lo, sizeof clo);
                        std::memcpy(chi, hi, sizeof chi);
                        ModelQuery a;
                        a.kind = QueryKind::kBox;
                        a.model = &model;
                        a.view_index = view;
                        a.camera = C;
                        a.box_min = clo;
                        a.box_max = chi;
                        query_object_adjust(model.query_object, a);                  // the copies are not read back
                    }
                    // 0x8365da8c..0x8365dba8: cull_camera_aabb_test5's operations inlined on the record's camera
                    const uint8_t camera_index = R.model_params->camera_index;
                    if (!cull_camera_aabb_test5(camera_of(R).world_bounds, lo, hi))
                        R.mask = R.mask & ~record_view_bits(camera_index);
                    if (R.full_mask >> ViewMask::kSecondCameraBit & 1) {             // 0x8365df5c
                        if (!(cull_camera_aabb_test5(R.view->second_camera->world_bounds, lo, hi) & 1))
                            R.mask = R.mask & ~ViewMask::kSecondCamera;
                    }
                }
                if constexpr (B3 && !B5) {                                           // 0x8365dbb4
                    if (!(lo[0] > hi[0]) && !(lo[1] > hi[1]) && !(lo[2] > hi[2]))
                        cull_cascade_mask_box(1.0f, R, k->cascades, X->box, (uint32_t)arena);
                }
                T.record.visibility_mask = R.mask;                                   // 0x8365dc08
                if (T.record.visibility_mask != 0 || (model.params->flags >> ModelCullFlag::kKeepEmptyBit & 1)) {
                    const uint32_t entry = group * 4 + (kk == 0 ? 2 : 0) + (kk == n - 1 ? 1 : 0);
                    const uint32_t r = call_instances_view(entry, model, R, count, k, F, arena);   // 0x8365dc60
                    keep = r & 1;
                }
            }
        } else {
            // 0x8365dd3c..0x8365df34: the model sphere (the view depth and the screen size)
            const CameraRecord& c = C->record;
            float z = std::fma(c.view_rows[2][0], sph[0], c.view_rows[2][1] * sph[1]);
            z = std::fma(c.view_rows[2][2], sph[2], z);
            z = z + c.view_rows[2][3];
            T.record.view_depth = z;                                                 // T+0x60
            float ps;
            if (z < 0.0f) ps = -(c.inv_tan_half_fovy * sph[3]) / z;                  // fnmul, fdiv
            else ps = 3.40282347e+38f;                                               // b.pl (>= 0 or unordered)
            T.record.screen_size = ps;                                               // T+0x5c
            R.screen_size = ps;
            R.max_depth = z + sph[3];
            if constexpr (B4) cull_model_sphere_view_test(T.record.view_depth, R, sph, F);   // 0x8365ddbc
            if constexpr (B3 && !B5)
                cull_cascade_mask_sphere(R.screen_size, R, k->cascades, sph, (uint32_t)arena);   // 0x8365ddd8
            T.record.visibility_mask = R.mask;                                       // 0x8365dde0
            bool lod = T.record.visibility_mask != 0 || (model.params->flags >> ModelCullFlag::kKeepEmptyBit & 1);
            bool tail_and_cull = !lod;
            if (lod) {
                lod::LodQuery P;                                                     // fp-0x60
                P.lod_table = T.lod_table;
                P.camera = &C->record;
                P.sphere = sph;
                P.owner = model.lod_owner;
                P.view_index = view;
                P.occluder_bits = R.occluder_bits;
                P.min_lod = R.min_lod;
                P.lod_count = lodn;
                P.view_depth_limit = V.view_depth_limit;
                P.subject = model.unit;
                P.subject_is_instance = 0;
                lod::choose_instance_lod(T.record, P, g.lod);                        // 0x8365de2c
                R.mask = T.record.visibility_mask;
                if (R.mask == 0 && !(model.params->flags >> ModelCullFlag::kKeepEmptyBit & 1)) tail_and_cull = true;
            }
            if (tail_and_cull) {
                query_tail<B0, B1>(model, T, view, count, g);                        // 0x8365de48
                keep = false;
            } else {
                if constexpr (B2) {                                                  // 0x8365de84
                    if (R.max_depth < R.view->near_flag_depth) R.flags = R.flags | RecordFlag::kNearDepth;   // b.pl skips
                }
                request_model_readback(model, T, *k, view);
                query_tail<B0, B1>(model, T, view, count, g);                        // 0x8365df34
                keep = true;
            }
        }
        if (!keep) {                                                                 // 0x8365de5c
            result = result & ~bit;
            continue;
        }
        // 0x8365dc68..0x8365dd38: the record's finish
        if constexpr (B2 && B4) {
            if (model.near_view_bits && (R.flags >> RecordFlag::kNearDepthBit & 1))
                model.near_view_bits->near_views = (uint16_t)(model.near_view_bits->near_views | 1u << (R.view->view_index & 31));
        }
        const uint8_t lodv = T.record.lod;                                           // T+0x64
        const ViewCamera& C2 = camera_of(R);
        const float t = (C2.record.near_distance - R.max_depth) * C2.fade_scale;
        float f = t > 1.0f ? 1.0f : t;                                               // fcsel gt
        f = t < 0.0f ? 0.0f : f;                                                     // fcsel mi
        R.lod = lodv;
        const int32_t want = (int32_t)R.model_params->lod_bias + (int32_t)lodv;
        const int32_t last = (int32_t)model.lod_count - 1;
        R.biased_lod = (uint8_t)(want < last ? want : last);                         // csel lt
        R.fade = f;
        if ((R.mask & record_view_bits(R.model_params->camera_index)) == 0) R.unk_14 = kRecordUnk14Culled;   // 0x8365dd2c
        if (!(R.mask >> ViewMask::kSecondCameraBit & 1)) R.unk_14 = R.unk_14 & ~kRecordUnk14Culled;
        cnt = cnt + 1;
    }
    recs[(int32_t)cnt].view = nullptr;                                               // 0x8365df98
    return result;
}

namespace {

using Entry = uint32_t (*)(ViewsModel&, const CullView*, int32_t, ViewCullRecord*, CullCalc*, uint32_t, uint64_t,
                           int32_t, const ViewsGlobals&);

template <uint32_t... I>
constexpr auto make_table(std::integer_sequence<uint32_t, I...>) {
    return std::array<Entry, sizeof...(I)>{&cull_model_views<I>...};
}

constexpr auto kTable = make_table(std::make_integer_sequence<uint32_t, 64>{});   // 0x84c30038

}  // namespace

uint32_t cull_model_views_call(uint32_t index, ViewsModel& model, const CullView* views, int32_t count,
                               ViewCullRecord* recs, CullCalc* k, uint32_t mask, uint64_t flags, int32_t arena,
                               const ViewsGlobals& g) {
    return kTable[index & 63](model, views, count, recs, k, mask, flags, arena, g);
}

}  // namespace hr::port::cull
