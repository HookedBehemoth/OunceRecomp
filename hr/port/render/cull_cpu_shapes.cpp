// The cull_cpu_shapes unit, 0x8009b7b0..0x800acf98, in address order; the overview is in render/cull_cpu_shapes.h.
// The block writers, the cull_cpu_shapes function 0x8009bb80 by region (A, the view loop's index, E1, F, E2 with its
// submesh runs) with its inlined leaves, then the unit's out-of-line leaves at their address positions.
#include "port/render/cull_cpu_shapes.h"

#include <cmath>
#include <cstring>

#include "port/block/billboard.h"
#include "port/block/param_dirty.h"
#include "port/block/shape_world_block.h"
#include "port/a64.h"
#include "port/cull/camera_aabb.h"
#include "port/cull/cube_record.h"
#include "port/cull/model_views.h"
#include "port/cull/visible_list.h"
#include "port/model/lds_casters_b.h"

namespace hr::port::render {

using block::GfxBuffer;
using block::member_dirty_bit;
using block::ring_next;
namespace ShapeMember = block::ShapeMember;
using block::shape_slot;

namespace {

void put_f(uint8_t* blk, uint32_t off, float v) { std::memcpy(blk + off, &v, 4); }

uint8_t* gfx_buffer_map(const GfxBuffer& b);
void gfx_buffer_flush_cached(const GfxBuffer& b, uint64_t offset, const uint64_t& size);

/// The seed member (2) dirty in all three copies
constexpr uint64_t kSeedDirtyAllCopies = member_dirty_bit(ShapeMember::kSeed, 0) |
                                         member_dirty_bit(ShapeMember::kSeed, 1) |
                                         member_dirty_bit(ShapeMember::kSeed, 2);

}  // namespace

// ---- ubo_material_copy_write 0x8009b7b0..0x8009b89c ----------------------------------------------------------------

void ubo_material_copy_write(Material& mat, uint32_t copy) {
    if (!mat.block_size) return;                                      // ldr x8, [x0, #0x60]; cbz  0x8009b7c4
    block::ubo_param_dirty_spread(mat.dirty);                         // bl (mat + 0x10)        0x8009b7d8
    // 0x8009b7e0..0x8009b7f8: the copy is written when its dirty bit is set or the shading always writes
    const uint32_t bit = 1u << (copy & 31);                           // lsl w22, w8, w20
    if (!(bit & mat.dirty.copy_dirty) && mat.shading->always_write == 0) return;
    const int32_t c = (int32_t)copy;                                  // sxtw x21, w20
    const GfxBuffer& buf = mat.buffers[c];                            // smaddl x0, w20, #0x48, x8  0x8009b808
    uint8_t* dst = gfx_buffer_map(buf);                               // bl gfx_buffer_map      0x8009b80c
    mat.dirty.copy_dirty = (uint8_t)(mat.dirty.copy_dirty & ~bit);    // bic; strb [x19, #0x2d]  0x8009b820, 0x8009b828
    // 0x8009b814..0x8009b834: the copy's mask, the write, then the mask cleared (the word count re-read)
    const int32_t words = mat.dirty.words;                            // ldr w9, [x19, #0x24]
    uint32_t* mask = mat.dirty.copies + (int64_t)(int32_t)((uint32_t)words * (uint32_t)c);   // mul; add x2, x8, w9, sxtw #2
    block::ubo_param_dirty_write(mat, dst, mask);                     // bl                     0x8009b834
    const int32_t w = mat.dirty.words;                                // ldr w8, [x19, #0x24]   0x8009b838
    if (w >= 1)                                                       // cmp #1; b.lt
        std::memset(mat.dirty.copies + (int64_t)(int32_t)((uint32_t)w * (uint32_t)c), 0, (uint64_t)(uint32_t)w << 2);   // 0x8009b858
    gfx_buffer_flush_cached(buf, 0, mat.block_size);                  // bl                     0x8009b870
    // b f_80021a00 (0x8009b88c): ret
}

// ---- shape_world_write_billboard 0x8009b8a0..0x8009ba58 ------------------------------------------------------------

void shape_world_write_billboard(ShapeModel& model, uint32_t view, const Mat44& v, uint32_t copy) {
    if (model.billboard != block::kBillboardModel) return;                                 // 0x8009b8a8
    if (model.shape_count == 0) return;
    const Mat44* world = model.skeleton->world;                                            // 0x8009b8f8
    int32_t cached = -1;                                                                   // w28: the bone `a` is for
    Mat44 a;                                                                               // sp+0x40
    for (uint64_t s = 0; s < model.shape_count; s++) {
        block::ShapeItem& item = model.items[s];
        const block::ShapeRes* res = item.res;
        // 0x8009b984..0x8009b994: the unit writer's shapes are skipped
        if (res->block_word_30 != 0 && !(model.flags & block::ShapeModelFlag::kAllShapes)) continue;
        if (item.per_view == 0) continue;
        const uint32_t bone = res->bone;                                                   // w23
        const block::Skeleton& skel = *model.skeleton;                                     // [x22+0x20] re-read
        const block::Bone& b = skel.bones[bone];
        if ((b.flags & block::kBillboardModeMask) == 0) {                                  // ldrb +0x2e, tst #7
            shape_world_block_write(item, view, world[bone], copy);                        // 0x8009b9f8
            continue;
        }
        const uint32_t parent = b.parent;                                                  // w24
        if (parent == block::kNoParentBone) {                                              // 0x8009b9c4
            if (cached != (int32_t)bone) {
                block::shape_billboard_matrix(skel, a, v, (int32_t)bone, 1);               // 0x8009ba20
                cached = (int32_t)bone;
            }
            shape_world_block_write(item, view, a, copy);                                  // 0x8009ba2c
            continue;
        }
        if (cached != (int32_t)parent) {                                                   // 0x8009b9cc
            block::shape_billboard_matrix(skel, a, v, (int32_t)parent, 0);                 // 0x8009b9e8
            cached = (int32_t)parent;
        }
        // 0x8009b900..0x8009b950: M = A W[bone] (fmul, fmla, fmla; + A.c3 for column 3)
        const Mat44& w = world[bone];
        Mat44 m;
        for (int j = 0; j < 4; j++) {
            for (int l = 0; l < 4; l++) {
                float c = a.c[0][l] * w.c[j][0];
                c = std::fma(a.c[1][l], w.c[j][1], c);
                c = std::fma(a.c[2][l], w.c[j][2], c);
                if (j == 3) c = c + a.c[3][l];
                m.c[j][l] = c;
            }
        }
        shape_world_block_write(item, view, m, copy);                                      // 0x8009b95c
    }
}

// ---- shape_world_write_units 0x8009ba60..0x8009bb44 ----------------------------------------------------------------

void shape_world_write_units(ShapeModel& model, uint32_t copy) {
    if (model.shape_count == 0) return;
    const Mat44* world = model.skeleton->world;                                            // 0x8009ba9c
    for (uint64_t s = 0; s < model.shape_count; s++) {                                     // h[+0x1c] re-read
        block::ShapeItem& item = model.items[s];
        const block::ShapeRes* res = item.res;
        const bool gate = res->block_word_30 == 0 || (model.flags & block::ShapeModelFlag::kAllShapes);   // 0x8009bac8 / 0x8009bad0
        if (gate && item.per_view == 0)                                                    // 0x8009bad8
            shape_world_block_write(item, 0, world[res->bone], copy);                      // 0x8009bb10
        if ((block::ShapeItemFlag::kWeights & ~item.flags) == 0) shape_weights_write(&item, copy);   // bics 0x8009bae4
    }
}

// =====================================================================================================================
// cull_cpu_shapes 0x8009bb80..0x800a7f00, by region; then its leaves cull_occluder_rect_points 0x800a7f00,
// shape_sphere_merge 0x800a8000, cull_submesh_next_visible 0x800a8120, shape_sphere_world_update 0x800a8400 and
// shape_item_pass_word 0x800a8780. Addresses are those of work/re-scratch/p2/ccs.s (`re fn 0x8009bb80`).
// =====================================================================================================================

// ---- region A, the entry: 0x8009bb80..0x8009bd3c with 0x8009c1e8..0x8009c354, 0x8009c510..0x8009da08 --------------
// The model's event, the pass bits' rebuild, the cycle counter, the animation step, the shape spheres and the instance
// set update, then the stack view records and the dispatch index (the view loop's table entry).

namespace {

inline uint64_t lsl64(uint64_t v, uint32_t s) { return v << (s & 63); }
inline uint64_t lsr64(uint64_t v, uint32_t s) { return v >> (s & 63); }

// udiv w, msub: a - (a / b) · b; udiv by 0 gives 0 (so a)
inline uint32_t urem_a64(uint32_t a, uint32_t b) { return a - (b ? a / b : 0u) * b; }

/// The model's event (0x8009cb50..0x8009cba8): a kModel record to the event sink when it has listeners.
void report_model_event(Model& model, EntryFrame& fr) {
    const uint32_t has = event_sink_has_listeners(model.event_sink->has_listeners, &model);   // 0x8009cb64
    if (!(has & 1)) return;
    EventRecord& r = fr.event;
    r.kind = EventKind::kModel;
    r.model = &model;
    r.instance = nullptr;
    r.unk_18 = 0;
    r.unk_28 = r.unk_30 = r.unk_38 = r.unk_40 = 0;
    r.unk_20 = -1;
    event_sink_invoke(model.event_sink->invoke, &model, &r);                                   // 0x8009cb9c
}

/// One animation item list of the inlined vfunc +0x2a0 (0x8009d838..0x8009d8a0, 0x8009c54c..0x8009c5b4,
/// 0x8009c5ec..0x8009c658). For the controller's own model each item's parameter steps first; every item is applied.
void anim_list_step(Model& model, AnimController& a, AnimItem* const* list, uint32_t n, float step) {
    for (uint32_t i = 0; i < n; i++) {
        AnimItem* t = list[i];
        if (&model == a.owner) {
            t->param->step = step;                                          // str s8, [x8, #0xc]
            AnimParam* p = t->param;
            const float s0 = p->value + p->step;                            // fadd s0, s0, s3
            p->value = anim_param_function_call(p->function, s0, p->unk_04, p->unk_08, p->function_arg);
            anim_item_owner_step(t->vtable->owner_step, t);
        }
        anim_item_apply(t->vtable->apply, t, &model);                       // x1 = model + 0xd8
    }
}

/// The inlined default vfunc +0x2a0 (g_84ca3148), 0x8009bc4c and 0x8009c510..0x8009c65c: the controller's three item
/// lists, each unless its skip bit is set; list 0 marks the model stepped, list 1 sets the cycle's step bits.
void anim_step_default(Model& model, CullContext& ctx) {
    AnimController* a = model.anim;
    if (!a) return;
    if (!(a->flags >> AnimFlag::kEnabledBit & 1)) return;
    const float step = ctx.time_step * a->rate;                             // fmul s8, s0, s1
    if (!(a->flags >> AnimFlag::kSkipList0Bit & 1) && a->list0_count >= 1) {   // 0x8009c528..0x8009c534
        anim_list_step(model, *a, a->list0, (uint32_t)a->list0_count, step);
        model.state = (uint16_t)(model.state | ModelState::kAnimStepped);   // 0x8009d8a4
    }
    if (a->list1_count >= 1 && !(a->flags >> AnimFlag::kSkipList1Bit & 1)) {   // 0x8009c538..0x8009c548
        anim_list_step(model, *a, a->list1, (uint32_t)a->list1_count, step);
        const uint32_t h = model.cycle;                                     // 0x8009c5b8
        const uint32_t kept = h & ~ModelCycle::kStepBits;
        const uint32_t n = h >> ModelCycle::kLengthShift & ModelCycle::kLengthMask;
        const uint32_t low = ~(0xffffffffu << n);
        model.cycle = (uint16_t)(kept | low << ModelCycle::kStepBitsShift);
    }
    if (a->list2_count >= 1 && !(a->flags >> AnimFlag::kSkipList2Bit & 1)) {   // 0x8009c5d8..0x8009c5e8
        anim_list_step(model, *a, a->list2, (uint32_t)a->list2_count, step);
    }
}

/// The model offset added to 4 lanes (0x8009c274..0x8009c288 and the like): lane 3 + 0
void add_model_offset(const Model& model, float v[4]) {
    const float o[4] = {model.offset[0], model.offset[1], model.offset[2], 0.0f};
    for (int i = 0; i < 4; i++) v[i] = v[i] + o[i];                         // fadd v0, v1, v0
}

/// The model offset on LOD k's world boxes (0x8009d8b8..0x8009d920, 0x8009d5c8..0x8009d630); box advances across k
void offset_lod_boxes(const Model& model, const ShapeWorldEntry& e, uint32_t k, WorldBox*& box) {
    const uint32_t n = e.resource->lods[k].box_count;
    if (n == 0) return;
    uint32_t j = 0;
    do {
        j++;
        add_model_offset(model, box->min);
        add_model_offset(model, box->max);
        box++;
    } while (j < e.resource->lods[k].box_count);                            // re-read each pass
}

/// One shape's world sphere and boxes, the part after the def lookup (0x8009c250..0x8009c2cc for the list's shapes,
/// with first; 0x8009d528..0x8009d640 for the linked shapes, never first): the sphere through the matrices into the
/// model's accumulator (copied for the first shape, merged after), then each LOD's world boxes when the def asks.
void update_shape_world(Model& model, uint32_t idx, const ShapeDef* def, bool first) {
    ShapeWorldEntry& e = model.shape_entries[idx];                          // umaddl x23, w28, w25, x9
    const MatrixBuffer& mb = *model.matrices;
    shape_sphere_world_update(e, mb);                                       // 0x8009c264 / 0x8009d548
    ShapeSphere* rec = e.world_sphere;
    if (model.placement_flags >> PlacementFlag::kAddOffsetBit & 1) add_model_offset(model, rec->center);   // 0x8009c26c
    ShapeSphere& acc = *model.sphere_accumulator;
    if (first) {
        // 0x8009c2e8..0x8009c304: the 32 bytes copied
        ShapeSphere t;
        std::memcpy(&t, rec, sizeof t);
        std::memcpy(&acc, &t, sizeof t);
    } else {
        shape_sphere_merge(acc, acc, *rec);                                 // 0x800a8000(acc, acc, rec)
    }
    WorldBox* boxes = e.world_boxes;                                        // 0x8009c2a0
    if (boxes && (def->flags & ShapeItemFlag::kWorldBoxes) != 0) {          // ccmp; b.ne 0x8009cab0
        const uint32_t n = e.resource->lod_count;
        if (n != 0) {
            WorldBox* box = boxes;
            uint32_t k = 0;
            do {
                submesh_boxes_world_update(e, mb, (int32_t)k);              // 0x8009cad0 / 0x8009d5bc
                if (model.placement_flags >> PlacementFlag::kAddOffsetBit & 1) offset_lod_boxes(model, e, k, box);
                k++;
            } while (k != n);
        }
    }
}

/// The shape spheres, 0x8009c1e8..0x8009c330 (state as read at 0x8009bc54 / 0x8009c678): the model's vfunc +0x2e8,
/// inlined when it is model_shape_spheres_update. Each shape of the shape list and the shapes linked from its
/// resource are updated and merged; the accumulator becomes the model sphere.
void update_shape_spheres(Model& model, uint32_t state, const EntryGlobals& g) {
    if (model.vtable->shape_spheres_update != g.default_shape_spheres_update) {   // 0x8009c1fc
        model_shape_spheres_update_call(model.vtable->shape_spheres_update, &model);
        return;
    }
    model.state = (uint16_t)(state & ~ModelState::kSpheresDirty);           // 0x8009c200
    if (model.shape_count == 0) return;
    bool first = true;                                                      // w26
    uint64_t i = 0;                                                         // x21
    do {
        const uint32_t entry = model.shape_list[i];                         // ldrh w1, [x8, x21, lsl #1]
        const ShapeDef* d0;
        if (model.vtable->shape_def_get == g.default_shape_def_get) d0 = model.shape_defs[entry];
        else d0 = model_shape_def_get_call(model.vtable->shape_def_get, &model, entry);   // 0x8009d65c
        const uint32_t idx = d0->entry_index;                               // w28
        const ShapeDef* def = model.shape_defs[idx];                        // x24
        update_shape_world(model, idx, def, first);
        // 0x8009c2b8: the shapes linked from the entry's resource
        for (const ShapeLink* l = model.shape_entries[idx].resource->links->first; l; l = l->next) {
            const uint32_t li = l->target->shape_index;
            update_shape_world(model, li, model.shape_defs[li], false);
        }
        i++;
        first = false;
    } while (i < model.shape_count);                                        // b.lo (re-read)
    // 0x8009c30c..0x8009c328: the model sphere = (acc.x, acc.y, acc.z, acc.radius)
    const ShapeSphere& acc = *model.sphere_accumulator;
    float* s = model.sphere;
    s[0] = acc.center[0];
    s[1] = acc.center[1];
    s[2] = acc.center[2];
    model.sphere[3] = acc.radius;
}

/// One instance's slot copy (SetInstanceFlag::kSlotCopy), 0x8009c7cc..0x8009c848 and 0x8009cc34..0x8009d508.
///
/// The instance's ring slot advances; with kMemberWritesBit members 0, 5 and 7 are written first. Then, walking back
/// over the earlier slots, every member dirty in the current slot but not in that earlier one is copied from it into
/// the current element (members 0..9 by the layout's offsets, 10..17 16 bytes each), its current dirty bit cleared,
/// and the element's mapped range flushed when the pool is CPU cached; the walk ends when no current bit is left.
void instance_slot_copy(SetInstance& I, uint32_t flags, const EntryGlobals& g) {
    InstanceBufferView v;                                                   // sp+0x8c0
    const uint32_t state = I.slot_state;
    v.slot_state = &I.slot_state;
    v.buffer = I.buffer;
    const uint32_t N = state >> InstanceSlot::kCountShift & InstanceSlot::kCountMask;   // w13
    v.first_element = (uint64_t)N * (uint64_t)I.buffer_index;               // umull x14, w13, w8
    v.dirty_mask = &I.dirty_mask;
    uint32_t w10 = (state & (0xffffu & ~InstanceSlot::kCurrentMask)) |
                   urem_a64((state & InstanceSlot::kCurrentMask) + 1, N);
    I.slot_state = (uint16_t)w10;                                           // 0x8009c810
    if (flags >> SetInstanceFlag::kMemberWritesBit & 1) {                   // 0x8009d680..0x8009d70c
        instance_member0_write(&v, 0, g.member0_writer_arg);
        instance_member_write(&v, 5, g.member_writer_arg, *v.slot_state & InstanceSlot::kCurrentMask);
        instance_member_write(&v, 7, g.member_writer_arg, *v.slot_state & InstanceSlot::kCurrentMask);
        w10 = *v.slot_state;
    }
    // 0x8009c818
    const uint32_t cur = w10 & InstanceSlot::kCurrentMask;                  // w12
    uint64_t mask = *v.dirty_mask;                                          // x8
    const uint32_t n = w10 >> InstanceSlot::kCountShift & InstanceSlot::kCountMask;   // w11
    const uint32_t s = cur * 2 | (w10 & InstanceSlot::kCurrentMask) << 4;   // w24 (lsl #1; bfi #4, #2): 18 · cur
    const uint64_t x20 = lsl64(kInstanceSlotDirtyMask, s);
    if ((x20 & mask) == 0 || n < 2) return;                                 // ccmp w11, #2; b.hs
    uint32_t k = 1;                                                         // [sp+0xb8]
    uint32_t j = cur - 1;                                                   // [sp+0x130]
    const InstanceMemberLayout& L = *g.member_layout;
    for (;;) {
        // 0x8009cd1c
        const uint32_t wrap = k > cur ? n : 0;                              // csel w9, w11, wzr, hi
        const uint32_t prev = wrap + j;
        const uint32_t s2 = prev * kInstanceMemberCount;                    // add w10, w10, w10, lsl #3; lsl #1
        const uint32_t fresh = (uint32_t)lsr64(mask, s) & ~(uint32_t)lsr64(mask, s2);   // bic w10, w11, w10
        if (fresh & kInstanceSlotDirtyMask) {
            // 0x8009cd50: the source (the previous slot) and the destination (the current one)
            // (cpu_map and element_size are read before the two vfunc +0x28 calls, 0x8009cd68 / 0x8009cd70)
            InstanceBuffer* B = v.buffer;
            const uint32_t isrc = j + wrap + (uint32_t)v.first_element;     // w27
            uint8_t* base = B->cpu_map;                                     // [sp+0x140]
            uint32_t a = B->element_size;                                   // [sp+0x138]
            a = a + instance_buffer_alignment(B->vtable->alignment, B) - 1;
            a &= (uint32_t)-(int32_t)instance_buffer_alignment(B->vtable->alignment, B);
            uint8_t* src = (uint8_t*)((uintptr_t)base + (uint64_t)a * (uint64_t)(int64_t)(int32_t)isrc);   // madd
            B = v.buffer;
            const uint32_t idst = (uint32_t)v.first_element + cur;          // [sp+0xb0]
            base = B->cpu_map;                                              // 0x8009cdd0
            a = B->element_size;                                            // [sp+0x128]
            a = a + instance_buffer_alignment(B->vtable->alignment, B) - 1;
            a &= (uint32_t)-(int32_t)instance_buffer_alignment(B->vtable->alignment, B);
            uint8_t* dst = (uint8_t*)((uintptr_t)base + (uint64_t)a * (uint64_t)(int64_t)(int32_t)idst);
            uint64_t* mp = v.dirty_mask;
            mask = *mp;
            // members 0..9 (0x8009ce4c..0x8009cf34): copied when the bit is clear in the previous slot and set in
            // the current one; the current slot's bit then cleared
            struct Member {
                int32_t offset;
                uint32_t size;
            };
            const Member mem[kInstanceScalarMembers] = {
                {L.member_offset[0], 0x30}, {L.member_offset[1], 4}, {L.member_offset[2], 4},
                {L.member_offset[3], 4},    {L.member_offset[4], 4}, {L.member_offset[5], 12},
                {L.member_offset[6], 4},    {L.member_offset[7], 12}, {L.member_offset[8], 4},
                {L.member_offset[9], 4}};
            for (uint32_t b = 0; b < kInstanceScalarMembers; b++) {
                if (lsr64(mask, s2) >> b & 1) continue;                     // tbnz w9, #b
                const uint64_t bit = lsl64(1ull << b, s);
                if (!(mask & bit)) continue;
                const int64_t o = mem[b].offset;
                if (b == 0) {
                    std::memmove(dst + o, src + o, 0x30);                   // libc_memmove 0x83c623f0
                } else if (mem[b].size == 12) {
                    uint64_t lo;                                            // ldr x10, [src]; ldr w8, [src+8]
                    uint32_t hi;
                    std::memcpy(&lo, src + o, 8);
                    std::memcpy(&hi, src + o + 8, 4);
                    std::memcpy(dst + o + 8, &hi, 4);
                    std::memcpy(dst + o, &lo, 8);
                } else {
                    uint32_t w;
                    std::memcpy(&w, src + o, 4);
                    std::memcpy(dst + o, &w, 4);
                }
                *mp = *mp & ~bit;
                mask = *mp;
            }
            // members 10..17 (0x8009cf38..0x8009d228): 16 bytes at vec_member_offset + 0x10·(m - 10)
            for (uint32_t b = kInstanceScalarMembers; b < kInstanceMemberCount; b++) {
                const uint64_t bit = lsl64(1ull << b, s);
                if (!(mask & bit)) continue;
                if (mask & lsl64(1ull << b, s2)) continue;
                const int64_t o = (int64_t)(int32_t)(L.vec_member_offset +
                                                     (int32_t)(0x10 * (b - kInstanceScalarMembers)));   // sxtw
                uint64_t q[2];
                std::memcpy(q, src + o, 16);                                // ldp x10, x8
                std::memcpy(dst + o, q, 16);                                // stp x10, x8
                *mp = *mp & ~bit;
                if (b != kInstanceMemberCount - 1) mask = *mp;
            }
            // 0x8009d22c: the flush of the current slot's element
            B = v.buffer;
            const uint32_t h48 = B->unk_48;
            const uint32_t b4a = B->unk_4a;
            const uint32_t size = B->element_size;
            const uint32_t a1 = instance_buffer_alignment(B->vtable->alignment, B);
            const uint32_t a2 = instance_buffer_alignment(B->vtable->alignment, B);
            const uint64_t pool = B->pool;
            if (pool) {
                const uint64_t sz = B->element_size;                        // [sp+0x58]
                const uint64_t pool_base = B->pool_offset;
                const uint32_t pool_flags = nvn_memory_pool_get_flags(g.nvn_pool_get_flags, pool);
                if (pool_flags >> NvnPoolFlag::kCpuCachedBit & 1) {         // 0x8009d364
                    const uint32_t idx = (b4a >> 4) * h48 + idst;           // madd w8, w8, w10, w9
                    const uint32_t stride = (size + a1 - 1) & (uint32_t)-(int32_t)a2;
                    const uint64_t addr = (uint64_t)stride * (uint64_t)(int64_t)(int32_t)idx + pool_base;
                    const uint64_t x1 = addr & ~0x3full;
                    const uint64_t x8 = (sz + addr + 0x3f) & ~0x3full;
                    nvn_memory_pool_flush_mapped_range(g.nvn_pool_flush, pool, x1, x8 - x1);
                }
            }
            // 0x8009d2a0
            mask = *v.dirty_mask;
            if ((mask & x20) == 0) return;
        }
        // 0x8009d2d8
        k++;
        j--;
        if (n == k) return;
    }
}

/// The instance set update, 0x8009c334..0x8009ca54 (and the out-of-line blocks).
///
/// A set marked done only copies its live end. Otherwise the set's model may scale the rows first (and mark every
/// instance for a rebuild); the cast model's placement flag picks the world matrix mode. Each live instance reports
/// its event, gets its world matrix rebuilt (model_world_matrix_set_full) or its dirty members copied into the current
/// slot, and grows the set's AABB; the AABB's sphere follows. A pending set with nothing reported and nothing rebuilt
/// becomes done.
void update_instance_set(Model& model, InstanceSet& X, EntryGlobals& g, EntryFrame& fr) {
    const EntryGlobals& gc = g;
    uint32_t set_flags = X.flags;                                           // w20
    if (set_flags >> InstanceSetFlag::kDoneBit & 1) {                       // 0x8009c33c
        X.live_end = X.live_end_next;
        model.state = (uint16_t)(model.state & ~ModelState::kAnimStepped);
        return;
    }
    // 0x8009c684: the event record for the instances
    Model* M = X.model;
    EventRecord& r = fr.event;
    r.unk_18 = 0;
    r.unk_28 = r.unk_30 = r.unk_38 = r.unk_40 = 0;
    r.kind = EventKind::kInstance;
    r.unk_20 = -1;
    r.model = M;
    r.instance = nullptr;
    if (M->state & ModelState::kScaleRows) {                                // 0x8009cba8: the rows scaled
        float sc[3] = {};
        model_instance_set_scale_call(M->vtable->instance_set_scale, M, &X.rows[0], sc, 0);
        const float s0 = sc[0], s1 = sc[1];
        const float r40 = s0 * X.rows[0], r44 = s1 * X.rows[1];
        const float r50 = s0 * X.rows[4], r60 = s0 * X.rows[8];
        const float r54 = s1 * X.rows[5], r64 = s1 * X.rows[9];
        set_flags = X.flags | InstanceSetFlag::kRebuildAll;
        M = X.model;
        X.flags = (uint8_t)set_flags;
        X.rows[0] = r40, X.rows[1] = r44;
        const float s2 = sc[2];
        X.rows[8] = r60, X.rows[9] = r64;
        X.rows[4] = r50, X.rows[5] = r54;
        X.rows[2] = s2 * X.rows[2];
        X.rows[6] = s2 * X.rows[6];
        X.rows[10] = s2 * X.rows[10];
    }
    // 0x8009c6b4: the guard, the cast, the cast model's world matrix mode
    if (!(g.cast_type_guard & 1)) {                                         // 0x8009d710
        if (cxa_guard_acquire(&g.cast_type_guard)) {
            g.cast_type = g.cast_type_base + 0x10;
            cxa_guard_release(&g.cast_type_guard);
        }
    }
    uint32_t mode = set_flags & InstanceSetFlag::kRebuildAll;               // w15
    const Model* cast;
    if (M->vtable->cast == gc.default_cast) {
        if (!(g.cast_type_guard & 1)) {                                     // 0x8009d778
            if (cxa_guard_acquire(&g.cast_type_guard)) {
                g.cast_type = g.cast_type_base + 0x10;
                cxa_guard_release(&g.cast_type_guard);
            }
        }
        cast = M;
    } else {
        cast = model_cast_call(M->vtable->cast, M, gc.cast_type_address);   // 0x8009d75c
    }
    // 0x8009c6e8: PlacementFlag::kWorldMatrixMode (bit 7) into mode bit 3
    if (cast) mode = (cast->placement_flags >> 4 & (PlacementFlag::kWorldMatrixMode >> 4)) | mode;
    // 0x8009c6f8: the set model's event sink has listeners
    M = X.model;
    uint32_t listeners;                                                     // w16
    if (M->event_sink->has_listeners == gc.default_has_listeners) listeners = 1;
    else listeners = event_sink_has_listeners(M->event_sink->has_listeners, M);   // 0x8009d7c0
    // 0x8009c718
    const uint32_t count = X.instance_count;                                // x25
    X.live_end_next = 0;
    X.live_count = 0;                                                       // stur wzr, [x21, #0x26]
    X.box_min[0] = f32_from_bits(0x7f7fffffu), X.box_min[1] = f32_from_bits(0x7f7fffffu);
    X.box_min[2] = f32_from_bits(0x7f7fffffu), X.box_max[0] = f32_from_bits(0xff7fffffu);
    X.box_max[1] = f32_from_bits(0xff7fffffu), X.box_max[2] = f32_from_bits(0xff7fffffu);
    uint32_t none_ev, none_set;                                             // w9, w10
    if (count == 0) {                                                       // 0x8009d508
        none_ev = 1, none_set = 1;
        X.live_end = 0;
        X.sphere[2] = 0, X.sphere[3] = 0, X.sphere[0] = 0, X.sphere[1] = 0;   // 0x8009d518
    } else {
        // 0x8009c748
        float s1 = f32_from_bits(0x7f7fffffu), s5 = f32_from_bits(0xff7fffffu);
        float s2 = s1, s0 = s1, s4 = s5, s3 = s5;                           // min x s0, y s2, z s1; max x s3, y s4, z s5
        uint32_t w8 = 0;
        uint64_t k = 0;                                                     // x26
        uint32_t ev = 0, set = 0;                                           // w17, w27
        do {
            SetInstance& I = *X.instances[k];
            k++;                                                            // (prfm: no effect)
            uint32_t iflags = I.flags;
            if (!(iflags >> SetInstanceFlag::kLiveBit & 1)) continue;       // 0x8009c7a8
            if ((iflags & SetInstanceFlag::kEvent) != 0 && (listeners & 1)) {   // 0x8009c924: the instance's event
                r.instance = &I;
                Model* m = X.model;
                const uint64_t fn = m->event_sink->invoke;
                if (fn != gc.default_event_invoke) {
                    event_sink_invoke(fn, m, &r);                           // 0x8009d7dc
                } else if (m->listener_object != 0) {
                    uint64_t f = m->listener_function;
                    const uint64_t adj = m->listener_adjust;
                    const uint64_t virt = adj & 1;
                    if ((virt | f) != 0) {
                        const uint64_t obj = m->listener_object + (uint64_t)((int64_t)adj >> 1);   // add x0, x10, x11, asr #1
                        if (virt) f = member_function_virtual_target(obj, f);   // 0x8009d820
                        if (f == gc.default_listener_function) event_listener_default(obj, &r);
                        else member_function_call(f, obj, &r);              // 0x8009d82c
                    }
                }
                iflags = I.flags;                                           // 0x8009c9ac
                ev++;
            }
            // 0x8009c7bc
            const uint32_t rebuild = (iflags >> SetInstanceFlag::kWorldDirtyBit & 1) ? 1u : (mode & 1);
            if (rebuild) {
                // 0x8009caf0
                Model* m = X.model;
                float* sp = m->sphere;
                model_world_matrix_set_full(&I, sp, &m->instance_set->rows[0], mode >> 3, sp[3]);
            } else if (iflags >> SetInstanceFlag::kSlotCopyBit & 1) {
                instance_slot_copy(I, iflags, gc);
                I.flags = (uint16_t)(I.flags & ~SetInstanceFlag::kSlotCopy);   // 0x8009c840
            }
            // 0x8009c84c: the AABB
            const float* c = I.world_sphere;
            const float cx = c[0], cy = c[1], cz = c[2], cr = c[3];
            s0 = X.box_min[0];
            s1 = cx - cr;
            if (s0 > s1) s0 = s1, X.box_min[0] = s1;
            s2 = X.box_min[1];
            s1 = cy - cr;
            if (s2 > s1) s2 = s1, X.box_min[1] = s1;
            s1 = X.box_min[2];
            float s7 = cz - cr;
            if (s1 > s7) s1 = s7, X.box_min[2] = s7;
            s7 = cr + cx;
            s3 = X.box_max[0];
            if (s3 < s7) s3 = s7, X.box_max[0] = s7;
            s7 = cr + cy;
            s4 = X.box_max[1];
            if (s4 < s7) s4 = s7, X.box_max[1] = s7;
            const float s6 = cr + cz;
            s5 = X.box_max[2];
            if (s5 < s6) s5 = s6, X.box_max[2] = s6;
            // 0x8009c8b8
            set += rebuild;
            X.live_end_next = (uint16_t)k;
            X.live_count = (uint16_t)(X.live_count + 1);
            w8 = (uint32_t)k;
        } while (k != count);
        // 0x8009c9b8
        X.live_end = (uint16_t)w8;
        none_ev = ev == 0;
        none_set = set == 0;
        if (s0 > s3 || s2 > s4 || s1 > s5) {                                // b.gt 0x8009d7d4 / 0x8009d518
            X.sphere[2] = 0, X.sphere[3] = 0, X.sphere[0] = 0, X.sphere[1] = 0;
        } else {
            const float s16 = s4 + s2, dy = s4 - s2;
            const float s6 = s3 + s0, dx = s3 - s0;
            const float s17 = s5 + s1, dz = s5 - s1;
            const float dy2 = dy * dy;
            X.sphere[0] = s6 * 0.5f;
            X.sphere[1] = s16 * 0.5f;
            float q = std::fma(dx, dx, dy2);                                // fmadd s0, s0, s0, s2
            q = std::fma(dz, dz, q);                                        // fmadd s0, s1, s1, s0
            X.sphere[2] = s17 * 0.5f;
            X.sphere[3] = std::sqrt(q) * 0.5f;
        }
    }
    // 0x8009ca30
    const uint32_t b = X.flags;
    const uint32_t kept = b & (uint8_t)~(InstanceSetFlag::kRebuildAll | InstanceSetFlag::kUnk3);
    const uint32_t pending = none_ev & (b & (1u << InstanceSetFlag::kPendingBit)) >> InstanceSetFlag::kPendingBit;
    X.flags = (uint8_t)((pending & none_set) ? (kept | InstanceSetFlag::kDone) : kept);
    // 0x8009c344
    model.state = (uint16_t)(model.state & ~ModelState::kAnimStepped);
}

}  // namespace

void cull_cpu_shapes_view_records_init(uint8_t (&rec)[11][0xa8]) {
    const uint32_t one = 0x3f800000u;
    for (int i = 0; i < 11; i++) {
        for (int k = 0; k < 3; k++) {
            uint8_t* p = rec[i] + 0x38 * k;
            std::memset(p + 0x00, 0, 0x18);          // q +0x00, +0x08, +0x10
            p[0x1b] = 4;                             // strb w10
            p[0x2c] = 0;
            std::memset(p + 0x30, 0, 4);
            std::memset(p + 0x17, 0, 4);             // stur wzr, [.., #0x17]
            std::memset(p + 0x1c, 0, 8);
            std::memset(p + 0x24, 0, 4);             // x11 = 0x3f80000000000000: f+0x24 = 0, f+0x28 = 1
            std::memcpy(p + 0x28, &one, 4);
        }
    }
}

uint32_t cull_cpu_shapes_prepare(Model& model, uint32_t flags, const FirstView* views, uint32_t view_count,
                                 CullContext& ctx, uint32_t arena_slot, EntryGlobals& g, EntryFrame& fr) {
    // 0x8009bbb4
    model.frame_flags = (uint8_t)(model.frame_flags & ~ModelFrameFlag::kUnk0);
    fr.arena_slot = arena_slot;
    fr.context = &ctx;
    fr.view_count = view_count;
    if (model.state & ModelState::kEvent) report_model_event(model, fr);    // 0x8009cb50
    // 0x8009bbdc: the pass bits
    ShapePassBits* R = model.pass_bits;
    R->queues_used = 0;
    if (R->flags & ShapePassFlag::kRebuild) {                               // 0x8009ca58
        model_shape_pass_bits_build(R, &model);
        R->flags = (uint8_t)(R->flags & ~ShapePassFlag::kRebuild);
        if (R->view_cache_count != 0) {
            uint64_t off = kViewCacheFlagsOffset, i = 0;
            do {
                i++;
                R->view_caches[off] = (uint8_t)(R->view_caches[off] | ViewCacheFlag::kRebuild);
                off += kViewCacheSize;
            } while (i < R->view_cache_count);
        }
    }
    // 0x8009bbec
    const uint32_t view_mask = model.view_mask & ctx.view_mask;
    const uint32_t F = flags & model.cull_flags;
    fr.view_mask = view_mask;
    fr.flags = F;
    if (F >> CullFlag::kCycleStepBit & 1) {                                 // 0x8009bc08
        const uint32_t h = model.cycle;
        const uint32_t phase = urem_a64((h & ModelCycle::kPhaseMask) + 1,
                                        h >> ModelCycle::kLengthShift & ModelCycle::kLengthMask);
        model.cycle = (uint16_t)((h & (0xffffu & ~ModelCycle::kPhaseMask)) | phase);
    }
    // 0x8009bc2c: vfunc +0x2a0
    fr.views = views;
    uint32_t state;
    if (model.vtable->anim_step == g.default_anim_step) {
        anim_step_default(model, ctx);
        state = model.state;                                                // 0x8009bc54
    } else {
        model_anim_step_call(model.vtable->anim_step, &model, &ctx, F, view_mask, views, view_count);   // 0x8009c674
        state = model.state;                                                // 0x8009c678
    }
    // 0x8009bc58: the shape spheres
    if ((state >> ModelState::kSpheresDirtyBit & 1) && model.sphere == model.sphere_storage)
        update_shape_spheres(model, state, g);
    // 0x8009bc6c: the instance set
    if (InstanceSet* X = model.instance_set) update_instance_set(model, *X, g, fr);
    // 0x8009bc74
    ModelViewFlags* y = model.view_flags;
    fr.view_flags = y;
    if (y) y->views = 0;                                                    // 0x8009d654
    // 0x8009bc84
    cull_cpu_shapes_view_records_init(fr.view_records);
    // 0x8009bd3c: the dispatch flags and index
    const uint32_t w6 = F;
    fr.dispatch_flags[1] = (uint8_t)(w6 >> CullFlag::kViewTestsBit & 1);
    const bool no_cascade = (CullFlag::kViewTestsNoCascade & ~w6) == 0 && model.instance_set == nullptr;   // bics; ccmp
    fr.dispatch_flags[0] = no_cascade;
    uint32_t w8 = 0;                                                        // the record loop's x8, 0 at its end
    if ((w6 >> CullFlag::kViewTestsBit & 1) &&
        (model.pass_bits->view_flags >> ShapePassViewFlag::kFirstViewSelectBit & 1))
        w8 = views->flags & (1u << cull::ViewFlag::kCascadeIndexBit);       // 0x8009bd70
    fr.dispatch_flags[2] = (uint8_t)w8;
    fr.view_tests = w6 & CullFlag::kViewTests;
    fr.dispatch_flags[3] = (uint8_t)(w6 & CullFlag::kNearFlag);
    fr.dispatch_flags[4] = (uint8_t)(w6 >> CullFlag::kQueryAllocBit & 1);
    fr.dispatch_flags[5] = (uint8_t)(w6 >> CullFlag::kQueryRotateBit & 1);
    uint32_t idx = no_cascade ? 0x20u : 0u;                                 // csel w9, w9, wzr, ne
    idx = (idx & ~0x10u) | ((w6 & CullFlag::kViewTests) >> 3) << 4;        // bfi w9, w10, #4, #1
    uint32_t w = (w8 != 0 ? 8u : 0u) | idx;                                 // csel; orr
    w = (w & ~4u) | (w6 & 1) << 2;                                          // bfi w8, w6, #2, #1
    w = (w & ~2u) | ((w6 >> 1) & 1) << 1;                                   // bfi w8, w11, #1, #1
    w = (w & ~1u) | (w6 >> 2 & 1);                                          // bfxil w8, w6, #2, #1
    return w;                                                               // ubfiz x8, x8, #4, #32: the table offset
}

// ---- the view loop's index: 0x8009bd3c..0x8009bdd4 -------------------------------------------------------------------
// The six index bits of the view loop's table entry (cull/model_views.h runs the entries); the same bits region A
// stores as EntryFrame::dispatch_flags.

uint32_t cull_cpu_shapes_views_index(uint32_t F, const cull::ViewsModel& model, const cull::CullView* views) {
    uint32_t i = ((F & CullFlag::kViewTestsNoCascade) == CullFlag::kViewTestsNoCascade && model.instance_set == nullptr)
                     ? 0x20 : 0;                                        // bit 5
    i |= (F >> CullFlag::kViewTestsBit & 1) << 4;                       // bit 4
    if ((F >> CullFlag::kViewTestsBit & 1) && (model.params->cull_bits >> cull::ViewCullBit::kCascadesBit & 1) &&
        (views->flags >> cull::ViewFlag::kCascadeIndexBit & 1))
        i |= 8;                                                         // bit 3
    i |= (F & CullFlag::kNearFlag) << 2;                                // bit 2
    i |= (F >> CullFlag::kQueryAllocBit & 1) << 1;                      // bit 1
    i |= F >> CullFlag::kQueryRotateBit & 1;                            // bit 0
    return i;
}

// ---- region E1, the env cube faces: 0x8009f9f8..0x8009fdf8 with 0x800a1e9c..0x800a2008, 0x800a2754..0x800a2768,
// 0x800a2c84..0x800a2c90, 0x800a34cc..0x800a34e0, 0x800a37b0..0x800a382c, 0x800a38dc..0x800a3950,
// 0x800a398c..0x800a3ad0 -------------------------------------------------------------------------------------------
// After the views: the model's cull against the env cube capture's face cameras (model_cube_cull 0x8366c1d0 inlined,
// devirtualized). It joins 0x8009fa10 (region F) with w22 the result.

CubeFacesResult cull_cpu_shapes_cube_faces(cull::CubeModel& model, uint32_t views_result,
                                           const CubeCaptureContext& ctx, uint32_t view_tests,
                                           const cull::CubeGlobals& g) {
    using namespace cull;
    CubeFacesResult res;
    model.view_result = views_result;                                   // 0x8009f9fc
    if (!(model.params->flags >> 5 & 1)) return res;                    // 0x8009fa08 -> 0x8009fa0c (w22 = 0)
    if (ctx.face_set == nullptr) return res;                            // 0x8009fb40
    if (ctx.state->capturing != 1) return res;                          // 0x8009fb50
    CubeFaceSet& set = *ctx.face_set;                                   // x20 = x21 + 0xf18
    if (model.vtable->cube_cull != kModelCubeCullDefault) {             // 0x8009fb6c -> 0x800a38dc
        res.result = call_model_cube_cull(model, set, view_tests != 0);
        return res;                                                     // 0x800a34dc -> 0x8009fa10
    }

    // the inline model_cube_cull
    int32_t n = set.face_count;                                         // w11
    if (n == 0) return res;                                             // 0x8009fb78
    uint32_t mask;                                                      // w18
    if (view_tests == 0) {                                              // 0x8009fb80 -> 0x800a2c84: every face
        mask = ~(0xffffffffu << ((uint32_t)n & 31));
    } else if (model.instance_set == nullptr) {                         // 0x8009fb8c: the model sphere per face
        uint32_t gate;                                                  // w0
        const uint64_t gate_fn = model.query_vtable->gate;
        if (gate_fn == g.gate_returns_one) {
            gate = 1;                                                   // 0x8009fba8
        } else if (gate_fn == kQueryGateOff) {
            gate = 0;                                                   // 0x800a2764
        } else {
            gate = query_object_gate(model.query_object);               // 0x800a3ac8
            n = set.face_count;
        }
        if (n < 1) return res;                                          // 0x8009fbb4
        const uint32_t adjust = gate & (model.query_flags >> ModelQueryFlag::kMoveSphereBit & 1);   // w25
        mask = 0;
        int64_t k = 0;                                                  // x24
        do {
            const float* sp = model.sphere;                             // x28 (0x8009fbd4)
            float copy[4] = {0, 0, 0, 0};                               // stp xzr, xzr, [x29, #-0xc0]
            if (adjust != 0) {                                          // 0x800a38fc..0x800a3950
                std::memcpy(copy, sp, 16);
                CubeQuery q;                                            // sp+0x8c0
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
            if (cube_sphere_in(*set.face_cameras[k], sp)) mask |= 1u << ((uint32_t)k & 31);   // 0x8009fbe0..0x8009fc58
            k = k + 1;
        } while (k < (int64_t)set.face_count);                          // 0x8009fc64 ldrsw; b.lt
        if (mask == 0) {                                                // 0x8009fc74 (w18 = 0 here)
            res.face_mask = 0, res.face_mask_set = true;
            return res;
        }
    } else {                                                            // 0x800a1e9c: the instance set's box per face
        const InstanceSetBounds& X = *model.instance_set;               // x24
        uint32_t gate;
        if (model.query_vtable->gate == g.gate_returns_one) {
            gate = 1;                                                   // 0x800a1eb8 (no 0x8366cb30 test here)
        } else {
            gate = query_object_gate(model.query_object);               // 0x800a3990
            n = set.face_count;
        }
        if (n < 1) {
            mask = 0;                                                   // 0x800a34d0
        } else {
            const uint32_t boxq = (gate & 1) ? (uint32_t)(model.query_flags >> ModelQueryFlag::kMoveBoxBit & 1) : 0u;   // 0x800a1ec4 / 0x800a399c
            if (boxq == 0) {                                            // 0x800a1ee0..0x800a1ffc
                mask = 0;
                const uint64_t cnt = (uint32_t)n;                       // mov w11, w11
                uint64_t k = 0;
                do {
                    const uint32_t bit = cull_camera_aabb_test(set.face_cameras[k]->world_bounds, X.box_min, X.box_max) ? 1u << ((uint32_t)k & 31) : 0u;
                    k = k + 1;
                    mask |= bit;
                } while (cnt != k);
            } else {                                                    // 0x800a39a4..0x800a3aa8
                float mn[3], mx[3];                                     // x29-0xc0, x29-0x58: copied once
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
                mask = cull_camera_aabb_test(set.face_cameras[0]->world_bounds, mn, mx) & 1u;   // 0x800a3a18
                if (set.face_count >= 2) {                              // 0x800a3a24
                    int64_t k = 1;                                      // x25
                    do {
                        q.kind = QueryKind::kBox;
                        q.model = &model;
                        q.unk_10 = 0, q.unk_18 = 0;
                        q.face_index = (uint32_t)k;
                        q.camera = set.face_cameras[k];
                        q.sphere = nullptr;
                        q.box_min = mn, q.box_max = mx;
                        query_object_adjust(model.query_object, q);
                        const bool in = cull_camera_aabb_test(set.face_cameras[k]->world_bounds, mn, mx);   // 0x800a3a7c
                        const uint32_t bit = in ? 1u << ((uint32_t)k & 31) : 0u;
                        k = k + 1;
                        mask |= bit;
                    } while (k < (int64_t)set.face_count);              // 0x800a3a9c ldrsw; b.lt
                }
            }
        }
        if (mask == 0) {                                                // 0x800a2004 / 0x8009fc74
            res.face_mask = 0, res.face_mask_set = true;
            return res;
        }
    }
    res.face_mask = mask, res.face_mask_set = true;

    // 0x8009fc78: the shapes' records
    const uint32_t count = model.shape_count;
    if (count == 0) {
        res.result = 1;                                                 // 0x800a34d8
        return res;
    }
    const int32_t lmax = (int32_t)((uint32_t)model.lod_count - 1u);     // sub w10, w10, #1
    const int32_t lod = set.lod_limit < lmax ? set.lod_limit : lmax;    // csel lt
    for (uint32_t i = 0; i < count; i++) {                              // x25 += 2 up to 2·count
        const uint16_t index = model.shape_indices[i];                  // w1
        const CubeShape* sh;                                            // x20
        if (model.vtable->shape_at == g.default_shape_at) sh = model.shapes[index];   // 0x8009fce0
        else sh = model_shape_at(model, index);                         // 0x800a37c4
        if (model.params->materials[(uint64_t)sh->material_index * kMaterialStride] & kMaterialCastsIntoCube) {   // 0x8009fcfc
            const int32_t sel = cull_cube_record_add(set, *sh, mask, (uint32_t)lod, g);   // 0x8009fd04..0x8009fdcc
            if (sel != -1) model.params->cube_lists |= kCubeListBit0 << ((uint32_t)sel & 31);   // 0x8009fdd0..0x8009fde0
        }
        res.result = 1;                                                 // 0x8009fdec
    }
    return res;                                                         // 0x8009fdf8 -> 0x8009fa10
}

// ---- region F, the model manager's shadow lists: 0x8009fa10..0x8009fff8 with 0x8009fdfc..0x8009fff8,
// 0x800a2c3c..0x800a2d90, 0x800a2f28..0x800a3284, 0x800a34c4, 0x800a3714..0x800a3734, 0x800a3c6c..0x800a3c80 --------
// The model's shapes into the local depth shadow's lists (the local light's list, the casters' lists) and the
// scene's [+0xc18] and [+0xb08] lists: model_mgr_shadow_lists_submit 0x8051a9a0 inlined (its vfunc test first).

namespace {

/// sdiv w: toward zero; a zero divisor gives 0, INT_MIN / -1 gives INT_MIN
int32_t sdiv_w(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (a == INT32_MIN && b == -1) return INT32_MIN;
    return a / b;
}

/// fminv s, v.4s: min(min(v0, v1), min(v2, v3)), NaN-propagating
float fminv4(const float v[4]) { return fmin_a64(fmin_a64(v[0], v[1]), fmin_a64(v[2], v[3])); }

/// The light's box against a plane: the corner nearest the plane's back (n < 0: the maximum, else the minimum),
/// n·c + d as fmul / fmla / fmla / fadd (0x8009ff24..0x8009ff48, one lane)
float plane_box(const float n[4], const model::LocalLight& l) {
    const float cx = n[0] < 0.0f ? l.box_max[0] : l.box_min[0];         // fcmlt; bsl v1, v19, v16
    const float cy = n[1] < 0.0f ? l.box_max[1] : l.box_min[1];         // bsl v4, v20, v17
    const float cz = n[2] < 0.0f ? l.box_max[2] : l.box_min[2];         // bsl v6, v21, v18
    float d = n[0] * cx;                                                // fmul v1, v22, v1
    d = std::fma(cy, n[1], d);                                          // fmla v1, v4, v23
    d = std::fma(cz, n[2], d);                                          // fmla v1, v6, v24
    return n[3] + d;                                                    // fadd v1, v25, v1
}

/// The light's sign bits from the model's sign value when ModelShadowFlag::kSignToLightBit (0x800a314c..0x800a3284,
/// the count == 0 path; and the count > 0 path's 0x800a30b8..0x800a3238 with its own exit for 0 / NaN). Returns
/// false on the 0 / NaN exit (0x800a3154 -> 0x8009ffbc with w23 = 0).
bool light_sign_bits(const model::ModelShadowParams& p, model::LocalLight& l) {
    using namespace model::LocalLightFlag;
    if (!(p.flags >> model::ModelShadowFlag::kSignToLightBit & 1)) {     // b[P+0x8a] bit 0 clear
        l.flags &= ~kPositiveSign;                                      // ldclr 0x20
        l.flags &= ~kNegativeSign;                                      // ldclr 0x40
        return true;
    }
    const float f = p.sign_value;
    if (f > 0.0f) {                                                     // fcmp; b.le not taken
        l.flags |= kPositiveSign;                                       // ldset 0x20
        l.flags &= ~kNegativeSign;                                      // ldclr 0x40
        return true;
    }
    if (f < 0.0f) {                                                     // b.pl not taken (N set)
        l.flags &= ~kPositiveSign;                                      // ldclr 0x20
        l.flags |= kNegativeSign;                                       // ldset 0x40
        return true;
    }
    l.flags &= ~kPositiveSign;                                          // 0x800a3154: 0 or NaN
    l.flags &= ~kNegativeSign;
    return false;
}

/// 0x8009fe20..0x8009ffb8 and 0x800a2f68..0x800a3284: the local light's list. The model's light (its slot, its list
/// by the light index over the divisor) when the light is active, its box overlaps the camera's box, is inside the
/// camera's six planes and passes the occluder; then every shape with the local light caster bit gets a record in
/// the light's list. Returns w23 at 0x8009ffbc / 0x8009ffb8.
uint32_t light_submit(const model::ShadowModel& model, model::LocalDepthShadow& sb, model::ModelShadowParams& p,
                      const model::ShadowListsEnv& env) {
    using namespace model;
    namespace RecordState = render::RecordState;
    const int32_t li = p.light_index;                                   // 0x8009fe24 (x23 = [[model+0x78]+0x18])
    if (li == -1) return 0;                                             // cmn; b.eq -> 0x8009ffb8
    const int32_t si = (uint32_t)li < sb.light_slot_count ? li : 0;     // 0x8009fe3c cmp; b.hs -> 0x800a3208
    const LdsLightSlot* slot = &sb.light_slots[si];                     // 0x8009fe44 sxtw; lsl #5 (x26)
    LocalLight* lp = slot->light;                                       // 0x8009fe4c (x25)
    if (!lp) return 0;                                                  // cbz -> 0x8009ffb8
    LocalLight& l = *lp;
    const int32_t d = env.light_divisors[sb.unk_c60];                   // 0x8009fe54..0x8009fe60 (ldrsw index)
    const int32_t q = sdiv_w(li, d);                                    // 0x8009fe64 sdiv (w28)
    const int32_t lj = (uint32_t)q < sb.light_list_count ? q : 0;       // 0x8009fe70 cmp; b.hs -> 0x800a3254 (w14)
    LdsLightList* lists = sb.light_lists;                               // 0x8009fe78 (x13)
    if (!(l.flags >> LocalLightFlag::kActiveBit & 1)) return 0;         // 0x8009fe80 tbz #1
    if (l.flags >> LocalLightFlag::kSkipBit & 1) return 0;              // 0x8009fe88 tbnz #4
    if (l.flags >> LocalLightFlag::kSkip9Bit & 1) return 0;             // 0x8009fe90 tbnz #9

    const LdsCamera& cam = *sb.camera;                                  // 0x8009fe94
    {   // 0x8009fe98..0x8009fec8: the camera's maximum minus the light's minimum, lane 3 = 0
        const float v[4] = {cam.box_max[0] - l.box_min[0], cam.box_max[1] - l.box_min[1],
                            cam.box_max[2] - l.box_min[2], 0.0f};
        if (fminv4(v) < 0.0f) return 0;                                 // fminv; fcmp #0; b.mi
    }
    {   // 0x8009fecc..0x8009ff0c: the light's maximum minus the camera's minimum, lane 3 = 0
        const float v[4] = {l.box_max[0] - cam.box_min[0], l.box_max[1] - cam.box_min[1],
                            l.box_max[2] - cam.box_min[2], 0.0f};
        if (fminv4(v) < 0.0f) return 0;
    }
    {   // 0x8009ff10..0x8009ff54: the four planes at +0x1f0 (ld4: lane i = plane i)
        const float v[4] = {plane_box(cam.side_planes[0], l), plane_box(cam.side_planes[1], l),
                            plane_box(cam.side_planes[2], l), plane_box(cam.side_planes[3], l)};
        if (fmaxv4(v) > 0.0f) return 0;                                 // fmaxv; fcmp #0; b.gt
    }
    {   // 0x8009ff58..0x8009ff94: the two planes at +0x230 (ld4 .2s)
        const float a = plane_box(cam.extra_planes[0], l), b = plane_box(cam.extra_planes[1], l);
        if (fmax_a64(a, b) > 0.0f) return 0;                            // fmaxp s1, v1.2s; b.gt
    }
    // 0x8009ff98..0x8009ffa8: s0..s5 = the light's min x, y, z (v0 lanes 0, 1; s2), max x, y, z (v3 lanes 0, 1; s5)
    if (!(cull_occluder_aabb_test(*sb.occluder, l.box_min[0], l.box_min[1], l.box_min[2], l.box_max[0],
                                  l.box_max[1], l.box_max[2]) & 1))
        return 0;                                                       // tbz w0, #0
    if (l.unk_7c0 == 0.0f) return 0;                                    // 0x8009ffb0 fcmp; b.ne (NaN goes on)
    if (l.unk_7c8 == 0.0f) return 0;                                    // 0x800a2f6c fcmp; b.eq

    const uint32_t n = model.shape_count;                               // 0x800a2f74
    if (n == 0) {                                                       // cbz -> 0x800a3148
        light_sign_bits(p, l);                                          // (both exits give w23 = 0)
        return 0;
    }
    const uint32_t sub = (uint32_t)li - (uint32_t)d * (uint32_t)q;      // 0x800a2f9c msub w10, w10, w28, w27
    const uint32_t lod = (uint32_t)(model.unk_40->lod & RecordState::kLodMask) << RecordState::kLodShift;   // 0x800a2fa8..0x800a2fb0 (sp+0x150)
    LdsLightList& entry = lists[lj];                                    // 0x800a2fb8..0x800a2fc0 (sp+0x178)
    bool any = false;                                                   // sp+0x160
    for (uint32_t k = 0; k != n; k++) {
        const ModelShape* shape = model_shape_get(model, model.shape_ids[k]);   // 0x800a2fc4..0x800a2fdc blr
        const model::MaterialSetEntry& mat = model.resource->materials[shape->material_index];   // 0x800a2fe0..0x800a2ff0
        if (!(mat.pass_flags >> MaterialPass::kLocalLightCasterBit & 1)) continue;   // 0x800a2ff8 tbz #1
        const int32_t idx = sb.records_taken++;                         // 0x800a3004 ldadd
        if (idx >= LocalDepthShadow::kMaxRecords) continue;             // 0x800a3008 cmp; b.ge
        const RecordPool& pool = *sb.record_pool;                       // 0x800a3010
        const int32_t i = (uint32_t)idx < pool.capacity ? idx : 0;      // 0x800a3020 cmp; csel lo
        CasterRecord& rec = pool.records[i];                            // 0x800a302c smaddl 0x18
        rec.shape = shape;                                              // 0x800a3034
        rec.pass_mask = CasterRecord::kAllPasses;                       // 0x800a3038
        rec.sub_index = 0;                                              // 0x800a303c
        rec.sort_key = 0;                                               // 0x800a3040
        const model::MaterialSetEntry& own = shape->model->resource->materials[shape->material_index];   // 0x800a3044..0x800a306c
        any = true;                                                     // 0x800a3078
        rec.state = (uint16_t)(((uint32_t)shape->flags << (RecordState::kGroupBit - ModelShape::kGroupBit) &
                                1u << RecordState::kGroupBit) |
                               lod | (own.state_class & RecordState::kClassMask));   // 0x800a3054..0x800a3084
        rec.sub_index = (uint16_t)sub;                                  // 0x800a308c
        RecordList& list = *entry.list;                                 // 0x800a3094 ldur [x9, #8]
        const int32_t j = list.count++;                                 // 0x800a30a0 ldadd
        list.entries[j] = &rec;                                         // 0x800a30a4 str sxtw
    }
    // (0x800a30b4: ldr wzr, [sb+0xb48], a load without a use)
    if (!light_sign_bits(p, l)) return 0;                               // 0x800a30b8..0x800a3238 (0 / NaN: 0x800a3154)
    if (!any) return 0;                                                 // 0x800a30d8 tbz -> 0x8009ffb8
    const uint32_t old = l.flags;                                       // 0x800a30e8 ldset 4
    l.flags = old | LocalLightFlag::kHasCasters;
    if (old >> LocalLightFlag::kHasCastersBit & 1) return 1;            // tbnz #2 -> 0x8009ffbc (w23 = 1)
    const int32_t c = sb.light_count++;                                 // 0x800a30f4 ldadd
    if (c < sb.light_capacity) sb.lights[c] = slot;                     // 0x800a30fc cmp; b.ge; str x26
    return 1;
}

/// 0x800a2cb0..0x800a2d90 (and 0x800a34c4, 0x800a3c6c..0x800a3c80): every shape into [scene+0xc18]'s list
void c18_submit(const model::ShadowModel& model, model::SceneC18List& t, const model::ShadowListsEnv& env) {
    using namespace model;
    namespace RecordState = render::RecordState;
    const ModelShadowParams* p = model.unk_78 ? model.unk_78->params : nullptr;   // 0x800a2cb0..0x800a2cb8 (x8 = 0 when null)
    const uint32_t n = model.shape_count;                               // 0x800a2cbc
    if (n == 0) return;                                                 // cbz -> 0x800a34c4 (w23 = 1)
    const uint32_t w30 = p->c18_sub_index;                              // 0x800a2cc8 (U: faults when p is null)
    for (uint32_t k = 0; k != n; k++) {
        const uint16_t id = model.shape_ids[k];                         // 0x800a2ce4..0x800a2ce8
        const ModelShape* shape;
        if (model.shape_getter == env.default_shape_get) shape = model.shapes_by_id[id];   // 0x800a2cf4 cmp; 0x800a2cfc..0x800a2d00
        else shape = model_shape_get(model, id);                        // 0x800a3c6c..0x800a3c74 blr
        const RecordPool& pool = *t.record_pool;                        // 0x800a2d04
        const uint32_t idx = t.record_counter++;                        // 0x800a2d14 ldadd
        const int32_t i = idx < pool.capacity ? (int32_t)idx : 0;       // 0x800a2d20 cmp; csel lo
        CasterRecord& rec = pool.records[i];                            // 0x800a2d28 smaddl 0x18
        rec.shape = shape;                                              // 0x800a2d2c
        rec.pass_mask = CasterRecord::kAllPasses;                       // 0x800a2d30
        rec.sub_index = 0;                                              // 0x800a2d34
        rec.sort_key = 0;                                               // 0x800a2d38
        const model::MaterialSetEntry& own = shape->model->resource->materials[shape->material_index];   // 0x800a2d3c..0x800a2d58
        rec.sub_index = (uint16_t)w30;                                  // 0x800a2d5c
        rec.state = (uint16_t)((own.state_class & RecordState::kClassMask) |
                               ((uint32_t)(shape->flags >> ModelShape::kGroupBit) & 1u) << RecordState::kGroupBit);   // and; bfi #4, #1
        RecordList& list = *t.list;                                     // 0x800a2d6c
        const int32_t j = list.count++;                                 // 0x800a2d78 ldadd
        list.entries[j] = &rec;                                         // 0x800a2d7c str sxtw
    }
}

}  // namespace

uint32_t cull_cpu_shapes_model_lists(const model::ShadowModel& model, const model::ShadowListsEnv& env) {
    using namespace model;
    if (model.resource->pass_flags_any == 0) return 0;                  // 0x8009fa10..0x8009fa18 cbnz
    if (!model.unk_80) return 0;                                        // 0x8009fa6c..0x8009fa70 -> 0x800a3714 (no OR)
    if (model.unk_80->submit != env.default_submit)                     // 0x8009fa74..0x8009fa88
        return model_mgr_shadow_lists_submit_call(*model.unk_80, model);   // 0x800a3720..0x800a3734 (w23 = w0)

    ShadowScene& scene = *env.scene;                                    // 0x8009fa8c..0x8009fa9c (x21)
    if ((model.resource->pass_flags_any & MaterialPass::kSceneB90Update) && scene.b90_object)   // 0x8009faa0 tbz w8
        model_scene_b90_update(scene.b90_object, model);                // 0x800a2c3c..0x800a2c44 (result unused)
    ModelShadowParams& p = *model.unk_78->params;                       // 0x8009faac..0x8009fab4 (x24; null [model+
                                                                        // 0x78] -> x24 = 0, faults at 0x8009fab8)
    LocalDepthShadow* sbp = (p.flags >> ModelShadowFlag::kByte3Shift & ModelShadowFlag::kSecondShadow)
                                ? scene.second_depth_shadow : scene.depth_shadow;   // 0x8009fab8..0x8009facc (x20)

    uint32_t w23 = 0;
    bool casters = false;                                               // go to 0x8009faf0
    if (!sbp || !(sbp->enabled & kDepthShadowEnabled)) {                // 0x8009fad0 / 0x8009fad8 -> 0x800a2740
        w23 = 0;
    } else {
        LocalDepthShadow& sb = *sbp;
        const uint16_t any = model.resource->pass_flags_any;            // 0x8009fae0
        if (any >> MaterialPass::kLocalLightCasterBit & 1) {            // 0x8009fae4 tbnz #1 -> 0x8009fe0c
            w23 = 0;                                                    // 0x8009fe10
            if (!(sb.mode_a & LocalDepthShadow::kModeOn) && !(sb.mode_b & LocalDepthShadow::kModeOn))   // 0x8009fe14 / 0x8009fe1c -> 0x8009ffc0
                w23 = light_submit(model, sb, p, env);                  // 0x8009fe20..0x8009ffbc
            casters = model.resource->pass_flags_any >> MaterialPass::kDepthShadowCasterBit & 1;   // 0x8009ffc0..0x8009ffc8 tbnz #2
        } else {
            w23 = 0;                                                    // 0x8009fae8
            casters = any >> MaterialPass::kDepthShadowCasterBit & 1;   // 0x8009faec tbz #2 -> 0x8009ffcc
        }
        if (casters && !(p.flags >> ModelShadowFlag::kByte3Shift & ModelShadowFlag::kSkipCasters)) {   // 0x8009faf0 / 0x8009faf4 tbnz #6 -> 0x8009fdfc
            const uint8_t c = (sb.mode_a & LocalDepthShadow::kModeOn) ? 1 : sb.mode_b;   // 0x8009faf8..0x8009fb04, 0x800a3140
            if (c != 0) {                                               // 0x8009fb08 cbnz -> 0x800a3124
                w23 |= model_lds_casters_add_a(sb, model, MaterialPass::kDepthShadowCasterBit);   // 0x800a3124..0x800a3138
            } else {
                const uint8_t b = sb.mode_c == LocalDepthShadow::kModeOn ? sb.mode_d : 1;   // 0x8009fb0c..0x8009fb18, 0x800a2f28
                if (!(b & LocalDepthShadow::kModeOn) && (p.casters_b & ModelShadowFlag::kCastersB))   // 0x8009fb1c tbnz #0; 0x8009fb24 tbz #0
                    w23 |= model_lds_casters_add_b(sb, model, MaterialPass::kDepthShadowCasterBit);   // 0x8009fb28..0x8009fb34, 0x800a3134..
            }
        }
    }
    // 0x8009ffd0 (also 0x800a2744..0x800a274c and 0x8009fdfc..0x8009fe04)
    if (scene.c18_list && (model.resource->pass_flags_any >> MaterialPass::kSceneC18ListBit & 1)) {   // 0x8009ffd4 cbz; 0x8009ffe0 tbnz #3
        c18_submit(model, *scene.c18_list, env);
        w23 = 1;                                                        // 0x800a2d0c / 0x800a34c4
    }
    // 0x8009ffe4
    if (scene.b08_list && (model.resource->pass_flags_any >> kMaterialSceneListBit & 1))   // 0x8009ffe8 cbz; 0x8009fff4 tbnz #5
        w23 |= model_scene_b08_shapes_add(*scene.b08_list, model);      // 0x800a3110..0x800a3120
    return w23;                                                         // 0x8009fff8 orr w22, w22, w23
}

// ---- region E2, the shapes' view lists: 0x800a0004..0x800a0880 with 0x800a1780..0x800a1c60 and the out-of-line
// blocks up to 0x800a3c80 ---------------------------------------------------------------------------------------------
// For each of the model's view records: the view's cache of records is rebuilt when asked or when the view record
// changed (per shape: the cascade records, the LOD test, the camera records, the second and third records), then its
// queues are copied into the view's lists. Last, the model's (or its instances') push objects go to the push list.

namespace {

/// The shape item k of the model's shape list (vfunc +0x1f0, inlined when it is the default)
ShapeListItem* fetch_shape_item(const ShapeListModel& model, uint32_t k, const ShapeListGlobals& g) {
    const uint16_t idx = model.shape_indices[k];                           // ldrh w1, [x8, x4, lsl #1]
    if (model.shape_at != g.default_shape_at) return model_shape_item_get_call(model.shape_at, model, idx);   // 0x800a1b90
    return model.shapes[idx];
}

/// The item's sphere (0x800a04ec..0x800a0548 / 0x800a0718..0x800a0780): zeroed, then its model's or the shape entry's
void shape_item_sphere(const ShapeListItem& si, const ShapeListGlobals& g, float sph[4]) {
    sph[0] = sph[1] = sph[2] = sph[3] = 0;                                 // str xzr ×2
    const ShapeListItemModel& m2 = *si.model;
    if (!m2.sphere_inline) {                                               // [M2+0x60] != M2+0x68
        std::memcpy(sph, m2.sphere, 16);
        return;
    }
    if (si.vtable->sphere != g.default_sphere) {
        item_sphere_get(si, sph);
        return;
    }
    const float* rec = m2.shape_entries[si.entry_index].world_sphere;      // [[M2+0x100] + 0x70·entry + 0x38]
    sph[0] = rec[0];
    sph[1] = rec[1];
    sph[2] = rec[2];
    sph[3] = rec[4];                                                       // +0x10
}

/// The view's sun shadow (an index at or past the count takes shadow 0, b.ls)
const cull::SunShadow& view_sun_shadow(const cull::ShadowContext& s, uint32_t view) {
    return s.shadows[view < s.shadow_count ? view : 0];
}

/// The cascade test of one item (0x800a0464..0x800a069c, 0x800a3650..0x800a36ec): the bits or-ed into the shadow
/// mask. An item with several parts tests each part's box (cascade_box_test); else its sphere goes through the sun
/// shadow's sphere class function, inlined when it is the default (the sphere against each cascade's planes).
uint32_t shape_cascade_bits(const ShapeListItem& si, const ShapeListContext& ctx, const ShapeListGlobals& g,
                            uint32_t view, uint32_t T, uint32_t a5) {
    int32_t n = 0;
    bool multi = false;
    if (si.vtable->part_count != g.default_part_count) {                   // 0x800a359c
        n = item_part_count(si, 0);
        multi = true;
    } else if (si.slots->fshp->lod_count != 0) {
        n = si.model->shape_entries[si.entry_index].fshp->lod_meshes[0].submesh_count;   // LOD 0's submesh count
        multi = true;
    }
    if (multi && n >= 2 && view_sun_shadow(ctx.shadows, view).unk_2b0 != 2) {
        const float fmax = f32_from_bits(0x7f7fffffu), fmin = f32_from_bits(0xff7fffffu);
        float box[6] = {fmax, fmax, fmax, fmin, fmin, fmin};               // once; each part's call overwrites it
        uint32_t bits = 0;
        int32_t p = 0;
        do {
            item_part_box(si, 0, p, box);                                  // blr [[SI]+0x38]
            bits |= cull::cascade_box_test(ctx.shadows, 1.0f, view, box, a5, T) & 0xff;
            p = p + 1;
        } while (n != p);
        return bits;
    }
    float sph[4];
    shape_item_sphere(si, g, sph);
    return cull::cascade_sphere_bits(ctx.shadows, view, T, sph, a5, g.default_sphere_test);
}

/// The record state from the item's material class, its group bit (flags bit 2) and a LOD nibble (shifted by 6)
uint16_t shape_record_state(const ShapeListItem& si, uint32_t nib6) {
    const uint32_t b10 = si.model->params->materials[si.material_index].state_class & 0xf;
    return (uint16_t)(b10 | ((uint32_t)(si.flags >> 2) & 1) << 4 | nib6);
}

void queue_push(ShapeListQueue& q, ShapeListRecord* rec) {
    const uint16_t i = q.count;
    q.count = (uint16_t)(i + 1);
    q.records[i] = rec;
}

}  // namespace


void cull_cpu_shapes_shape_lists(ShapeListModel& model, const ShapeViewRecord* vrs, const ShapeListContext& ctx,
                                 const ShapeListGlobals& g, uint32_t a5) {
    for (const ShapeViewRecord* vr = vrs; vr->view; vr++) {                // 0x800a0004 / 0x800a00bc
        ShapeListView& V = *vr->view;
        ShapeListParams& D = *model.params;
        ShapeViewCache& R = D.view_caches[V.view_index];
        const uint64_t key = (uint64_t)vr->record_mask << 32 | vr->camera_mask;
        const bool rebuild = (R.flags & ViewCacheFlag::kRebuild) || (vr->flags() & ViewRecordByte::kRebuild) ||
                             key != R.key || vr->bytes != R.word;
        if (rebuild) {                                                     // 0x800a0200
            for (auto& q : R.queues) q.count = 0;
            const uint32_t view = V.view_index;
            const uint32_t cam = D.camera;
            ShapeViewLocals loc;
            loc.view = view;
            loc.camera = cam;
            loc.lod = vr->lod();
            loc.cam = V.cameras[cam];
            loc.occluder = V.occluder;
            loc.cull_volume = V.cull_volumes[cam];
            loc.slot = ctx.slot_context;
            loc.lod_distance_out = &loc.lod_distance;
            const uint32_t u57 = vr->camera_mask, u55 = vr->record_mask;
            const uint8_t b10 = vr->flags(), b11 = vr->shadow_lod();
            // [sp+0x30]: the LOD for the record states. The default LOD test and the runs read view / lod / cam /
            // occluder / cull_volume / slot / lod_distance_out from the locals (x29-0xc0..-0x90) at each use: vfunc
            // +0x50 gets &loc and may change them
            const int32_t lod = loc.lod;
            const uint32_t camBit = (1u << (cam & 31)) & u57;              // [sp+0xb0]
            const uint32_t S = ((b10 & ViewRecordByte::kShadowLow) ? (0x20u | ((u57 >> 5) & 0xf)) : 0u) |
                               ((u57 >> 5) & 0x10);                        // [sp+0xc0]
            const uint64_t key63 = (uint64_t)(b10 & ViewRecordByte::kSortHigh) << 62;   // [sp+0x98]
            const uint32_t nibLod = ((uint32_t)lod & 0xf) << 6;            // [sp+0x90]
            const uint32_t nibB11 = ((uint32_t)b11 & 0xf) << 6;            // [sp+0x68]
            ShapeListRecord* recs = R.records;
            int32_t cnt = 0;                                               // w5
            const uint32_t count = model.shape_count;
            for (uint32_t k = 0; k < count;) {                             // 0x800a033c
                ShapeListItem& si = *fetch_shape_item(model, k, g);
                k = k + 1;
                if (k < count && model.shape_at != g.default_shape_at) (void)fetch_shape_item(model, k, g);   // the prefetch's call
                const uint32_t mat = si.material_index;
                if (!(V.view_bits & D.materials[mat].view_mask)) continue; // 0x800a03b8
                const MaterialViewVariant& e = D.variants[(uint32_t)(D.variant_count * mat + view)];   // madd w8 (32-bit)
                const uint32_t e4 = e.flags;
                const uint32_t u50 = (e4 & VariantFlag::kSecondQueue) == 0;   // [sp+0x118]
                const uint32_t i46 = shape_item_pass_word(si, (e4 & VariantFlag::kPassWord3) ? 3 : 0, g);   // [sp+0xf8]
                const uint32_t b9 = si.key_low;
                const uint64_t h22 = si.key_high;
                loc.lod_distance = vr->lod_distance;                       // stur s0, [x29, #-0x68]
                const uint32_t u146src = e.camera_mask;                    // [sp+0x140]
                uint32_t w21 = e.shadow_mask & S;
                if ((b10 & ViewRecordByte::kCascades) && (w21 & 0x20)) {   // 0x800a045c / 0x800a0460
                    const uint32_t T = (S & 0xf) & e.shadow_mask;          // w20
                    w21 &= 0x30;
                    w21 |= shape_cascade_bits(si, ctx, g, view, T, a5);
                }
                if (w21 != 0) {                                            // 0x800a1780: the shadow record
                    const uint32_t i58 = shape_item_pass_word(si, 8, g);
                    ShapeListRecord& rec = recs[cnt];
                    cnt = cnt + 1;
                    rec.item = &si;
                    rec.mask = w21;
                    rec.sub_index = 0;
                    rec.sort_key = (uint64_t)(uint32_t)(si.key_low | i58 << 8) << 12;   // ubfiz #12, #32
                    rec.state = (uint16_t)(((uint32_t)si.flags << 2 & 0x10) | nibB11 |
                                           (si.model->params->materials[mat].state_class & 0xf));
                    queue_push(R.queues[ShapeQueue::kShadow], &rec);
                    D.queues_used |= 0x10;
                }
                if ((e4 & VariantFlag::kLodTests) == 0) continue;          // 0x800a06ac
                uint32_t b48;                                              // w20
                if (!(b10 & ViewRecordByte::kLodTest)) {
                    b48 = 1;                                               // 0x800a1b88
                } else if (si.vtable->lod_test != g.default_lod_test) {
                    b48 = item_lod_test(si, loc);                          // 0x800a350c
                } else {
                    uint32_t b44;                                          // w5
                    bool decided = false;
                    if (si.submesh_runs) {                                 // 0x800a06d8
                        ItemSubmeshRuns& L = si.submesh_runs[(int32_t)loc.view];   // ldursw [x29-0xc0]
                        L.lod = ItemSubmeshRuns::kCulledLod;
                        if (!(L.flags >> SubmeshRunsFlag::kBuildBit & 1)) {   // 0x800a355c
                            b44 = 0;
                            b48 = 1;
                            decided = true;
                        }
                    }
                    if (!decided) {
                        if (loc.lod >= (int32_t)((si.flags >> 4) & 0xf)) { // ldur [x29-0xb8]; b.ge 0x800a1a60
                            b44 = 0;
                            b48 = 0;
                        } else {
                            float sph[4];
                            shape_item_sphere(si, g, sph);
                            const ShapeListCamera& C = *loc.cam;
                            const float x = sph[0], y = sph[1], z = sph[2], r = sph[3];
                            const float zv = std::fma(C.view_rows[2][2], z,
                                                      std::fma(C.view_rows[2][0], x, C.view_rows[2][1] * y)) +
                                             C.view_rows[2][3];            // fmul / fmadd ×2 / fadd s2, s1, s6
                            const float nzv = -zv;
                            const float near = C.near_distance;
                            if (near - r > nzv) {                          // b.gt (0x800a1840)
                                const float s0 = zv + r;
                                *loc.lod_distance_out = (near - s0) * C.lod_scale;
                                b44 = 0;
                                b48 = 0;
                            } else {
                                const float vx = C.view_rows[0][3] +
                                    std::fma(C.view_rows[0][2], z, std::fma(C.view_rows[0][1], y, C.view_rows[0][0] * x));
                                const float vy = C.view_rows[1][3] +
                                    std::fma(C.view_rows[1][2], z, std::fma(C.view_rows[1][1], y, C.view_rows[1][0] * x));
                                float d[4];
                                for (int i = 0; i < 4; i++)                // ld4; fmul / fmla ×2; fsub
                                    d[i] = std::fma(C.side_planes[i][2], zv,
                                                    std::fma(C.side_planes[i][1], vy, C.side_planes[i][0] * vx)) -
                                           C.side_planes[i][3];
                                const float s2 = zv + r;
                                *loc.lod_distance_out = (near - s2) * C.lod_scale;   // str s1, [x21]
                                const float m = fmaxv4(d);
                                if (!(m < r)) {                            // fcmp s3, s0; b.pl
                                    b44 = 0;
                                    b48 = 0;
                                } else {
                                    int32_t n = 0;
                                    bool have = true;
                                    const ShapeCullEntry& entry = si.model->shape_entries[si.entry_index];
                                    if (si.vtable->part_count != g.default_part_count) {
                                        n = item_part_count(si, loc.lod);  // 0x800a358c
                                    } else if (si.slots->fshp->lod_count != 0) {
                                        n = entry.fshp->lod_meshes[loc.lod].submesh_count;   // smaddl (0x800a085c)
                                    } else {
                                        have = false;
                                    }
                                    if (!have || n < 2) {                  // 0x800a1aac
                                        b44 = 1;
                                        b48 = 1;
                                    } else {
                                        b44 = 1;                           // mov w5, #1
                                        if ((~si.draw_flags & ShapeItemFlag::kSubmeshRuns) != 0 || !si.submesh_runs) {   // 0x800a1be8 / 0x800a1b88 path
                                            b48 = 1;
                                        } else {
                                            ItemSubmeshRuns& L = si.submesh_runs[(int32_t)loc.view];
                                            const bool any = cull_cpu_shapes_submesh_runs(
                                                L, entry, loc.lod, si.draw_flags, loc.occluder, *loc.cull_volume);
                                            b44 = any;
                                            b48 = any;
                                        }
                                    }
                                }
                            }
                        }
                    }
                    if (si.draw_flags & ShapeItemFlag::kSlotAlloc)         // ldrb [x24, #0x54]; tbnz #3
                        cull_geometry_slot_alloc(loc.slot, si.slot_object, loc.view, loc.lod, 1, b44);   // 0x800a353c
                }
                // 0x800a1870: the camera records
                const uint32_t u146 = u146src & u55;
                const bool drawn = (u57 & 8) || ((camBit != 0) && (b48 & 1)) || (u146 & 0x40000000);
                if (drawn && (e4 & VariantFlag::kFirstRecord)) {           // tbz w6, #0
                    ShapeListRecord& rec = recs[cnt];
                    rec.item = &si;
                    rec.mask = u146;
                    rec.sub_index = 0;
                    rec.sort_key = h22 << 48 | (uint64_t)(uint32_t)(b9 | i46 << 8) << 12 | key63;
                    const ShapeListMaterial& dm = D.materials[mat];
                    uint32_t f = shape_record_state(si, nibLod);
                    if (dm.flags & ShapeListMaterialFlag::kState20) f |= ShapeRecordFlag::kMaterial20;   // b+2 bit 4 (0x800a2c78)
                    if ((e4 & VariantFlag::kSecondQueue) && (dm.flags & ShapeListMaterialFlag::kState25))
                        f |= ShapeRecordFlag::kMaterial25;                 // b+3 bit 1
                    rec.state = (uint16_t)f;
                    const uint32_t second = (e4 >> VariantFlag::kSecondQueueBit) & (b10 >> ViewRecordByte::kSecondRecordBit & 1u);
                    queue_push(R.queues[u50], &rec);                       // R+8 + 0x10·u50
                    D.queues_used |= 1u << u50;
                    if (second == 0) {
                        cnt = cnt + 1;                                     // 0x800a030c
                    } else {
                        const uint32_t i2 = shape_item_pass_word(si, 2, g);   // 0x800a1994
                        ShapeListRecord& r2 = recs[(int64_t)cnt + 1];
                        r2.item = &si;
                        r2.mask = u146;
                        r2.sub_index = 0;
                        r2.sort_key = h22 << 48 | (uint64_t)(uint32_t)(si.key_low | i2 << 8) << 12 | key63;
                        uint32_t f2 = shape_record_state(si, nibLod);
                        const uint32_t w = D.materials[mat].flags;
                        if (w & ShapeListMaterialFlag::kState20) f2 |= ShapeRecordFlag::kMaterial20;   // 0x800a2c94
                        if (w & ShapeListMaterialFlag::kState25) f2 |= ShapeRecordFlag::kMaterial25;
                        r2.state = (uint16_t)f2;
                        cnt = cnt + 2;
                        queue_push(R.queues[ShapeQueue::kSecond], &r2);    // R+0x58 / R+0x60: no queues_used bit
                    }
                } else if (!drawn) {
                    continue;                                              // tbz w21, #30, 0x800a0330
                }
                // 0x800a0320: the third record
                if (((e4 & VariantFlag::kThirdRecord) | (b10 & ViewRecordByte::kThirdAlways)) == 0) continue;
                const uint32_t w9 = (u146 & 0x30) ? (e4 >> VariantFlag::kSecondQueueBit) & 1 : 1;   // csinc
                uint32_t m;
                if (!(D.materials[mat].flags & ShapeListMaterialFlag::kThirdMask22)) {   // b+2 bit 6 clear (0x800a2c48)
                    m = u146 & 0xfff87fffu;
                    if (w9 == 0) m |= 0x20000;
                    const uint32_t w8 = (m & 0x81) ? (e4 >> VariantFlag::kSecondQueueBit) & 1 : 1;
                    if (w8 == 0) m |= 0x40000;
                    m |= 0x80000000u;
                } else {
                    m = (w9 ? 0x8000u : 0x18000u) | (u146 & 0x7ff87fffu);
                }
                // blr [[SI]+0x60] (0x800a2aec, always the virtual call): the default 0x800a8780 reads the slot word
                const uint32_t i9 = si.vtable->pass_word == kShapeItemPassWord ? si.slots->pass_words[9]
                                                                               : item_pass_word_call(si, 9);
                ShapeListRecord& r3 = recs[cnt];
                cnt = cnt + 1;
                r3.item = &si;
                r3.mask = m;
                r3.sub_index = 0;
                r3.sort_key = h22 << 48 | (uint64_t)(uint32_t)(si.key_low | i9 << 8) << 12;
                r3.state = shape_record_state(si, nibLod);
                queue_push(R.queues[(e4 & VariantFlag::kSecondQueue) ? ShapeQueue::kThirdA : ShapeQueue::kThirdB], &r3);   // R+8 + 0x20 / 0x30
                D.queues_used |= 4u << u50;
            }
            R.key = key;                                                   // 0x800a1c34
            R.word = vr->bytes;
            R.flags &= 0xfe;
        }
        // 0x800a0088..0x800a01fc: the copy into the view's lists
        for (int q = 0; q < ShapeQueue::kCount; q++) {
            const uint16_t n = R.queues[q].count;
            if (n == 0) continue;
            ViewShapeList& L = V.lists[q];
            const int32_t old = L.count;                                   // ldadd (atomic in the engine)
            L.count = (int32_t)((uint32_t)old + n);
            std::memcpy(L.entries + old, R.queues[q].records, (size_t)n * 8);   // one ldr / str, or memcpy when n > 1
        }
    }
    // 0x800a1c5c: the tail push
    if (model.push_object && model.push_count != 0) {
        PushList& P = *ctx.push_list;
        auto push = [&](const void* obj) {
            const int32_t i = P.count;                                     // ldadd w11 (1)
            P.count = i + 1;
            if (i < P.capacity) P.entries[i] = obj;
        };
        if (!model.instance_set) {
            push(model.push_object);                                       // 0x800a395c
        } else {
            const ShapeListInstanceSet& set = *model.instance_set;
            for (uint32_t i = 0; i < set.count; i++) {
                const ShapeListInstance& I = *set.instances[i];
                if ((I.flags & ShapeListInstance::kPush) && I.push_object && I.push_count != 0) push(I.push_object);
            }
        }
    }
}

// ---- region E2's submesh runs: 0x800a0880..0x800a1780 with 0x800a1a60..0x800a1b88, 0x800a2bac.. ---------------------
// An item's visible submesh runs for the view (or their direct draw when the item has no run list): with the
// occluder test each submesh's world box goes through the cull volume and the occluder; else
// cull_submesh_next_visible gives the runs. The engine inlines the occluder box test twice here (and render_job_record
// has its own copies, render/job_record.cpp).

namespace {

int32_t sub_w(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
int32_t max0_w(int32_t a) { return a < 0 ? 0 : a; }   // bic w, w, w, asr #31

/// fcmp v, #0; fneg; fcsel lt: -v when v < 0 or unordered
float sel_abs(float v) { return !(v >= 0.0f) ? -v : v; }

/// The pyramid and the depth cells over rect (0x800a0d00.. / 0x800a12f4..; the same blocks as
/// cull_occluder_sphere_test B2..B23, cull/occluder_sphere.cpp, with the box's nearest depth)
uint32_t occluder_box_cells(const cull::Occluder& o, const cull::OccluderRect& rect, float nearest) {
    const uint32_t res = 1u & ~(o.flags >> cull::OccluderFlag::kNoUndecidedBit);
    int32_t level = (int8_t)o.top_level;
    if (level >= 0) {
        const int32_t x0 = rect.x0, y0 = rect.y0, x1 = rect.x1, y1 = rect.y1;
        for (;;) {
            const uint32_t sh = (uint32_t)(level + 1) & 31;
            int32_t cy = y0 >> sh;
            const int32_t cy1 = y1 >> sh;
            if (cy > cy1) return res;
            const int32_t cx = x0 >> sh, cx1 = x1 >> sh;
            const uint32_t li = (uint32_t)level < o.level_count ? (uint32_t)level : 0;
            if (cx > cx1) return res;
            const cull::OccluderLevel& L = o.levels[li];
            const uint32_t stride = L.row_stride;
            uint32_t start = (uint32_t)cy * stride + (uint32_t)cx + L.first_cell;
            const int32_t width = cx1 - cx + 1;
            bool descend = false;
            for (;;) {
                int32_t k = width;
                uint32_t c = start;
                for (;;) {
                    const uint32_t ci = c < o.pyramid_cell_count ? c : 0;
                    const cull::OccluderPyramidCell& cell = o.pyramid_cells[(int32_t)ci];
                    if (nearest < cell.far_depth) return 0;
                    if (cell.undecided & 3) {
                        descend = true;
                        break;
                    }
                    if (!(cell.near_depth < nearest)) {                    // b.pl: >= or unordered
                        descend = true;
                        break;
                    }
                    c = c + 1;
                    k = k - 1;
                    if (k == 0) break;
                }
                if (descend) break;
                start = start + stride;
                const bool last = cy == cy1;
                cy = cy + 1;
                if (last) return res;
            }
            const bool more = level > 0;
            level = level - 1;
            if (!more) break;
        }
    }
    const int32_t x0 = rect.x0, y0 = rect.y0, x1 = rect.x1, y1 = rect.y1;
    if (y0 > y1) return res;
    if (x0 > x1) return res;
    const int64_t stride = o.depth_row_stride;
    const cull::OccluderDepthCell* row = o.depth_cells + stride * (int64_t)y0 + (int64_t)x0;
    const int32_t width = x1 - x0 + 1;
    uint32_t bits = 0;
    int64_t y = y0;
    for (;;) {
        const cull::OccluderDepthCell* c = row;
        int32_t k = width;
        do {
            if (nearest < c->far_depth) return 0;
            bits = c->bits | bits;
            k = k - 1;
            c++;
        } while (k != 0);
        const int32_t end = y1 + 1;
        y = y + 1;
        row += stride;
        if (end == (int32_t)y) break;
    }
    return res | (bits & 3) << 1;                                         // 0x800a1c14 / 0x800a2784 (0x800a34a8: bits 0)
}

/// The direct draw of submeshes [s, e) (0x800a1708..0x800a1774 / 0x800a1ae0..0x800a1b64)
void draw_submesh_range(const ShapeLodMesh& mesh, int32_t s, int32_t e) {
    const MeshSubmesh* T = mesh.submeshes;
    const uint64_t first = T[s].index_offset;                              // ldr w20, [x8, x9]
    const MeshSubmesh& last = T[(int64_t)e - 1];                           // ldp w8, w28, [x10, #-8]
    const uint64_t span = (uint64_t)last.index_offset - first;             // sub x8, x8, x20
    const int64_t shifted = (int64_t)span >> (mesh.index_format & 63);     // asr x26, x8, x9
    uint64_t out[2] = {0, 0};                                              // str xzr ×2
    index_buffer_address(mesh.index_buffer, out);
    out[0] = out[0] + first;
    const uint32_t count = (uint32_t)last.index_count + (uint32_t)shifted; // add w4, w28, w26
    draw_elements_instanced(8, mesh.primitive, mesh.index_format, out, count, mesh.base_vertex, 1, 1);
}

}  // namespace

bool shape_submesh_occluded(const SubmeshOccluder& o, const cull::CullBox& b) {
    const float t10 = 0.5f * (b.min[0] + b.max[0]);                        // the centre
    const float t11 = (b.min[1] + b.max[1]) * 0.5f;
    const float t13 = (b.min[2] + b.max[2]) * 0.5f;
    const float t14 = 0.5f * (b.max[0] - b.min[0]);                        // the half extent
    const float t16 = (b.max[1] - b.min[1]) * 0.5f;
    const float t18 = (b.max[2] - b.min[2]) * 0.5f;
    const float (*R)[4] = o.view_rows;                                     // O+0x328, +0x338, +0x348
    // the view depth and the depth extent (row 2)
    const float zc = R[2][3] + std::fma(R[2][2], t13, std::fma(R[2][0], t10, R[2][1] * t11));
    const float ext = sel_abs(t18 * R[2][2]) + (sel_abs(R[2][0] * t14) + sel_abs(R[2][1] * t16));
    const float nearest = -zc - ext;                                       // t35
    if (nearest < o.skip_depth) return false;                              // b.mi: visible (0x800a0a2c / 0x800a0b28)
    // the view x and y of the centre (rows 0, 1)
    const float X = R[0][3] + std::fma(R[0][2], t13, std::fma(R[0][0], t10, t11 * R[0][1]));
    const float Y = R[1][3] + std::fma(R[1][2], t13, std::fma(R[1][0], t10, t11 * R[1][1]));
    cull::OccluderRect rect;
    if (o.corner_points == 1) {
        // the 8 corners: index bit 2 = x, bit 1 = y, bit 0 = z (0: -, 1: +); sp+0x8c0 + 12·k
        const float centre[3] = {X, Y, zc};
        float pts[8][3];
        for (int k = 0; k < 8; k++) {
            const bool px = (k & 4) != 0, py = (k & 2) != 0, pz = (k & 1) != 0;
            for (int r = 0; r < 3; r++) {
                const float yy = t16 * R[r][1];
                const float inner = py ? yy : -yy;                         // fneg of the product
                const float a = std::fma(px ? R[r][0] : -R[r][0], t14, inner);   // fmadd / fmsub
                const float c = std::fma(pz ? R[r][2] : -R[r][2], t18, a);
                pts[k][r] = c + centre[r];
            }
        }
        cull_occluder_rect_points(o, rect, pts, 8);                        // bl 0x800a7f00
    } else {
        const float hx = (sel_abs(t14 * R[0][0]) + sel_abs(t16 * R[0][1])) + sel_abs(t18 * R[0][2]);
        const float hy = (sel_abs(t14 * R[1][0]) + sel_abs(t16 * R[1][1])) + sel_abs(t18 * R[1][2]);
        const float floor = o.depth_floor > nearest ? o.depth_floor : nearest;   // fcsel gt
        const float far = ext - zc;
        const float xm = X - hx, ym = Y - hy, xp = X + hx, yp = Y + hy;
        const float e0 = frecpe_f32(far), e1 = frecpe_f32(floor);
        const float xmin = fmin_a64(e0 * xm, e1 * xm);
        const float ymin = fmin_a64(e0 * ym, e1 * ym);
        const float xmax = fmax_a64(e0 * xp, e1 * xp);
        const float ymax = fmax_a64(e0 * yp, e1 * yp);
        const int32_t Xmin = fcvtzs_w(std::fma(xmin, o.projection_scale[0], o.projection_offset[0]));
        const int32_t Ymin = fcvtzs_w(std::fma(ymin, o.projection_scale[1], o.projection_offset[1]));
        const int32_t Xmax = fcvtzs_w(std::fma(xmax, o.projection_scale[0], o.projection_offset[0]));
        const int32_t Ymax = fcvtzs_w(std::fma(ymax, o.projection_scale[1], o.projection_offset[1]));
        const int32_t H = o.grid_ny_minus_1, W = o.grid_nx_minus_1;
        rect.x0 = max0_w(Xmin);
        rect.y0 = max0_w(sub_w(H, Ymax));
        rect.x1 = Xmax < W ? Xmax : W;
        const int32_t y1 = sub_w(H, Ymin);
        rect.y1 = y1 < H ? y1 : H;
    }
    return occluder_box_cells(o, rect, nearest) == 1;                      // cmp w8, #1 (0x800a10e8 / 0x800a16e8)
}

bool cull_cpu_shapes_submesh_runs(ItemSubmeshRuns& lr, const ShapeCullEntry& entry, int32_t lod, uint32_t draw_flags,
                                  const SubmeshOccluder* o, const cull::CullVolume& cv) {
    SubmeshRange* list = lr.runs;                                          // x27 = [Lr+0] (0x800a08ac)
    const ShapeLodMesh* meshes = entry.fshp->lod_meshes;
    const ShapeLodMesh& mesh = meshes[lod];                                // smaddl (0x800a08cc): [sp+0x170]
    if ((draw_flags & ShapeItemFlag::kOccluderTest) && o) {                // 0x800a08d4 / 0x800a08dc
        SubmeshRange* out = list;                                          // [sp+0xd0]
        const cull::CullBox* boxes = entry.world_boxes;                    // 0x800a08e4..0x800a0910
        if (lod >= 1)
            for (int32_t l = 0; l < lod; l++) boxes = boxes + meshes[l].submesh_count;
        const int32_t n = mesh.submesh_count;                              // w22 (0x800a091c)
        if (n != 0) {
            int32_t i = 0;                                                 // w26
            do {
                int32_t e;                                                 // w23: the run's end
                const MeshSubmesh* T = mesh.submeshes;
                bool start = cull::cull_frustum_aabb(cv, boxes[i]);        // 0x800a0964
                if (start && !(T[i].index_count < 0)) start = !shape_submesh_occluded(*o, boxes[i]);   // tbnz w8, #31
                if (!start) {
                    e = i;                                                 // 0x800a16f0 (no run)
                } else {
                    int32_t j = i + 1;                                     // 0x800a0a30..
                    if (j >= n) {
                        e = j;
                    } else {
                        for (;;) {
                            if (!cull::cull_frustum_aabb(cv, boxes[j])) break;   // 0x800a0a60
                            if (!(T[j].index_count < 0) && shape_submesh_occluded(*o, boxes[j])) break;
                            j = j + 1;                                     // 0x800a0a40
                            if (j == n) break;                             // 0x800a1470
                        }
                        e = j;
                    }
                    if (out) {                                             // 0x800a10fc
                        out->first = (uint16_t)i;
                        out->count = (uint16_t)(e - i);
                        out->lod = (uint16_t)lod;
                        out = out + 1;
                    } else {
                        draw_submesh_range(mesh, i, e);                    // 0x800a1708
                        out = nullptr;
                    }
                }
                i = e + 1;                                                 // 0x800a16f8: submesh e is not tested
            } while (i < n);
        }
        list = out;                                                        // 0x800a1a7c
        if (list) {
            list->lod = 0;                                                 // 0x800a1a84: the end entry
            list->first = 0;
            list->count = 0;
        }
    } else {
        SubmeshCursor c;                                                   // 0x800a1ab8: {0, -1, 0, 0, 0}
        c.next = 0;
        c.unk_04 = -1;
        if (list) {                                                        // 0x800a2bac
            while (cull_submesh_next_visible(entry, c, cv, lod)) {
                list->first = (uint16_t)c.start;
                list->lod = (uint16_t)lod;
                list->count = (uint16_t)c.count;
                list = list + 1;
            }
            list->lod = 0;                                                 // 0x800a1a84
            list->first = 0;
            list->count = 0;
        } else {
            while (cull_submesh_next_visible(entry, c, cv, lod))           // 0x800a1ad8
                draw_submesh_range(mesh, c.start, c.start + c.count);
        }
    }
    lr.lod = (uint8_t)lod;                                                 // 0x800a1a90
    // ldr x8, [x22]; ldrh w8, [x8, #2]. With [Lr+0] null the engine reads address 2 here (faults); the port returns
    // false instead of dereferencing null.
    if (!lr.runs) return false;
    return lr.runs[0].count != 0;
}

// ---- cull_occluder_rect_points 0x800a7f00..0x800a7ff4 -----------------------------------------------------------------

void cull_occluder_rect_points(const cull::Occluder& o, cull::OccluderRect& rect, const float (*points)[3], int32_t n) {
    const float fmax = f32_from_bits(0x7f7fffffu), fmin = f32_from_bits(0xff7fffffu);
    float minx = fmax, miny = fmax, maxx = fmin, maxy = fmin;              // s2, s1, s0, s3
    if (n >= 1) {                                                          // 0x800a7f08..0x800a7f78
        const float floor = o.depth_floor;                                 // s4 = [P+0x28]
        for (int32_t k = 0; k < n; k++) {
            const float y = points[k][1], z = points[k][2], x = points[k][0];
            const float nz = -z;
            const float w = floor > nz ? floor : nz;                       // fcsel s6, s4, s6, gt
            const float inv = 1.0f / w;                                    // fdiv s6, s5, s6
            const float px = x * inv, py = y * inv;
            minx = minx < px ? minx : px;                                  // fcsel mi
            miny = miny < py ? miny : py;
            maxx = maxx > px ? maxx : px;                                  // fcsel gt
            maxy = maxy > py ? maxy : py;
        }
    }
    // 0x800a7f98..0x800a7ff0
    const float ymax_f = std::fma(o.projection_scale[1], maxy, o.projection_offset[1]);   // fmadd s3, s5, s3, s7
    const float xmin_f = std::fma(o.projection_scale[0], minx, o.projection_offset[0]);   // fmadd s2, s4, s2, s6
    const float xmax_f = std::fma(o.projection_scale[0], maxx, o.projection_offset[0]);   // fmadd s0, s4, s0, s6
    const float ymin_f = std::fma(o.projection_scale[1], miny, o.projection_offset[1]);   // fmadd s1, s5, s1, s7
    const int32_t Ymax = fcvtzs_w(ymax_f), Xmin = fcvtzs_w(xmin_f), Xmax = fcvtzs_w(xmax_f), Ymin = fcvtzs_w(ymin_f);
    const int32_t H = o.grid_ny_minus_1, W = o.grid_nx_minus_1;
    const int32_t y0 = (int32_t)((uint32_t)H - (uint32_t)Ymax);
    rect.x0 = Xmin < 0 ? 0 : Xmin;                                         // bic w8, w8, w8, asr #31
    rect.y0 = y0 < 0 ? 0 : y0;
    rect.x1 = Xmax < W ? Xmax : W;                                         // csel lt
    const int32_t y1 = (int32_t)((uint32_t)H - (uint32_t)Ymin);
    rect.y1 = y1 < H ? y1 : H;
}

// ---- shape_sphere_merge 0x800a8000..0x800a8104 and shape_sphere_world_update 0x800a8400..0x800a8764 -------------
// Both are leaves but for math_sqrtf (f_83c61d40) on a NaN distance; std::sqrt here (I: the library's sqrtf gives the
// same NaN for a NaN operand; the operand is a sum of squares, so never negative). B<n> are the functions' blocks.

namespace {

// 0x38d1b717 (movz / movk at 0x800a8008 and 0x800a84f0): 1e-4f
const float kMinSphereGap = f32_from_bits(0x38d1b717u);

void copy_sphere(ShapeSphere& dst, const ShapeSphere& src) {
    // the 32-byte copy (4 x ldr / str x): centre, radius and the 3 unknown words
    ShapeSphere t;
    std::memcpy(&t, &src, sizeof t);
    std::memcpy(&dst, &t, sizeof t);
}

// The centre through matrix m (lane i: fma(col2, z, fma(col1, y, col0 · x)) + col3), 0x800a844c..0x800a845c
void center_through(const float* m, const float* s, float out[4]) {
    for (int i = 0; i < 4; i++) {
        float v = m[i] * s[0];                    // fmul v2, v2(col0), v0.s[0]
        v = std::fma(m[4 + i], s[1], v);          // fmla v2, v3(col1), v0.s[1]
        v = std::fma(m[8 + i], s[2], v);          // fmla v2, v4(col2), v0.s[0] (z)
        out[i] = v + m[12 + i];                   // fadd v0, v2, v5(col3)
    }
}

// The largest of the three column lengths, 0x800a8464..0x800a84c8: |col|² = (l2 + l0) + (l3 + l1) (ext / fadd /
// faddp), fsqrt, then fcsel mi twice
float max_column_length(const float* m) {
    float len[3];
    for (int c = 0; c < 3; c++) {
        const float* v = m + 4 * c;
        const float l0 = v[0] * v[0], l1 = v[1] * v[1], l2 = v[2] * v[2], l3 = v[3] * v[3];
        len[c] = std::sqrt((l2 + l0) + (l3 + l1));
    }
    float s = len[0];
    if (s < len[1]) s = len[1];                   // fcmp s0, s2; fcsel s0, s2, s0, mi
    if (s < len[2]) s = len[2];                   // fcmp s0, s3; fcsel s0, s3, s0, mi
    return s;
}

}  // namespace

void shape_sphere_merge(ShapeSphere& out, const ShapeSphere& a, const ShapeSphere& b) {
    // B0
    float d[4];
    for (int i = 0; i < 4; i++) d[i] = b.center[i] - a.center[i];       // fsub v4, v0(b), v1(a)
    float q[4];
    for (int i = 0; i < 4; i++) q[i] = d[i] * d[i];
    const float dd = (q[2] + q[0]) + (q[3] + q[1]);                     // s5
    const float ar = a.radius, br = b.radius;                           // s1, s0
    float e = br - ar;
    e = e * e;
    if (e < kMinSphereGap) e = kMinSphereGap;                           // fcsel mi
    if (dd < e) {                                                       // b.pl not taken: B1
        copy_sphere(out, ar > br ? a : b);                              // fcmp s1, s0; csel gt
        return;
    }
    // B2 (B4: math_sqrtf when fsqrt gives a NaN)
    float s0 = std::sqrt(dd);
    // B3
    s0 = 1.0f / s0;
    const float ar2 = a.radius;                                         // ldr s1, [x1, #0x10]
    float s2 = ar2 + b.radius;                                          // fadd s2, s1, s2
    s0 = dd * s0;                                                       // fmul s0, s5, s0
    s2 = s0 + s2;
    s2 = s2 * 0.5f;
    const float s1 = s2 - ar2;
    s0 = s1 / s0;
    float ac[4];
    std::memcpy(ac, a.center, sizeof ac);                               // ldr q1, [x1] (before the stores)
    out.radius = s2;
    for (int i = 0; i < 4; i++) out.center[i] = ac[i] + d[i] * s0;      // fmul v0, v4, v0.s[0]; fadd v0, v1, v0
}

// ---- cull_submesh_next_visible 0x800a8120..0x800a83f0 -----------------------------------------------------------------

namespace {

/// 0x800a8238..0x800a82d0 / 0x800a8338..0x800a83b4: true when the box passes the volume (its bounding box first when
/// the volume asks, then each plane)
bool box_passes_volume(const cull::CullBox& b, const cull::CullVolume& v) {
    if (v.test_box != 0 && cull::cull_volume_box_outside(v, b)) return false;
    const int32_t n = v.plane_count;
    if (n < 1) return true;
    for (int32_t k = 0; k < n; k++)
        if (cull::cull_volume_plane_outside(v.planes[k], b)) return false;
    return true;
}

}  // namespace

bool cull_submesh_next_visible(const ShapeCullEntry& entry, SubmeshCursor& c, const cull::CullVolume& v, int32_t lod) {
    const ShapeFshp& S = *entry.fshp;
    if (lod >= (int32_t)S.lod_count) return false;                         // 0x800a8124..0x800a8160
    const ShapeLodMesh* meshes = S.lod_meshes;
    uint32_t base = 0;                                                     // w10 (0x800a8134..0x800a81f4)
    for (int32_t l = 0; l < lod; l++) base = base + meshes[l].submesh_count;
    const cull::CullBox* boxes = entry.world_boxes + base;                 // 0x800a81f8..0x800a81fc
    const int32_t n = meshes[lod].submesh_count;                           // w9
    int32_t first = c.next;                                                // w10
    c.start = first;
    int32_t next;                                                          // w11
    if (first >= n) {                                                      // 0x800a82f0
        next = (int32_t)((uint32_t)first + 1);                             // wraps at INT_MAX
        c.next = next;
        c.count = (int32_t)((uint32_t)next - (uint32_t)first);
        return false;
    }
    int32_t i = first;                                                     // x11
    for (;;) {
        if (box_passes_volume(boxes[i], v)) break;                         // 0x800a8238..0x800a82d0
        i = i + 1;                                                         // 0x800a8228
        c.start = i;
        if (i == n) {                                                      // 0x800a83bc
            next = n + 1;
            c.next = next;
            c.count = next - n;
            return false;
        }
    }
    first = i;                                                             // 0x800a82d4
    next = i + 1;
    c.next = next;
    while (next < n) {                                                     // 0x800a8308..0x800a83b8
        if (!box_passes_volume(boxes[next], v)) break;
        next = next + 1;
        c.next = next;
    }
    c.count = next - first;                                                // 0x800a83d8
    return true;
}

void shape_sphere_world_update(const ShapeWorldEntry& entry, const MatrixBuffer& mb) {
    // B0
    ShapeSphere* out = entry.world_sphere;
    if (!out) return;
    // B1
    const ShapeWorldResource* res = entry.resource;
    const float* mats = mb.matrices;
    const float* sph = res->local_spheres;
    if (res->skinned == 0) {
        // B10: the rigid shape, local sphere 0 through its matrix
        const float* m = mats + 16 * (uint32_t)res->rigid_matrix;
        float c[4];
        center_through(m, sph, c);
        std::memcpy(out->center, c, sizeof c);
        out->radius = sph[3] * max_column_length(m);                    // fmul s0, s1, s0
        return;
    }
    // B2: skinned, local sphere 0 through matrix idx[0]
    const uint16_t* idx = res->sphere_matrices;
    {
        const float* m = mats + 16 * (uint32_t)idx[0];
        float c[4];
        center_through(m, sph, c);
        std::memcpy(out->center, c, sizeof c);
        out->radius = sph[3] * max_column_length(m);
    }
    const uint32_t count = res->sphere_count;
    if (count < 2) return;
    // B3, B5: spheres 1 .. count-1 merged into out (the merge inlined, through the stack temporary tmp at fp-0x20;
    // its unknown words are the frame's earlier contents in the engine, zeros here)
    for (uint32_t k = 1; k < count; k++) {
        const float* s = sph + 4 * k;
        const float* m = mats + 16 * (uint32_t)idx[k];
        ShapeSphere tmp;                                                // fp-0x20
        center_through(m, s, tmp.center);                               // stur q0, [x29, #-0x20]
        const float r = s[3] * max_column_length(m);                    // fmul s4, s4, s5
        tmp.radius = r;
        float d[4], q[4];
        for (int i = 0; i < 4; i++) d[i] = tmp.center[i] - out->center[i];   // fsub v6, v0(tmp), v5(out)
        for (int i = 0; i < 4; i++) q[i] = d[i] * d[i];
        const float dd = (q[2] + q[0]) + (q[3] + q[1]);                 // s7
        const float orad = out->radius;                                 // s0
        float e = r - orad;                                             // fsub s5, s4, s0
        e = e * e;
        if (e < kMinSphereGap) e = kMinSphereGap;
        if (dd < e) {                                                   // b.mi: B4
            copy_sphere(*out, orad > r ? *out : tmp);                   // fcmp s0, s4; csel gt
            continue;
        }
        // B6 (B9: math_sqrtf on a NaN), B7
        float s0 = std::sqrt(dd);
        s0 = 1.0f / s0;                                                 // fdiv s0, s2(1), s0
        const float s5 = out->radius;
        float s4 = r + s5;                                              // fadd s4, s4, s5
        s0 = dd * s0;                                                   // fmul s0, s7, s0
        s4 = s0 + s4;
        s4 = s4 * 0.5f;
        const float g = s4 - s5;
        out->radius = s4;
        s0 = g / s0;
        float oc[4];
        std::memcpy(oc, out->center, sizeof oc);                        // ldr q5, [x13]
        for (int i = 0; i < 4; i++) out->center[i] = oc[i] + d[i] * s0; // fmul v0, v6, v0.s[0]; fadd v0, v5, v0
    }
}

// ---- shape_item_pass_word 0x800a8780..0x800a87a0 ----------------------------------------------------------------------

uint32_t shape_item_pass_word(const ShapeListItem& si, int32_t k, const ShapeListGlobals& g) {
    if (si.vtable->pass_word != g.default_pass_word) return item_pass_word_call(si, k);
    return si.slots->pass_words[k];                                        // w[[SI+0x68] + 0x40·sxtw(k) + 0x38]
}


// ---- shape_unit_seed_write 0x800a87a0..0x800a898c ------------------------------------------------------------------

void shape_unit_seed_write(float s0, ShapeUnit& unit, const MemberTable& tab) {
    const int32_t count = unit.count_is_default ? (int32_t)unit.shape_count : unit.count_vfunc;   // vtable +0x1e8
    if (count >= 1) {
        for (uint32_t s = 0; s != (uint32_t)count; s++) {
            block::ShapeItem& item = unit.items[s];
            uint64_t& dirty = unit.dirty[2 * s];
            const uint32_t next = ring_next((uint8_t)unit.ring);                             // ldrb +0x14
            // 0x800a8820..0x800a8890: the seed into the next copy of every slot set (per view: each view's)
            if (item.copy_count) {
                const uint32_t off = tab.offset[ShapeMember::kSeed];                         // [table]+0x1c
                for (uint32_t c = 0; c < item.copy_count; c++) {
                    const int32_t slot = item.per_view ? (int32_t)(c * item.view_stride + next)
                                                       : (int32_t)next;
                    put_f(block::map_shape_slot(shape_slot(item, slot)), off, s0);            // 0x800a8860
                    block::flush_shape_slot(shape_slot(item, slot), 0, 0x100);
                    block::release_shape_slot(shape_slot(item, slot));
                }
            }
            // the seed member dirty in the two copies other than the one just written
            uint64_t x = dirty;
            if (next == 1) x = (x & ~kSeedDirtyAllCopies) | member_dirty_bit(ShapeMember::kSeed, 0) | member_dirty_bit(ShapeMember::kSeed, 2);
            else if ((next & 0xff) == 0) x = (x & ~kSeedDirtyAllCopies) | member_dirty_bit(ShapeMember::kSeed, 1) | member_dirty_bit(ShapeMember::kSeed, 2);
            else x = (x & ~kSeedDirtyAllCopies) | (member_dirty_bit(ShapeMember::kSeed, 0) | member_dirty_bit(ShapeMember::kSeed, 1));
            dirty = x;
        }
    }
    // 0x800a88fc: the written mask, one bit per copy
    const uint32_t h = unit.ring;
    constexpr uint32_t kWrittenMask = 7u << block::RingState::kWrittenShift;
    unit.ring = (uint16_t)((h & ~kWrittenMask) | ~(0xffffffffu << (h >> block::RingState::kCountShift & 3)) << block::RingState::kWrittenShift);
}

// ---- gfx_buffer_map 0x800a8df0..0x800a8e00, gfx_buffer_flush_cached 0x800a9510..0x800a952c -------------------------

namespace {

// nvnBufferMap of the record's buffer (the call through pfn_nvnBufferMap)
uint8_t* gfx_buffer_map(const GfxBuffer& b) { return nvn_buffer_map(b.nvn_buffer); }

// nvnBufferFlushMappedRange, only for CPU-cached memory (b+0x01 bit 1)
void gfx_buffer_flush_cached(const GfxBuffer& b, uint64_t offset, const uint64_t& size) {
    if (b.flags & block::GfxBufferFlag::kCpuCached) nvn_buffer_flush_mapped_range(b.nvn_buffer, offset, size);
}

}  // namespace

// ---- shape_block_lod_seed_write 0x800a9540 (the +0x34 store: 0x800a95d8, 0x800a97c4..0x800a9904, 0x800ab350,
// 0x800abeac) --------------------------------------------------------------------------------------------------------

void shape_instance_seed_store(ShapeInstance& inst, const MemberTable& tab) {
    const float seed = (float)inst.placement_hash * 0x1p-32f;                                 // ucvtf s, fmul 0x2f800000
    const uint32_t h88 = inst.ring;
    const uint32_t next = ring_next(h88);
    const uint32_t slot = (h88 >> block::RingState::kCountShift & 3) * inst.ring_index + next;   // madd 0x800a9854
    put_f(block::ring_block(inst.ring_buffer, slot), tab.offset[ShapeMember::kSeed], seed);   // str s8, [x8, x21]
    block::ring_block_flush(inst.ring_buffer, slot);
    uint64_t x = inst.dirty;
    if (next == 0) x = (x & ~kSeedDirtyAllCopies) | member_dirty_bit(ShapeMember::kSeed, 1) | member_dirty_bit(ShapeMember::kSeed, 2);
    else if ((next & 0xff) == 1) x = (x & ~kSeedDirtyAllCopies) | member_dirty_bit(ShapeMember::kSeed, 0) | member_dirty_bit(ShapeMember::kSeed, 2);
    else x = (x & ~kSeedDirtyAllCopies) | (member_dirty_bit(ShapeMember::kSeed, 0) | member_dirty_bit(ShapeMember::kSeed, 1));
    inst.dirty = x;
    inst.flags = (uint16_t)(inst.flags | block::InstanceFlag::kSeedStored);                   // 0x800a98ec
}

// ---- submesh_boxes_world_update 0x800acd20..0x800acf98 --------------------------------------------------------------
// B<n> are the function's blocks (B18 does two boxes an iteration, B20 the odd one: the same operations).

void submesh_boxes_world_update(const ShapeWorldEntry& entry, const MatrixBuffer& mb, int32_t lod) {
    // B0, B1
    WorldBox* boxes = entry.world_boxes;
    if (!boxes) return;
    const ShapeWorldResource* res = entry.resource;
    if (res->skinned != 0) return;
    // B3..B12: the box offset of the LOD, the sum of the earlier LODs' counts (w12, 32 bits)
    const ShapeLodBoxes* lods = res->lods;
    uint32_t off = 0;
    if (lod >= 1)
        for (int32_t j = 0; j < lod; j++) off += lods[j].box_count;
    // B13
    const uint32_t n = lods[(int64_t)lod].box_count;                    // smaddl x8, w2, w10, x8
    if (n == 0) return;
    // B14
    const float* m = mb.matrices + 16 * (uint32_t)res->rigid_matrix;
    WorldBox* out = boxes + (uint32_t)off;                              // mov w13, w12 (zero-extended)
    const ShapeLocalBox* src = res->local_boxes + (int64_t)(int32_t)(off + (uint32_t)lod);   // add w12, w12, w2; smaddl
    // B15..B20
    for (uint32_t j = 0; j < n; j++) {
        const ShapeLocalBox& b = src[j];
        float c[4], e[4];
        for (int i = 0; i < 4; i++) {
            float v = m[i] * b.center[0];                               // fmul v5, v1(col0), v0.s[0]
            v = std::fma(m[4 + i], b.center[1], v);                     // fmla v5, v2(col1), v0.s[1]
            v = std::fma(m[8 + i], b.center[2], v);                     // fmla v5, v3(col2), v0.s[0] (z)
            c[i] = v + m[12 + i];                                       // fadd v0, v5, v4(col3)
            float x = std::fabs(m[i]) * b.half_extent[0];               // fabs v1; fmul v1, v1, v4.s[0] (ex)
            const float y = std::fabs(m[4 + i]) * b.half_extent[1];     // fabs v2; fmul v2, v2, v4.s[0] (ey)
            x = x + y;                                                  // fadd v1, v1, v2
            const float z = std::fabs(m[8 + i]) * b.half_extent[2];     // fabs v2, v3; fmul v2, v2, v4.s[1] (ez)
            e[i] = z + x;                                               // fadd v1, v2, v1
        }
        for (int i = 0; i < 4; i++) {
            out[j].min[i] = c[i] - e[i];                                // fsub v2, v0, v1
            out[j].max[i] = c[i] + e[i];                                // fadd v0, v0, v1
        }
    }
}


// =====================================================================================================================
// Region G (verified, see the header): the unit blocks, 0x800a1c60..0x800a1de0 and its out-of-line blocks, the end 0x8009fa30
// =====================================================================================================================

namespace {

/// A placement member's dirty bits after the current copy was written (0x800a2e9c..0x800a2f64, 0x800a29b4..,
/// 0x800a28e4..): the member stale in the other copies 0..2 and fresh in the current one (copy 3: all three stale)
uint64_t blocks_mark_other_copies(uint64_t d, int member, uint32_t cur) {
    const uint64_t b0 = 1ull << member, b1 = 1ull << (member + 18), b2 = 1ull << (member + 36);
    if (cur == 1) return (d & ~b1) | b0 | b2;
    if (cur == 0) return (d & ~b0) | b1 | b2;
    d |= b0 | b1;
    if (cur == 2) return d & ~b2;
    return d | b2;
}

/// The slot index of copy `copy`'s k-th slot (madd w: k · view_stride + copy when per_view; smaddl by 0x48)
block::ShapeSlot* blocks_slot(const block::ShapeItem& item, uint32_t copy, uint32_t k) {
    const uint32_t i = item.per_view ? copy + k * item.view_stride : copy;
    return shape_slot(item, (int64_t)(int32_t)i);
}

/// One placement member into every slot of the current copy (0x800a2df0.., 0x800a2910.., 0x800a2844..)
void blocks_placement_write(BlocksModel& m, block::ShapeItem& item, BlocksShapeRecord& rec, int member,
                            const uint32_t* words, uint32_t n_words, const BlocksGlobals& g) {
    const uint32_t cur = m.ring & block::RingState::kCopyMask;                 // and w, w8, #3
    const uint64_t off = (uint64_t)g.members.offset[member];                   // ldr w (zero-extended)
    for (uint32_t k = 0; k < item.copy_count; k++) {                           // cmp w24, w8; b.lo
        uint8_t* blk = block::map_shape_slot(blocks_slot(item, cur, k));      // gfx_buffer_map
        std::memcpy(blk + off, words, 4 * n_words);
        block::flush_shape_slot(blocks_slot(item, cur, k), 0, 0x100);          // gfx_buffer_flush_cached
        block::release_shape_slot(blocks_slot(item, cur, k));                  // f_80021a00
    }
    rec.dirty = blocks_mark_other_copies(rec.dirty, member, cur);
}

/// The unit update's default (vfunc +0x320 == g_84ca3160, 0x800a1d2c..0x800a1d54, 0x800a27e8..0x800a2a84)
void blocks_unit_update(BlocksModel& m, const BlocksGlobals& g) {
    const uint32_t ring = m.ring;                                              // w20 (0x800a1d2c)
    if (m.placement_flags & BlocksPlacement::kAny) {
        const int32_t n = m.vtable->shape_count == g.default_shape_count ? (int32_t)m.shape_count
                                                                         : blocks_count_call(m.vtable->shape_count, m);
        for (uint32_t s = 0; n >= 1 && s < (uint32_t)n; s++) {
            block::ShapeItem& item = m.items[s];
            BlocksShapeRecord& rec = m.records[s];
            if (m.placement_flags >> BlocksPlacement::kOffsetBit & 1)
                blocks_placement_write(m, item, rec, ShapeMember::kOffset, m.offset, 3, g);
            if (m.placement_flags >> BlocksPlacement::kTranslationBit & 1)
                blocks_placement_write(m, item, rec, ShapeMember::kTranslation, m.translation, 3, g);
            if (m.placement_flags >> BlocksPlacement::kLodMaskBit & 1) {
                const uint32_t w = m.lod_mask;                                 // ldr w25, [x19, #0x2f8]
                blocks_placement_write(m, item, rec, 8, &w, 1, g);
            }
        }
        m.placement_flags &= BlocksPlacement::kClear;                          // 0x800a2a54
        const uint32_t h = m.ring;
        const uint32_t written = ~(0xffffffffu << (h >> block::RingState::kCountShift & 3));   // mvn (lsl w by < 4)
        m.ring = (uint16_t)((h & 0xffffff8fu) | (written << block::RingState::kWrittenShift));
    }
    blocks_skeleton_palette_write(m.shape_model, ring & block::RingState::kCopyMask);   // f_8002a5a0
    blocks_world_write_units(m.shape_model, ring & block::RingState::kCopyMask);        // shape_world_write_units
}

/// A c4 member's bytes from the other copy's block (src) into the current one's (dst): 0x30 by libc_memmove for
/// member 0, 12 for members 5 and 7, else one word; the offset ldrsw
void blocks_member_copy(uint8_t* dst, const uint8_t* src, int b, const MemberTable& tab) {
    const int64_t o = (int64_t)(int32_t)tab.offset[b];
    if (b == ShapeMember::kWorld) std::memmove(dst + o, src + o, 0x30);
    else std::memcpy(dst + o, src + o, block::kSingleMemberBytes[b]);
}

/// The refresh of one shape's current copy from the other copies, newest first (0x800a20d0..0x800a26d0,
/// 0x800a3ad4..0x800a3c58, 0x800a3288..0x800a3480): each member stale in the current copy and fresh in the other one
/// is copied into every slot of the current copy; the stale bits are cleared on the last slot only
void blocks_shape_refresh(block::ShapeItem& item, BlocksShapeRecord& rec, uint32_t h, const BlocksGlobals& g) {
    const uint32_t cur = h & block::RingState::kCopyMask;                     // x27
    const uint32_t count = h >> block::RingState::kCountShift & 3;            // w23
    const uint32_t sh = (cur << 1) | ((h & 3) << 4);                           // x20: 18 cur
    const uint64_t cur_stale = lsl64(block::kCopyMemberBits, sh);              // x26
    uint64_t d = rec.dirty;
    if (!(cur_stale & d) || count < 2) return;                                 // ccmp w23, #2; b.hs
    const MemberTable& tab = g.members;
    for (uint32_t i = 1;; ) {                                                  // [sp+0x98]
        const uint32_t other = (i > cur ? count : 0u) + (cur - i);             // csel lo; add
        const uint32_t osh = (other + (other << 3)) << 1;                      // w9
        const uint32_t todo = (uint32_t)lsr64(d, sh) & ~(uint32_t)lsr64(d, osh);   // bic w10, w11, w10
        if (todo & block::kCopyMemberBits) {
            uint64_t cb[block::kMemberBitsPerCopy], ob[block::kMemberBitsPerCopy];
            for (int b = 0; b < block::kMemberBitsPerCopy; b++) cb[b] = lsl64(1ull << b, sh), ob[b] = lsl64(1ull << b, osh);
            const uint32_t n = item.copy_count;                                // ldrb w10, [x0, #0xc]
            if (n != 0) {
                int32_t left = (int32_t)n - 1;                                 // [sp+0x178]
                for (uint32_t k = 0;; k++) {                                   // [sp+0x168]
                    const uint8_t* src = block::map_shape_slot(blocks_slot(item, other, k));   // 0x800a226c
                    uint8_t* dst = block::map_shape_slot(blocks_slot(item, cur, k));           // 0x800a228c
                    d = rec.dirty;                                             // ldr x8, [x28]
                    for (int b = 0; b < block::kSingleMemberBits; b++) {
                        if ((d & ob[b]) || !(d & cb[b])) continue;
                        blocks_member_copy(dst, src, b, tab);
                        d = rec.dirty;
                        if (left == 0) rec.dirty = d = d & ~cb[b];
                    }
                    // members 10..17: the eight rows of entry 14 (offset + 0x10 j in 32 bits, sxtw)
                    const bool skip10 = !(d & cb[10]) || (d & ob[10]);         // cset; csinc (0x800a23c8)
                    for (int b = block::kSingleMemberBits; b < block::kMemberBitsPerCopy; b++) {
                        const bool copy = b == block::kSingleMemberBits ? !skip10 : (d & cb[b]) && !(d & ob[b]);
                        if (!copy) continue;
                        const int64_t o = (int64_t)(int32_t)(tab.offset[ShapeMember::kRows] +
                                                             ShapeMember::kRowStride * (uint32_t)(b - block::kSingleMemberBits));
                        uint64_t q[2];
                        std::memcpy(q, src + o, 16);                           // ldp x10, x8
                        std::memcpy(dst + o, q, 16);                           // stp x10, x8
                        d = rec.dirty;
                        if (left == 0) rec.dirty = d = d & ~cb[b];
                    }
                    block::flush_shape_slot(blocks_slot(item, cur, k), 0, 0x100);   // 0x800a2608
                    block::release_shape_slot(blocks_slot(item, cur, k));           // 0x800a2620
                    left--;
                    if (left == -1) break;                                     // cmn w8, #1
                }
                d = rec.dirty;                                                 // 0x800a26c0
            }
            if (!(d & cur_stale)) return;                                      // 0x800a26c8
        }
        i++;                                                                   // 0x800a3b20
        if (i == count) return;
    }
}

}  // namespace

void cull_cpu_shapes_blocks(BlocksModel& m, void* ctx, uint32_t frame_word, const cull::CullView* views, int32_t count,
                            const BlocksGlobals& g, EventRecord& rec) {
    m.frame = frame_word;                                                      // 0x800a1c68
    if (m.state >> BlocksState::kPreUpdateBit & 1) {                           // 0x800a36f0
        blocks_pre_update_call(m.vtable->pre_update, m, ctx);
        m.state &= (uint16_t)~(1u << BlocksState::kPreUpdateBit);
    }
    if (m.vtable->blocks_update != g.default_blocks_update) {
        blocks_update_call(m.vtable->blocks_update, m, ctx, views, count);     // 0x800a277c
    } else {
        const uint32_t cur = m.ring & block::RingState::kCopyMask;             // w22 (0x800a1c8c)
        if (m.instance_set == nullptr) {
            if (m.billboard == block::kBillboardModel && count >= 1) {         // 0x800a3830..
                for (int32_t i = 0; i < count; i++) {
                    const cull::CullView& v = views[i];
                    if (!(m.view_result >> (v.view_index & 31) & 1)) continue; // lsr w8, w8, w1
                    const float(*r)[4] = v.cameras[m.camera_index]->record.view_rows;
                    Mat44 t;                                                   // the zips: columns of the 3x4 rows
                    for (int c = 0; c < 4; c++) t.c[c][0] = r[0][c], t.c[c][1] = r[1][c], t.c[c][2] = r[2][c], t.c[c][3] = 0;
                    // t is built at sp+0x8c0, the event record's place: the record's unwritten words +0x04 and
                    // +0x24 keep t's c[0][1] and c[2][1] (0x800a38b0..0x800a38bc; the rest the event overwrites)
                    std::memcpy(&rec.unk_04, &t.c[0][1], 4);
                    std::memcpy(&rec.unk_24, &t.c[2][1], 4);
                    blocks_world_write_billboard(m.shape_model, v.view_index, t, cur);
                }
            }
            uint32_t lod = 0;                                                  // w8 (0x800a1cb0 / 0x800a38c8)
            for (int32_t i = 0; i < count; i++) {
                const uint32_t idx = views[i].view_index;
                lod |= (uint32_t)m.lod_blocks[((uint64_t)idx << 8) + 0x64] << ((idx << 2) & 31);   // lsl w by w
            }
            const uint32_t s = (g.frame_half & 1) << 4;                        // ubfiz w11, w9, #4, #1
            const uint32_t mask = 0xffffu << s;
            lod <<= s;
            if ((mask & m.lod_mask) != lod) {                                  // 0x800a2c1c
                m.lod_mask = (m.lod_mask & ~mask) | (lod & mask);
                m.placement_flags |= 1u << BlocksPlacement::kLodMaskBit;
            }
            if (m.vtable->unit_update == g.default_unit_update) blocks_unit_update(m, g);
            else blocks_unit_update_call(m.vtable->unit_update, m);            // 0x800a38d4
        }
        // 0x800a1d58: the shapes' instance lists and copy refresh
        uint32_t h = m.ring;
        if (h >> (4u | (h & 3)) & 1) {
            m.ring = (uint16_t)(h & ~(0x10u << cur));
            const int32_t n = m.vtable->shape_count == g.default_shape_count ? (int32_t)m.shape_count
                                                                             : blocks_count_call(m.vtable->shape_count, m);
            for (uint32_t s = 0; n >= 1 && s < (uint32_t)n; s++) {
                void* shape = m.shapes[s];
                BlocksShapeRecord& rec = m.records[s];
                uint32_t pending = rec.pending;                                // ldrb w9, [x20, #8]!
                const uint32_t bit = 1u << cur;                                // w24
                if (shape != nullptr && (pending & bit)) {
                    blocks_shape_list_build(shape, cur);                       // 0x800a2d9c
                    pending = rec.pending & (bit ^ 0xffu);
                    rec.pending = (uint8_t)pending;
                }
                h = m.ring;                                                    // 0x800a20a8
                m.ring = (uint16_t)(((pending & 7u) << 4) | h);
                blocks_shape_refresh(m.items[s], rec, h, g);
            }
        }
        // 0x800a1d6c: the materials' c5 copies
        h = m.ring;
        if (h >> ((h & 3) + 7) & 1) {
            m.ring = (uint16_t)(h & ~(0x80u << cur));
            const int32_t n = m.vtable->material_count == g.default_material_count
                                  ? (int32_t)m.material_count
                                  : blocks_count_call(m.vtable->material_count, m);
            for (uint32_t i = 0; n >= 1 && i < (uint32_t)n; i++) {
                void* mat = m.material_ptrs ? m.material_ptrs[i] : m.materials + 0x80ull * i;
                blocks_material_copy_write(mat, cur);                          // 0x800a2728
            }
        }
    }
    // 0x800a1d80: the model event (kind 5)
    if (m.state >> BlocksState::kEventBit & 1) {
        if (blocks_event_has_listeners(m.event_has_listeners, m) & 1) {
            rec.kind = (EventKind)5u;
            rec.model = &m;
            rec.instance = nullptr;
            rec.unk_18 = 0;
            rec.unk_20 = -1;
            rec.unk_28 = rec.unk_30 = rec.unk_38 = rec.unk_40 = 0;
            blocks_event_invoke(m.event_invoke, m, &rec);
        }
    }
    m.state &= BlocksState::kEndClear;                                         // 0x8009fa30
}


}  // namespace hr::port::render
