// The model culler's per-view bookkeeping (model_cube_cull 0x8366c1d0, cull_query_rotate 0x8366cb40 /
// cull_query_rotate_pair 0x8366cdc0, cull_visible_list_add 0x8366d170); the overview is in cull/visible_list.h. The
// B<n> names in model_cube_cull's section comments are its basic blocks as `tools/re/re --game games/oot fn
// 0x8366c1d0` prints them; cull_query_rotate's addresses are 0x8366cb40's (the pair's read-back is the same operations
// in another block order). Exactness: the fmul / fmla / fadd order and the NaN rules noted are the engine's.
#include "port/cull/visible_list.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"
#include "port/cull/bookkeeping.h"
#include "port/cull/cube_record.h"

namespace hr::port::cull {

// ---- model_cube_cull 0x8366c1d0 -----------------------------------------------------------------------------------

bool cube_sphere_in(const CubeFaceCamera& c, const float s[4]) {
    const float x = s[0], y = s[1], z = s[2], r = s[3];                  // ldp s0, s5; ldp s5, s0, [+8]
    float p[4];
    for (int i = 0; i < 4; i++) {
        float v = c.view_columns[0][i] * x;                             // fmul v6, v1, v0.s[0]
        v = std::fma(c.view_columns[1][i], y, v);                       // fmla v6, v2, v5.s[0]
        v = std::fma(c.view_columns[2][i], z, v);                       // fmla v6, v3, v5.s[0]
        p[i] = c.view_columns[3][i] + v;                                // fadd v1, v4, v6
    }
    const float nz = -p[2];                                             // fneg s2
    if (c.near_distance - r > nz) return false;                         // fsub; fcmp; b.gt
    const float far_d = nz - r;
    if (c.far_distance < far_d) return false;                           // fcmp s3, s2; b.mi
    float d[4];
    for (int j = 0; j < 4; j++) {                                       // ld4 {v2..v5}, [c+8]
        float v = c.side_planes[j][0] * p[0];                           // fmul
        v = std::fma(c.side_planes[j][1], p[1], v);                     // fmla
        v = std::fma(c.side_planes[j][2], p[2], v);                     // fmla
        d[j] = v - c.side_planes[j][3];                                 // fsub
    }
    return fmaxv4(d) < r;                                               // fcmp s1, s0; b.pl skips (>= or NaN)
}

/// Phases: the face mask (every face without the box flag; else the model's sphere per face, or the instance set's
/// box per face through cull_camera_aabb_test, the query object's adjust call moving a copy first when its gate and
/// the model's flag allow); nothing when no face is kept; then each shape whose material casts into the cube gets a
/// cube record, and the model's params note the lists it went into. The gate is called, never devirtualized here.
uint32_t model_cube_cull(CubeModel& model, CubeFaceSet& set, bool box, const CubeGlobals& g) {
    if (set.face_count == 0) return 0;                                  // B0 -> B14
    uint32_t mask;                                                      // w21
    if (!box) {                                                         // B1 -> B20: every face
        mask = ~(0xffffffffu << ((uint32_t)set.face_count & 31));
    } else if (model.instance_set == nullptr) {                         // B2..B12: the model's sphere
        const uint32_t gate = query_object_gate(model.query_object);
        if (set.face_count < 1) return 0;                               // B3 -> B12
        const uint32_t adjust = gate & (model.query_flags >> ModelQueryFlag::kMoveSphereBit & 1u);
        mask = 0;
        int64_t k = 0;
        do {                                                            // B5
            const float* sp = model.sphere;                             // x23
            float copy[4] = {0, 0, 0, 0};                               // stp xzr, xzr, [sp, #8]
            if (adjust != 0) {                                          // B29
                std::memcpy(copy, sp, 16);
                CubeQuery q;                                            // sp+0x28
                q.kind = QueryKind::kSphere;
                q.model = &model;
                q.unk_10 = 0, q.unk_18 = 0;
                q.face_index = (uint32_t)k;
                q.camera = set.face_cameras[k];
                q.sphere = copy;
                q.box_min = nullptr, q.box_max = nullptr;
                query_object_adjust(model.query_object, q);
                sp = copy;
            }
            const CubeFaceCamera& c = *set.face_cameras[k];             // B6
            if (cube_sphere_in(c, sp)) mask |= 1u << ((uint32_t)k & 31);   // B9
            k = k + 1;
        } while (k < (int64_t)set.face_count);                          // ldrsw; b.lt
        if (mask == 0) return 0;                                        // B11 -> B12
    } else {                                                            // B15..B33: the instance set's box
        const InstanceSetBounds& X = *model.instance_set;               // x24
        const uint32_t gate = query_object_gate(model.query_object);
        const int32_t n = set.face_count;                               // w23
        if (n < 1) {
            mask = 0;                                                   // B28
        } else if (!(gate & (model.query_flags >> ModelQueryFlag::kMoveBoxBit & 1u) & 1)) {
            mask = 0;                                                   // B17
            for (uint64_t k = 0; k != (uint64_t)(uint32_t)n; k++)      // B18 (cmp x23, x22; b.ne)
                if (cull_camera_aabb_test(set.face_cameras[k]->world_bounds, X.box_min, X.box_max))
                    mask |= 1u << ((uint32_t)k & 31);
        } else {                                                        // B30: one copy, adjusted per face
            float mn[3], mx[3];                                         // sp+8, sp+0x18
            std::memcpy(mn, X.box_min, 12);
            std::memcpy(mx, X.box_max, 12);
            CubeQuery q;
            q.kind = QueryKind::kBox;
            q.model = &model;
            q.unk_10 = 0, q.unk_18 = 0;
            q.face_index = 0;
            q.camera = set.face_cameras[0];
            q.sphere = nullptr;
            q.box_min = mn, q.box_max = mx;
            query_object_adjust(model.query_object, q);
            mask = cull_camera_aabb_test(set.face_cameras[0]->world_bounds, mn, mx) & 1u;
            if (set.face_count >= 2) {                                  // B31
                int64_t k = 1;                                          // x28 = x27 - 1
                do {                                                    // B32
                    q.kind = QueryKind::kBox;
                    q.model = &model;
                    q.unk_10 = 0, q.unk_18 = 0;
                    q.face_index = (uint32_t)k;
                    q.camera = set.face_cameras[k];
                    q.sphere = nullptr;
                    q.box_min = mn, q.box_max = mx;
                    query_object_adjust(model.query_object, q);
                    if (cull_camera_aabb_test(set.face_cameras[k]->world_bounds, mn, mx))
                        mask |= 1u << ((uint32_t)k & 31);
                    k = k + 1;
                } while (k < (int64_t)set.face_count);                  // ldrsw x8, [x19]; cmp x27, x8; b.lt
            }
        }
        if (mask == 0) return 0;                                        // B11 -> B12
    }

    // B21..B27: the shapes' records
    const int32_t lmax = (int32_t)((uint32_t)model.lod_count - 1u);
    const int32_t lod = set.lod_limit < lmax ? set.lod_limit : lmax;    // csel lt (w22)
    const uint32_t count = model.shape_count;
    for (uint32_t i = 0; i < count; i++) {                              // B23
        const CubeShape* sh = model_shape_at(model, model.shape_indices[i]);   // vfunc +0x1f0, never devirtualized here
        if (!(model.params->materials[(uint64_t)sh->material_index * kMaterialStride] & kMaterialCastsIntoCube)) continue;
        const int32_t sel = cull_cube_record_add(set, *sh, mask, (uint32_t)lod, g);   // B24
        if (sel == -1) continue;
        model.params->cube_lists |= kCubeListBit0 << ((uint32_t)sel & 31);   // B25
    }
    return 1;                                                           // B27
}

// ---- cull_query_rotate 0x8366cb40 / cull_query_rotate_pair 0x8366cdc0 --------------------------------------------

namespace {

/// csel: ccmp of (res, o & bit): res != 0 or the bit already set -> o | bit, else o & ~bit (= o)
uint32_t merge_bit(uint32_t o, uint64_t res, uint32_t bit) {
    const bool ne = res != 0 || (o & bit) != 0;
    return ne ? (o | bit) : (o & ~bit);
}

}  // namespace

/// Phases: the read-back, only when the previous block was issued two frames ago: per query object j, the slot of
/// this view in the block's current row (u1) and in the previous record's slots (u2), each read when issued, OR the
/// view's bit into the object's passed views and sum the second results; the sum and its ratio to the block's slot
/// total go into the tail. Then the rotation: the current block becomes the previous one and a new block of
/// n·count (pair: (n + n)·count) slots is allocated. The model's query count n is re-called where the code calls it.
void cull_query_rotate(const void* model, InstanceViewRecord& q, QueryRecordTail& x, uint32_t view, int32_t count,
                       bool pair, const QueryGlobals& g) {
    const uint32_t frame = g.frame;                                        // 0x8366cb78
    x.result_sum = 0;                                                      // stp xzr, xzr [Q+0x30]
    x.result_ratio = 0;
    x.readback_frame = 0;
    const QueryBlock* B = query_block_from_handle(x.previous_block);
    if (B && B->issue_frame + kQueryReadbackLatency == frame) {            // 0x8366cb8c..0x8366cb9c
        uint64_t sum = 0;                                                  // x27
        if (model_query_count(model) >= 1) {                               // 0x8366cbb4
            const uint32_t bit = 1u << (view & 31);                        // w28
            int32_t j = 0;
            do {
                QueryObject* o = model_query_object(model, j);             // 0x8366cbe8
                const int32_t i7 = (int32_t)((uint32_t)model_query_count(model) * view);   // mul w26
                const int32_t prev = (int32_t)x.previous_slot_count;       // w22
                B = query_block_from_handle(x.previous_block);
                const int32_t u1 = (int32_t)((uint32_t)j + (uint32_t)i7);  // adds
                const int32_t u2 = (int32_t)((uint32_t)u1 + (uint32_t)prev);
                uint32_t cnt = B->slots_per_row;
                if (u1 >= 0 && (uint32_t)u1 < cnt) {                       // b.mi, b.hs
                    uint32_t i = (uint32_t)j + ((uint32_t)B->row * cnt + (uint32_t)i7);
                    if (!(i < B->flag_count)) i = 0;
                    if (B->slot_flags[i] & kQuerySlotIssued) {
                        uint64_t res = 0;
                        query_result_read(*B, res, 0, u2, *g.hooks);       // 0x8366cc58
                        o->passed_views = merge_bit(o->passed_views, res, bit);
                        B = query_block_from_handle(x.previous_block);
                        cnt = B->slots_per_row;
                    }
                }
                if (u2 >= 0 && (uint32_t)u2 < cnt) {                       // 0x8366cc88: tbnz bit 31, b.hs
                    uint32_t i = ((uint32_t)j + (uint32_t)i7) + (cnt * (uint32_t)B->row + (uint32_t)prev);
                    if (!(i < B->flag_count)) i = 0;
                    if (B->slot_flags[i] & kQuerySlotIssued) {
                        uint64_t res = 0;
                        query_result_read(*B, res, 0, u2, *g.hooks);       // 0x8366ccc8
                        sum = res + sum;
                        o->passed_views_second = merge_bit(o->passed_views_second, res, bit);
                    }
                }
                j = j + 1;
            } while (j < model_query_count(model));                        // 0x8366cd04
        }
        B = query_block_from_handle(x.previous_block);                     // 0x8366cd10
        const uint32_t n = B->slot_total;
        if (n != 0) {
            const float f = (float)sum / (float)n;                         // ucvtf x27, ucvtf w8, fdiv
            x.readback_frame = frame;
            x.result_sum = x.result_sum + sum;
            x.result_ratio = f;
        }
    }
    // 0x8366cd44: the rotation
    const uint64_t old_block = q.query_block;
    const uint32_t old_count = q.query_slot_count;
    q.query_block = 0;
    x.previous_block = old_block;
    x.previous_slot_count = old_count;
    int32_t slots;
    if (!pair) {
        q.query_slot_count = 0;
        slots = (int32_t)((uint32_t)model_query_count(model) * (uint32_t)count);   // 0x8366cd64
    } else {
        q.query_slot_count = 0xffffffffu;                                  // 0x8366cfd8
        const int32_t n = model_query_count(model);
        q.query_slot_count = (uint32_t)n * (uint32_t)count;                // 0x8366cff8
        const int32_t n2 = model_query_count(model);
        slots = (int32_t)(((uint32_t)n2 + (uint32_t)n) * (uint32_t)count); // 0x8366d00c
    }
    q.query_block = slots >= 1 ? query_block_handle(query_block_alloc(*g.pool, slots, *g.alloc, *g.hooks))
                               : 0;                                        // 0x8366cd68..0x8366cd80
}

// ---- cull_visible_list_add 0x8366d170 ------------------------------------------------------------------------------

/// Without entries (the count-only pass) only the count advances; else the entry is filled from the instance and its
/// record for the view. (0x8366d170..0x8366d20c, then a prefetch)
void cull_visible_list_add(VisibleList& list, const Instance& inst, int32_t view, uint32_t mask, uint8_t lod) {
    if (list.entries) {                                                   // 0x8366d174
        VisibleEntry& e = list.entries[(int64_t)list.count];              // 0x8366d180
        e.visibility_mask = mask;
        e.lod = lod;
        e.unk_20 = inst.unk_80;
        e.unk_00 = inst.unk_10;
        const uint32_t h88 = inst.unk_88;
        e.slot = (uint16_t)((h88 >> 2 & 3) * (uint32_t)inst.unk_84 + (h88 & 3));   // 0x8366d1ac (madd)
        e.unk_08 = (inst.flags & InstanceFlag::kEntryFrom90) ? inst.unk_90 : 0;   // 0x8366d1c0
        e.query_block = inst.view_records[(int64_t)view].query_block;     // 0x8366d1d4
        e.query_slot_count = inst.view_records[(int64_t)view].query_slot_count;   // 0x8366d1e4
    }
    list.count = (int32_t)((int64_t)list.count + 1);                      // 0x8366d1fc
}

}  // namespace hr::port::cull
