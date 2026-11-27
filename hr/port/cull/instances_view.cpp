// The per-view instance cull (cull_instances_view 0x8363c470 and its template entries, table 0x84c2f838); the overview
// is in cull/instances_view.h. The B<n> names in the section comments are cull_instances_view's basic blocks as
// `tools/re/re --game games/oot fn 0x8363c470` prints them; the template's parts are `if constexpr`, with the
// addresses of entry 80 (group 20) / 32 (group 8) / 77 / 78 where a part is theirs. Exactness: every std::fma is an
// fmadd / fmla of the engine's, in its order (the two view-test paths nest them differently, as the engine does);
// fmaxv keeps a NaN; the compares keep the NaN rules noted.
#include "port/cull/instances_view.h"

#include <array>
#include <cmath>
#include <cstring>
#include <utility>

#include "port/a64.h"
#include "port/math/a64_fused.h"
#include "port/cull/lod_nibble.h"

namespace hr::port::cull {

namespace {

/// fmaxv4 (port/a64.h) for cull_instances_view alone: with a64.h's inline copy shared by the 128 template entries of
/// this file, g++ compiled cull_instances_view differently (another stack frame and register allocation) than the
/// literal form, where it was the only user in its file
float plane_max(const float v[4]) { return fmax_a64(fmax_a64(v[0], v[1]), fmax_a64(v[2], v[3])); }

}  // namespace

/// Phases: the view's camera, occluder and visible list (reset to the arena's cursor); per instance with records:
/// the record cleared, then for a drawn instance in the view the sphere (a query object copy when allowed), the view
/// depth and screen size into the record and the context maxima; the view tests (the occluder path or the plain
/// one), a culled instance losing only its view bit(s); with a mask left: the LOD, the LOD nibble, the read-back
/// request for the main view bit, the visible list. The arena commit ends the cull.
bool cull_instances_view(const InstanceCullModel& model, InstanceCullContext& ctx, ReadbackSet* readback,
                         uint32_t flags, int32_t arena, const lod::LodGlobals& lg, const CullGlobals& cg) {
    // B0..B3
    const InstanceCullView* V = ctx.view;
    const uint32_t flags16 = flags & 0xffff;
    const uint32_t view = V->view_index;                                  // w23
    const uint8_t* T = model.lod_tables + ((uint64_t)view << 8);          // x25
    const CameraRecord* C = V->cameras[model.params->camera_index];       // x21
    const Occluder* O = (flags >> CullFlag::kOccluderBit & 1) ? V->occluder : nullptr;   // [sp+0x48]
    InstanceSet* M = model.instance_set;
    VisibleList& L = M->visible_lists[M->view_count > view ? view : 0];   // x12 (csel hi)
    L.entries = nullptr;
    L.count = 0;
    L.entries = cg.arena_cursor;                                          // 0x8363c524
    const int32_t n = (flags16 & CullFlag::kLodCount) ? model.lod_count : 1;   // w26 (csinc)
    const uint32_t gate = query_object_gate(model.query_object);          // 0x8363c540

    lod::LodQuery P;                                                      // sp+0x58
    P.lod_table = T;
    P.camera = C;
    P.sphere = nullptr;
    P.owner = model.lod_owner;
    P.view_index = view;
    P.occluder_bits = 0;
    P.min_lod = 0;
    P.lod_count = n;
    P.view_depth_limit = V->view_depth_limit;
    P.subject = nullptr;
    P.subject_is_instance = 0;

    uint64_t visible = 0;                                                 // [sp+0x40]
    const uint32_t count = M->instance_count;
    if (count != 0) {                                                     // B4
        const uint32_t adjust = gate & (model.query_flags >> ModelQueryFlag::kMoveSphereBit & 1u);   // [sp+0x3c]
        const uint32_t view_bit = 1u << (view & 31);                      // [sp+0x54]
        for (uint32_t k = 0; k < count; k++) {                            // B5..B10 (a prefetch of the next)
            Instance& I = *M->instances[k];
            if (!(I.flags >> InstanceFlag::kHasRecordsBit & 1)) continue; // B7
            InstanceViewRecord& rec = I.view_records[view];               // B8 (x28)
            rec.visibility_mask = 0;
            if (!(I.flags & InstanceFlag::kDraw)) continue;
            if (!(I.view_mask & view_bit)) continue;                      // B11

            ctx.mask = ctx.full_mask;                                     // B12
            const float* sp = I.world_sphere;                             // x26
            float copy[4];                                                // sp+0xa0
            if (adjust != 0) {                                            // B13
                std::memcpy(copy, I.world_sphere, 16);
                sp = copy;
                InstanceQuery a;
                a.kind = QueryKind::kSphere;
                a.model = &model;
                a.instance = &I;
                a.unk_18 = 0;
                a.view_index = view;
                a.camera = C;
                a.sphere = copy;
                a.unk_38 = 0;
                a.unk_40 = 0;
                query_object_adjust(model.query_object, a);
            }

            // B14..B17: the record (z, the screen size) and the context's maxima
            // a64 forms: a NaN here is stored (the record, the context's maxima) with A64's bits
            const float z = ::hr::port::a64::fadd(::hr::port::a64::fmadd(C->view_rows[2][2], sp[2],
                                                 ::hr::port::a64::fmadd(C->view_rows[2][0], sp[0], ::hr::port::a64::fmul(C->view_rows[2][1], sp[1]))),
                                      C->view_rows[2][3]);
            rec.view_depth = z;
            float ps;
            if (z >= 0.0f || std::isnan(z)) ps = 3.4028235e38f;           // B16 (b.pl)
            else ps = ::hr::port::a64::fdiv(::hr::port::a64::fnmul(C->inv_tan_half_fovy, sp[3]), z);   // B15 (fnmul, fdiv)
            rec.screen_size = ps;
            const float zr = ::hr::port::a64::fadd(z, sp[3]);
            P.sphere = sp;
            P.subject = &I;
            P.occluder_bits = 0;
            P.min_lod = ctx.min_lod;
            P.subject_is_instance = 1;
            ctx.max_depth = ctx.max_depth > zr ? ctx.max_depth : zr;      // fcsel gt
            ctx.max_screen_size = ctx.max_screen_size > ps ? ctx.max_screen_size : ps;

            bool culled;
            if (O) {                                                      // B18..B23, B40: the occluder path
                const float r = sp[3];
                const float rz = rec.view_depth;
                const float d = r - rz;
                if (C->near_distance > d || std::isnan(C->near_distance) || std::isnan(d)) {   // b.hi: greater or unordered
                    culled = true;
                } else {
                    const float vx =
                        std::fma(C->view_rows[0][2], sp[2], std::fma(C->view_rows[0][0], sp[0], C->view_rows[0][1] * sp[1])) +
                        C->view_rows[0][3];
                    const float vy = C->view_rows[1][3] +
                                     std::fma(C->view_rows[1][2], sp[2], std::fma(C->view_rows[1][0], sp[0], sp[1] * C->view_rows[1][1]));
                    float m[4];
                    for (int i = 0; i < 4; i++)
                        m[i] = std::fma(C->side_planes[i][2], rz, std::fma(C->side_planes[i][1], vy, C->side_planes[i][0] * vx)) -
                               C->side_planes[i][3];
                    const float mx = plane_max(m);
                    if (!(mx < r)) {                                      // b.pl
                        culled = true;
                    } else {
                        const float nearest = -rz - r;                    // B20
                        if (nearest < O->skip_depth) {
                            culled = false;
                        } else {
                            const float vc[3] = {vx, vy, rz};             // sp+0xb0
                            const uint32_t t = cull_occluder_sphere_test(*O, vc, r, nearest);   // B21
                            if (!(t & OccluderResult::kNotProvenVisible)) {
                                culled = false;
                            } else if (t & OccluderResult::kCellBits) {   // B22, B40
                                P.occluder_bits = P.occluder_bits | (t & OccluderResult::kCellBits);
                                culled = false;
                            } else {
                                culled = true;                            // B23
                            }
                        }
                    }
                }
            } else {                                                      // B24, B25: the plain path
                const float rz = rec.view_depth;
                const float r = sp[3];
                const float nz = -rz;
                if (C->near_distance - r > nz) {                          // b.gt
                    culled = true;
                } else {
                    // (ld4 .2s from C+0xa8: rows 0 and 1 side by side, the x term the product, y and z fused)
                    const float vx = C->view_rows[0][3] +
                                     std::fma(C->view_rows[0][2], sp[2], std::fma(C->view_rows[0][1], sp[1], C->view_rows[0][0] * sp[0]));
                    const float vy = C->view_rows[1][3] +
                                     std::fma(C->view_rows[1][2], sp[2], std::fma(C->view_rows[1][1], sp[1], C->view_rows[1][0] * sp[0]));
                    float m[4];
                    for (int i = 0; i < 4; i++)
                        m[i] = std::fma(C->side_planes[i][2], rz, std::fma(C->side_planes[i][1], vy, C->side_planes[i][0] * vx)) -
                               C->side_planes[i][3];
                    const float mx = plane_max(m);
                    culled = !(mx < r);                                   // b.pl
                }
            }

            uint32_t mask;
            if (culled) {                                                 // B34: lose the view bit(s)
                const uint8_t b = ctx.model_params->camera_index;
                const uint32_t keep = b == 0 ? ~ViewMask::kCamera0Views : ~(1u << (b & 31));
                mask = keep & ctx.mask;
                ctx.mask = mask;
            } else {
                mask = ctx.mask;                                          // B26
            }
            if (mask == 0) continue;                                      // B27

            // B28..B33: the LOD, the read-back request, the visible list
            rec.visibility_mask = mask;
            lod::choose_instance_lod(rec, P, lg);
            cull_instance_lod_nibble_store(I, rec.lod, view, cg.frame_parity);
            uint32_t m3 = rec.visibility_mask;
            if (m3 & ViewMask::kView) {
                if (rec.occluder_bits == 0) {                             // B35..B37
                    const uint32_t ri = readback->record_count > view ? view : 0;
                    ReadbackRecord& R = readback->records[ri];
                    if ((kReadbackRequested & ~(uint32_t)R.flags) == 0) {
                        ReadbackQueue& Q = R.queues[R.queue_index];
                        const uint32_t slot = Q.counter;                  // ldadd
                        Q.counter = slot + 1;
                        if (slot < Q.capacity) {
                            ReadbackEntry& e = Q.entries[(int32_t)slot];
                            e.kind = ReadbackKind::kInstance;
                            e.subject = &I;
                        }
                    }
                }
                m3 = rec.visibility_mask;                                 // B30
            }
            if (m3 == 0) continue;                                        // B31
            visible = m3 | visible;                                       // B32
            cull_visible_list_add(L, I, (int32_t)view, m3, rec.lod);
            if (I.flags >> InstanceFlag::kContextBit & 1) ctx.flags = ctx.flags | kContextHadFlaggedInstance;   // B33
        }
    }
    cull_arena_commit(L, arena);                                          // B39
    ctx.mask = (uint32_t)visible;
    return visible != 0;
}

// ---- the template entries ------------------------------------------------------------------------------------------

namespace {

/// The first view's tail on an instance record (as the model view loop's on its model-level record)
/// cull_instance_lod_flush 0x835b21f0 (inlined in 79 / 111 after the tbnz on h[I+0x86] bit 5, the same test the
/// function starts with)
void lod_flush(Instance& I, const CullGlobals& cg) {
    if (I.flags & InstanceFlag::kLodChanged) instance_lod_flush(I, instance_lod_buffer(I), cg.lod_flush, *cg.hooks);
}

template <bool G0, bool G1>
void record_tail(const InstanceCullArgs& a, Instance& I, InstanceViewRecord& rec, uint32_t view, const QueryGlobals& qg) {
    QueryRecordTail& x = instance_record_tail(I, view);
    if constexpr (G0 && G1) {
        cull_query_rotate(a.self, rec, x, view, a.count, true, qg);              // 0x8363cff8
    } else if constexpr (G0) {
        cull_query_rotate(a.self, rec, x, view, a.count, false, qg);
    } else if constexpr (G1) {
        x.result_sum = 0;                                                        // stp xzr, xzr [rec+0x30]
        x.result_ratio = 0;
        x.readback_frame = 0;
        const int32_t slots = (int32_t)((uint32_t)model_query_count(a.self) * (uint32_t)a.count);
        rec.query_slot_count = (uint32_t)slots;
        rec.query_block =
            slots >= 1 ? query_block_handle(query_block_alloc(*qg.pool, slots, *qg.alloc, *qg.hooks)) : 0;   // 0x8363bb68
    } else {
        rec.query_slot_count = 0;                                                // entry 66
        rec.query_block = 0;
        x.result_sum = 0;
        x.result_ratio = 0;
        x.readback_frame = 0;
    }
}

}  // namespace

/// cull_instances_view's phases with the parts the entry bits select (cull/instances_view.h); the context is the view
/// loop's full record.
template <uint32_t E>
bool cull_instances_view_entry(const InstanceCullArgs& a, const lod::LodGlobals& lg, const CullGlobals& cg,
                               const QueryGlobals& qg) {
    constexpr uint32_t G = E >> 2;
    constexpr bool First = E & 2, Last = E & 1;
    constexpr bool G0 = G & 1, G1 = G & 2, G2 = G & 4, G3 = G & 8, G4 = G & 16;
    const InstanceCullModel& model = *a.model;
    ViewCullRecord& ctx = *a.record;
    const CullView* V = ctx.view;
    const uint32_t flags16 = a.flags & 0xffff;
    const uint32_t view = V->view_index;
    const uint8_t* T = model.lod_tables + ((uint64_t)view << 8);
    const CameraRecord* C = &V->cameras[model.params->camera_index]->record;
    [[maybe_unused]] const Occluder* O = nullptr;
    if constexpr (G4) O = (a.flags >> CullFlag::kOccluderBit & 1) ? V->occluder : nullptr;
    InstanceSet* M = model.instance_set;
    VisibleList& L = M->visible_lists[M->view_count > view ? view : 0];
    L.entries = nullptr;
    L.count = 0;
    L.entries = cg.arena_cursor;
    const int32_t n = (flags16 & CullFlag::kLodCount) ? model.lod_count : 1;
    const uint32_t gate = query_object_gate(model.query_object);

    lod::LodQuery P;
    P.lod_table = T;
    P.camera = C;
    P.owner = model.lod_owner;
    P.view_index = view;
    P.lod_count = n;
    P.view_depth_limit = V->view_depth_limit;

    uint64_t visible = 0;
    const uint32_t count = M->instance_count;
    if (count != 0) {
        const uint32_t adjust = gate & (model.query_flags >> ModelQueryFlag::kMoveSphereBit & 1u);
        const uint32_t view_bit = 1u << (view & 31);
        for (uint32_t k = 0; k < count; k++) {
            Instance& I = *M->instances[k];
            if (!(I.flags >> InstanceFlag::kHasRecordsBit & 1)) continue;
            InstanceViewRecord& rec = I.view_records[view];
            rec.visibility_mask = 0;
            if constexpr (First) record_tail<G0, G1>(a, I, rec, view, qg);
            if (!(I.flags & InstanceFlag::kDraw)) {
                if constexpr (Last) lod_flush(I, cg);                            // 0x8363caf8
                continue;
            }
            if (!(I.view_mask & view_bit)) {                                     // b.eq 0x8363caf4 (entry 77)
                if constexpr (Last) lod_flush(I, cg);
                continue;
            }

            ctx.mask = ctx.full_mask;
            const float* sp = I.world_sphere;
            float copy[4];
            if (adjust != 0) {
                std::memcpy(copy, I.world_sphere, 16);
                sp = copy;
                InstanceQuery h;
                h.kind = QueryKind::kSphere;
                h.model = &model;
                h.instance = &I;
                h.view_index = view;
                h.camera = C;
                h.sphere = copy;
                query_object_adjust(model.query_object, h);
            }

            // a64 forms: a NaN here is stored (the record, the context's maxima) with A64's bits
            const float z = ::hr::port::a64::fadd(::hr::port::a64::fmadd(C->view_rows[2][2], sp[2],
                                                 ::hr::port::a64::fmadd(C->view_rows[2][0], sp[0], ::hr::port::a64::fmul(C->view_rows[2][1], sp[1]))),
                                      C->view_rows[2][3]);
            rec.view_depth = z;
            float ps;
            if (z >= 0.0f || std::isnan(z)) ps = 3.4028235e38f;
            else ps = ::hr::port::a64::fdiv(::hr::port::a64::fnmul(C->inv_tan_half_fovy, sp[3]), z);
            rec.screen_size = ps;
            const float zr = ::hr::port::a64::fadd(z, sp[3]);
            P.sphere = sp;
            P.subject = &I;
            P.occluder_bits = 0;
            P.min_lod = ctx.min_lod;
            P.subject_is_instance = 1;
            ctx.max_depth = ctx.max_depth > zr ? ctx.max_depth : zr;
            ctx.screen_size = ctx.screen_size > ps ? ctx.screen_size : ps;

            if constexpr (G4) {                                                  // the view tests
                bool culled;
                if (O) {
                    const float r = sp[3];
                    const float rz = rec.view_depth;
                    const float d = r - rz;
                    if (C->near_distance > d || std::isnan(C->near_distance) || std::isnan(d)) {
                        culled = true;
                    } else {
                        const float vx =
                            std::fma(C->view_rows[0][2], sp[2], std::fma(C->view_rows[0][0], sp[0], C->view_rows[0][1] * sp[1])) +
                            C->view_rows[0][3];
                        const float vy =
                            C->view_rows[1][3] +
                            std::fma(C->view_rows[1][2], sp[2], std::fma(C->view_rows[1][0], sp[0], sp[1] * C->view_rows[1][1]));
                        float m[4];
                        for (int i = 0; i < 4; i++)
                            m[i] = std::fma(C->side_planes[i][2], rz,
                                            std::fma(C->side_planes[i][1], vy, C->side_planes[i][0] * vx)) -
                                   C->side_planes[i][3];
                        if (!(fmaxv4(m) < r)) {
                            culled = true;
                        } else {
                            const float nearest = -rz - r;
                            if (nearest < O->skip_depth) {
                                culled = false;
                            } else {
                                const float vc[3] = {vx, vy, rz};
                                // no `stale`: a projection mode b[O+0x6de] >= 3 leaves the engine's rectangle slot
                                // unwritten (79 / 111: [x29-0xa0], also the near query's record; the out-of-line
                                // test: its own sp+0x10). The only store seen is 0 (0x80ec8cf4); modes 0..2 equal.
                                const uint32_t t = cull_occluder_sphere_test(*O, vc, r, nearest);
                                if (!(t & OccluderResult::kNotProvenVisible)) {
                                    culled = false;
                                } else if (t & OccluderResult::kCellBits) {
                                    P.occluder_bits = P.occluder_bits | (t & OccluderResult::kCellBits);
                                    culled = false;
                                } else {
                                    culled = true;
                                }
                            }
                        }
                    }
                } else {
                    const float rz = rec.view_depth;
                    const float r = sp[3];
                    if (C->near_distance - r > -rz) {
                        culled = true;
                    } else {
                        const float vx =
                            C->view_rows[0][3] +
                            std::fma(C->view_rows[0][2], sp[2], std::fma(C->view_rows[0][1], sp[1], C->view_rows[0][0] * sp[0]));
                        const float vy =
                            C->view_rows[1][3] +
                            std::fma(C->view_rows[1][2], sp[2], std::fma(C->view_rows[1][1], sp[1], C->view_rows[1][0] * sp[0]));
                        float m[4];
                        for (int i = 0; i < 4; i++)
                            m[i] = std::fma(C->side_planes[i][2], rz,
                                            std::fma(C->side_planes[i][1], vy, C->side_planes[i][0] * vx)) -
                                   C->side_planes[i][3];
                        culled = !(fmaxv4(m) < r);
                    }
                }
                if (culled) {
                    const uint8_t b = ctx.model_params->camera_index;
                    const uint32_t keep = b == 0 ? ~ViewMask::kCamera0Views : ~(1u << (b & 31));
                    ctx.mask = keep & ctx.mask;
                }
            }
            if constexpr (G2) {                                                  // 0x8363d758..0x8363d7cc
                const uint8_t camera_index = ctx.model_params->camera_index;
                const uint32_t vb = camera_index == 0 ? ViewMask::kCamera0Views : 1u << (camera_index & 31);
                if ((vb & ctx.mask) != 0 && (I.flags >> InstanceFlag::kEntryFrom90Bit & 1)) {
                    NearViewBits* q = instance_depth_bits(I);
                    if (q) {
                        const uint32_t bit = 1u << (ctx.view->view_index & 31);
                        if (ctx.max_depth < ctx.view->near_flag_depth) {         // b.pl skips
                            q->near_views = (uint16_t)(q->near_views | bit);
                            ctx.flags = ctx.flags | RecordFlag::kNearDepth;
                        } else {
                            q->near_views = (uint16_t)(q->near_views & ~bit);
                        }
                    }
                }
            }
            if constexpr (G3) cull_cascade_mask_instance(rec.screen_size, ctx, *a.cascades, sp);   // 0x83630a38
            const uint32_t mask = ctx.mask;
            if (mask == 0) continue;

            rec.visibility_mask = mask;
            lod::choose_instance_lod(rec, P, lg);
            cull_instance_lod_nibble_store(I, rec.lod, view, cg.frame_parity);
            if constexpr (Last) lod_flush(I, cg);                                // 0x8363cd38
            uint32_t m3 = rec.visibility_mask;
            if (m3 & ViewMask::kView) {
                if (rec.occluder_bits == 0) {
                    ReadbackSet* rb = a.readback;
                    const uint32_t ri = rb->record_count > view ? view : 0;
                    ReadbackRecord& R = rb->records[ri];
                    if ((kReadbackRequested & ~(uint32_t)R.flags) == 0) {
                        ReadbackQueue& Q = R.queues[R.queue_index];
                        const uint32_t slot = Q.counter;
                        Q.counter = slot + 1;
                        if (slot < Q.capacity) {
                            ReadbackEntry& e = Q.entries[(int32_t)slot];
                            e.kind = ReadbackKind::kInstance;
                            e.subject = &I;
                        }
                    }
                }
                m3 = rec.visibility_mask;
            }
            if (m3 == 0) continue;
            visible = m3 | visible;
            cull_visible_list_add(L, I, (int32_t)view, m3, rec.lod);
            if (I.flags >> InstanceFlag::kContextBit & 1) ctx.flags = ctx.flags | kContextHadFlaggedInstance;
        }
    }
    arena_commit(L, a.arena, cg.arena, *cg.hooks);                              // 111: inline 0x83647cc0
    ctx.mask = (uint32_t)visible;
    return visible != 0;
}

namespace {

using Entry = bool (*)(const InstanceCullArgs&, const lod::LodGlobals&, const CullGlobals&, const QueryGlobals&);

template <uint32_t... I>
constexpr auto make_table(std::integer_sequence<uint32_t, I...>) {
    return std::array<Entry, sizeof...(I)>{&cull_instances_view_entry<I>...};
}

constexpr auto kTable = make_table(std::make_integer_sequence<uint32_t, 128>{});   // 0x84c2f838


}  // namespace

uint32_t cull_instances_view_call(uint32_t entry, const InstanceCullArgs& a, const lod::LodGlobals& lg,
                                  const CullGlobals& cg, const QueryGlobals& qg) {
    entry &= 127;
    return kTable[entry](a, lg, cg, qg) ? 1u : 0u;
}

}  // namespace hr::port::cull
