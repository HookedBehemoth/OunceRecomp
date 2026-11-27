// Verified against shape_block_lod_seed_write 0x800a9540..0x800ac064 by line on 2026-11-27: 0 deviations fixed; the
// overview is in block/lod_seed_write.h.
#include "port/block/lod_seed_write.h"

#include <atomic>
#include <cstring>

#include "port/render/cull_cpu_shapes.h"

namespace hr::port::block {

namespace {

uint32_t bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
float from_bits(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }

// The three dirty bits of member 14 row `row` (member_dirty_bit(10 + row, copy))
uint64_t row_bit(int row, int copy) { return member_dirty_bit(kSingleMemberBits + row, copy); }
uint64_t row_bits_all(int row) { return row_bit(row, 0) | row_bit(row, 1) | row_bit(row, 2); }

// The instance ring's dirty update (0x800a99dc..0x800a9a08 and its five siblings): the row stale in the two copies
// other than `next` (next 2 and above: copies 0 and 1)
uint64_t instance_row_dirty(uint64_t x, int row, uint32_t next) {
    x &= ~row_bits_all(row);
    if (next == 0) return x | row_bit(row, 1) | row_bit(row, 2);
    if ((next & 0xff) == 1) return x | row_bit(row, 0) | row_bit(row, 2);
    return x | row_bit(row, 0) | row_bit(row, 1);
}

// The unit shapes' dirty update (0x800aa1e0..0x800aa1fc, B for 1 / 2 / else): stale in every copy but `next`
// (next 3 and above: all three)
uint64_t unit_row_dirty(uint64_t x, int row, uint32_t next) {
    if (next == 0) return (x & ~(row_bit(row, 0) | row_bit(row, 1))) | row_bit(row, 1) | row_bit(row, 2);
    if (next == 1) return (x & ~(row_bit(row, 0) | row_bit(row, 1))) | row_bit(row, 0) | row_bit(row, 2);
    if (next == 2) return (x | row_bit(row, 0) | row_bit(row, 1)) & ~row_bit(row, 2);
    return x | row_bits_all(row);
}

// The unit ring's written mask (0x800aa208 / 0x800aa230): bits 4..6 = one per copy of the count
uint16_t ring_written(uint32_t h) {
    constexpr uint32_t kWrittenMask = 7u << RingState::kWrittenShift;
    return (uint16_t)((h & ~kWrittenMask & 0xffff) |
                      ~(0xffffffffu << (h >> RingState::kCountShift & 3)) << RingState::kWrittenShift);
}

int32_t unit_shape_count(const ShapeUnit& u) {
    return u.count_is_default ? (int32_t)u.shape_count : u.count_vfunc;     // vtable +0x1e8 vs [g_84ca30f8]
}

// One row into the instance's next ring copy (e.g. 0x800a98f4..0x800a9a0c)
void instance_row_write(ShapeInstance& inst, const MemberTable& tab, int row, const uint32_t w[4]) {
    const uint32_t h88 = inst.ring;
    const uint32_t next = ring_next(h88);
    const uint32_t slot = (h88 >> RingState::kCountShift & 3) * inst.ring_index + next;    // madd w19, w8, w19, w20
    uint8_t* blk = ring_block(inst.ring_buffer, slot);
    std::memcpy(blk + (uint32_t)(tab.offset[ShapeMember::kRows] + ShapeMember::kRowStride * row), w, 16);
    ring_block_flush(inst.ring_buffer, slot);
    inst.dirty = instance_row_dirty(inst.dirty, row, next);
    inst.flags = (uint16_t)(inst.flags | InstanceFlag::kSeedStored);                         // orr w8, w8, #0x10
}

// One row into every shape of the unit (e.g. 0x800aa0d8..0x800aa24c)
void unit_row_write(ShapeUnit& unit, const MemberTable& tab, int row, const uint32_t w[4]) {
    const int32_t count = unit_shape_count(unit);
    uint32_t h = unit.ring;                                                                   // count < 1: the ring as is
    if (count >= 1) {                                                                         // cmp w0, #1; b.lt
        uint32_t r = (uint8_t)unit.ring;                                                      // ldrb +0x14
        const uint32_t off = tab.offset[ShapeMember::kRows] + ShapeMember::kRowStride * row;  // add w23, w8, #0x10 k
        for (uint32_t s = 0; s != (uint32_t)count; s++) {
            ShapeItem& item = unit.items[s];                                                  // madd x28, x22, #0x70
            const uint32_t next = ring_next(r);
            if (item.copy_count) {
                for (uint32_t c = 0; c < item.copy_count; c++) {
                    const int32_t slot = item.per_view ? (int32_t)(c * item.view_stride + next) : (int32_t)next;
                    std::memcpy(map_shape_slot(shape_slot(item, slot)) + off, w, 16);         // smaddl; gfx_buffer_map
                    flush_shape_slot(shape_slot(item, slot), 0, 0x100);
                    release_shape_slot(shape_slot(item, slot));
                }
            }
            unit.dirty[2 * s] = unit_row_dirty(unit.dirty[2 * s], row, next);
            h = ring_written(unit.ring);
            unit.ring = (uint16_t)h;
            r = h & 0xff;
        }
    }
    unit.ring = ring_written(h);                                                              // 0x800aa230
}

void row_words(uint32_t w[4], float a, float b, float c, float d) {
    w[0] = bits(a); w[1] = bits(b); w[2] = bits(c); w[3] = bits(d);
}

}  // namespace

void shape_block_lod_seed_write(LodSeedList& list, const MemberTable& tab) {
    if (list.count == 0) return;                                                              // ldrsw; cbz w8
    LodSeedEntry* const end = list.entries + (int64_t)list.count;                             // add x8, x25, x8, lsl #5
    for (LodSeedEntry* e = list.entries; e != end; e++) {
        ShapeInstance& inst = *e->inst;                                                       // x22
        LodSeedPlacement& p = *e->placement;                                                  // x19
        // 0x800a95a8..0x800a95d4, 0x800aaf2c..0x800aaf60: the box
        float hi[3], lo[3];
        bool from_radius = p.bounds == nullptr;
        if (!from_radius) {
            const LodSeedBounds& b = *p.bounds;
            for (int i = 0; i < 3; i++) { hi[i] = b.box_max[i]; lo[i] = b.box_min[i]; }        // ldp s8..s14
            from_radius = lo[0] == 0.0f && lo[1] == 0.0f && lo[2] == 0.0f &&                  // fcmp #0.0, b.ne
                          hi[0] == 0.0f && hi[1] == 0.0f && hi[2] == 0.0f;
        }
        if (from_radius) {
            const float r = inst.sphere[3];                                                   // [[x22+0x28]+0xc]
            for (int i = 0; i < 3; i++) { hi[i] = r; lo[i] = -r; }                            // fneg
        }
        // 0x800a95e4..0x800a967c: the four instance parameters (words)
        uint32_t gip[4];
        gip[0] = param::byml_dict_float_or_one(p.params, "GameModelController_GeneralInstanceParam0");   // sp+0x44
        gip[1] = param::byml_dict_float_or_one(p.params, "GameModelController_GeneralInstanceParam1");   // sp+0x38
        gip[2] = param::byml_dict_float_or_one(p.params, "GameModelController_GeneralInstanceParam2");   // sp+0x30
        gip[3] = param::byml_dict_float_or_one(p.params, "GameModelController_GeneralInstanceParam3");   // sp+0x2c
        // 0x800a967c..0x800a9778
        LodSeedUnit* unit = lod_seed_unit(p);                                                 // x26
        // 0x800a977c..0x800a97c0
        const uint32_t max_level_scale =
            param::byml_dict_float_or_one(p.params, "GameModelController_LodMaxLevelDistScale");   // w27
        const uint32_t start_coef = param::byml_dict_float_or_one(p.params, "GameModelController_LodStartDistCoef");  // w19
        // 0x800a97c4..0x800a97cc: the seed (ucvtf, fmul by [sp+0x1c] = 2^-32)
        const float seed = (float)inst.placement_hash * 0x1p-32f;
        // 0x800a97d0..0x800a97ec
        float fog = 0.0f;                                                                     // movi d15
        bool to_instance = true;
        if (unit) {
            model::UnitInfoLod& q = *unit->info;
            if (q.flags >> model::LodInfoFlag::kWaterFogTypeBit & 1) {                        // ldrb +0x8a; tbnz #2
                int32_t v = 0;                                                                // stur wzr
                param::byml_try_get_int(p.params, &v, "WaterFogType");
                fog = (float)v;                                                               // scvtf
            }
            q.lod_start_dist_coef = from_bits(start_coef);                                    // stp w19, w27, [x20, #0x40]
            q.lod_max_level_dist_scale = from_bits(max_level_scale);
            to_instance = unit->has_instance_set;                                             // cbz [x26+0x48]
        }
        // the rows, in the code's order (row 1 max: fcsel gt, gt, then gt on x vs y)
        const float sx = inst.scale[0], sy = inst.scale[1], sz = inst.scale[2];
        const float mxz = sx > sz ? sx : sz, myz = sy > sz ? sy : sz;
        const float smax = sx > sy ? mxz : myz;
        uint32_t r1[4], r2[4], r3[4], r5[4], r6[4];
        row_words(r1, sx, sy, sz, smax);
        row_words(r2, lo[0], lo[1], lo[2], 0.0f);
        row_words(r3, hi[0], hi[1], hi[2], 0.0f);
        r5[0] = p.row5[0]; r5[1] = p.row5[1]; r5[2] = p.row5[2]; r5[3] = bits(fog);
        r6[0] = e->word_18; r6[1] = 0; r6[2] = 0; r6[3] = 0;
        if (to_instance) {
            // 0x800a97f4..0x800a9f40
            render::shape_instance_seed_store(inst, tab);                                     // ..0x800a9904
            instance_row_write(inst, tab, 1, r1);                                             // ..0x800a9a0c
            instance_row_write(inst, tab, 2, r2);                                             // ..0x800a9b10
            instance_row_write(inst, tab, 3, r3);                                             // ..0x800a9c14
            instance_row_write(inst, tab, 7, gip);                                            // ..0x800a9d24
            instance_row_write(inst, tab, 5, r5);                                             // ..0x800a9e30
            instance_row_write(inst, tab, 6, r6);                                             // ..0x800a9f38
        } else {
            // 0x800a9f84..0x800aa94c
            ShapeUnit& u = unit->shapes;
            render::shape_unit_seed_write(seed, u, tab);                                      // ..0x800aa0d4
            unit_row_write(u, tab, 1, r1);
            unit_row_write(u, tab, 2, r2);
            unit_row_write(u, tab, 3, r3);
            unit_row_write(u, tab, 7, gip);
            unit_row_write(u, tab, 5, r5);
            unit_row_write(u, tab, 6, r6);
        }
        // 0x800a9f44..0x800a9f5c: cas loop
        std::atomic_ref<uint32_t>(p.flags).fetch_or(kLodSeedWritten);
    }
}

}  // namespace hr::port::block
