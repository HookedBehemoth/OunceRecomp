// The c4 shape block writers: see shape_block.h.
#include "port/shape_block.h"

#include <cmath>
#include <cstring>

namespace hr::port {

namespace {

/// The ring step the code inlines: ((r & 3) + 1) mod ((r >> 2) & 3), udiv by 0 giving 0 (so the sum itself)
uint32_t ring_next(uint32_t r) {
    const uint32_t n = r >> 2 & 3, c = (r & 3) + 1;
    const uint32_t q = n ? c / n : 0;
    return c - q * n;
}

void put_f(uint8_t* blk, uint32_t off, float v) { std::memcpy(blk + off, &v, 4); }

}  // namespace

ShpSlotRecord* shp_slot(const ShpShapeItem& item, int64_t i) {
    return reinterpret_cast<ShpSlotRecord*>(reinterpret_cast<uintptr_t>(item.q20_slots) + (uintptr_t)(i * 0x48));
}

// f_814e86b0 0x814e86b0..0x814e8794
void shape_world_block_write(ShpShapeItem& item, uint32_t view, const ShpMat44& m, uint32_t copy) {
    if (item.b0e_enabled == 0) return;                                                     // 0x814e86b4
    ShpSlotRecord* rec = nullptr;
    if ((uint8_t)item.w08_flags & 1) {                                                     // 0x814e86d8 (ldrb +8)
        int32_t idx;
        if (item.b0d_per_view) idx = (int32_t)(view * item.b0f_view_stride + copy);        // madd w
        else idx = (int32_t)copy;
        rec = item.q20_slots == nullptr ? nullptr : shp_slot(item, idx);                   // csel 0x814e8714
    }
    uint8_t* blk = hook_shp_slot_map(rec);                                                 // f_800a8df0
    // the rows of the 4x4 column-major matrix: row r = (c0[r], c1[r], c2[r], c3[r])         zip 0x814e8728..
    const uint32_t i30 = item.q00_res->b5a;                                                // 0x814e873c
    std::memcpy(blk + 0x30, &i30, 4);
    float rows[12];
    for (int r = 0; r < 3; r++)
        for (int j = 0; j < 4; j++) rows[4 * r + j] = m.c[j][r];
    std::memcpy(blk + 0x00, rows, 0x30);                                                   // stp q3, q2; str q0
    // +0x40: the staging (the world offset), size sbfx([+0x58], 0, 34) & ~3                  0x814e875c
    const int64_t sz = (int64_t)(item.q58_size << 30) >> 30;
    std::memcpy(blk + 0x40, item.q50_staging, (size_t)((uint64_t)sz & ~3ull));
    hook_shp_slot_flush(rec, 0, 0x100);                                                    // f_800a9510
    hook_shp_slot_release(rec);                                                            // f_80021a00
}

// f_8009ba60 0x8009ba60..0x8009bb44
void shape_world_write_units(ShpModel& model, uint32_t copy) {
    if (model.h1c_count == 0) return;
    const ShpMat44* world = model.q20_skel->q20_world;                                     // 0x8009ba9c
    for (uint64_t s = 0; s < model.h1c_count; s++) {                                       // h[+0x1c] reread
        ShpShapeItem& item = model.q28_items[s];
        const ShpShapeRes* res = item.q00_res;
        const bool gate = res->b5a == 0 || (model.b78 & 1);                                // 0x8009bac8 / 0x8009bad0
        if (gate && item.b0d_per_view == 0)                                                // 0x8009bad8
            shape_world_block_write(item, 0, world[res->h54_bone], copy);                  // 0x8009bb10
        if ((0xcu & ~item.w08_flags) == 0) hook_shape_weights_write(&item, copy);          // bics 0x8009bae4
    }
}

// f_8009b8a0 0x8009b8a0..0x8009ba58
void shape_world_write_billboard(ShpModel& model, uint32_t view, const ShpMat44& v, uint32_t copy) {
    if (model.b19_billboard != 1) return;                                                  // 0x8009b8a8
    if (model.h1c_count == 0) return;
    const ShpMat44* world = model.q20_skel->q20_world;                                     // 0x8009b8f8
    int32_t cached = -1;                                                                   // w28
    ShpMat44 a;                                                                            // sp+0x40
    for (uint64_t s = 0; s < model.h1c_count; s++) {
        ShpShapeItem& item = model.q28_items[s];
        const ShpShapeRes* res = item.q00_res;
        if (res->b5a != 0 && !(model.b78 & 1)) continue;                                   // 0x8009b984 / 0x8009b98c
        if (item.b0d_per_view == 0) continue;                                              // 0x8009b994
        const uint32_t bone = res->h54_bone;                                               // w23
        const ShpSkeleton& skel = *model.q20_skel;                                         // [x22+0x20] reread
        const ShpBone& b = skel.q10_bones[bone];
        if ((b.h2e_flags & 7) == 0) {                                                      // ldrb +0x2e, tst #7
            shape_world_block_write(item, view, world[bone], copy);                        // 0x8009b9f8
            continue;
        }
        const uint32_t parent = b.h28_parent;                                              // w24
        if (parent == 0xffff) {                                                            // 0x8009b9c4
            if (cached != (int32_t)bone) {
                billboard_matrix(skel, a, v, (int32_t)bone, 1);                            // 0x8009ba20
                cached = (int32_t)bone;
            }
            shape_world_block_write(item, view, a, copy);                                  // 0x8009ba2c
            continue;
        }
        if (cached != (int32_t)parent) {                                                   // 0x8009b9cc
            billboard_matrix(skel, a, v, (int32_t)parent, 0);                              // 0x8009b9e8
            cached = (int32_t)parent;
        }
        // M = A W[bone] (fmul, fmla, fmla; + A.c3 for column 3)                             0x8009b900..0x8009b950
        const ShpMat44& w = world[bone];
        ShpMat44 m;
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

// f_800a87a0 0x800a87a0..0x800a898c
void shape_unit_seed_write(float s0, ShpUnit& unit, const ShpMemberTable& tab) {
    const int32_t count = unit.count_is_default ? (int32_t)unit.hf4_count : unit.count_vfunc;   // vtable +0x1e8
    if (count >= 1) {
        for (uint32_t s = 0; s != (uint32_t)count; s++) {
            ShpShapeItem& item = unit.q100_items[s];
            uint64_t& dirty = unit.q160_dirty[2 * s];
            const uint32_t next = ring_next((uint8_t)unit.h14_ring);                          // ldrb +0x14
            if (item.b0c_copies) {
                const uint32_t off = tab.off[2];                                              // [table]+0x1c
                for (uint32_t c = 0; c < item.b0c_copies; c++) {
                    const int32_t slot = item.b0d_per_view ? (int32_t)(c * item.b0f_view_stride + next)
                                                           : (int32_t)next;
                    put_f(hook_shp_slot_map(shp_slot(item, slot)), off, s0);                 // 0x800a8860
                    hook_shp_slot_flush(shp_slot(item, slot), 0, 0x100);
                    hook_shp_slot_release(shp_slot(item, slot));
                }
            }
            const uint64_t mask = 0xffffffbfffeffffbull;   // bits 2, 20, 38 (member 2 in copies 0, 1, 2)
            uint64_t x = dirty;
            if (next == 1) x = (x & mask) | 4 | 0x4000000000ull;
            else if ((next & 0xff) == 0) x = (x & mask) | 0x100000 | 0x4000000000ull;
            else x = (x & mask) | 0x100004;
            dirty = x;
        }
    }
    // the written mask: bits 4.. = one per copy                                               0x800a88fc
    const uint32_t h = unit.h14_ring;
    unit.h14_ring = (uint16_t)((h & 0xffffff8fu) | ~(0xffffffffu << (h >> 2 & 3)) << 4);
}

// model_world_matrix_set_full 0x80828170..0x80829550
void model_world_matrix_set_full(float s0, ShpInstance& inst, const float* center, const float* a, uint32_t w3,
                                 const ShpMemberTable& tab) {
    float local[12];
    float* R = inst.q20_mat ? inst.q20_mat : local;                                           // csel 0x808281b0
    const float* r = inst.f30_rows;
    const float* sc = inst.f60_scale;
    R[0] = r[0] * sc[0];
    R[1] = r[1] * sc[1];
    R[2] = r[2] * sc[2];
    R[4] = r[4] * sc[0];
    R[5] = r[5] * sc[1];
    R[6] = r[6] * sc[2];
    R[8] = r[8] * sc[0];
    R[9] = r[9] * sc[1];
    R[10] = r[10] * sc[2];
    R[3] = r[3];
    R[7] = r[7];
    R[11] = r[11];
    uint32_t h86 = inst.h86_flags;                                                            // 0x80828250
    float* sph = inst.q90_spheres + (((h86 >> 2) & 0x80) / 4);
    if (h86 & 0x400) {
        std::memcpy(sph, inst.q28_sphere, 16);                                                // 0x80828e24
    } else {
        // the world sphere: R c + t, radius s0 max(scale)                                     0x80828258..0x808282e0
        for (int k = 0; k < 3; k++) {
            float t = R[4 * k + 1] * center[1];
            t = std::fma(R[4 * k + 0], center[0], t);
            t = std::fma(R[4 * k + 2], center[2], t);
            sph[k] = R[4 * k + 3] + t;
        }
        const float sx = sc[0], sy = sc[1], sz = sc[2];
        const float m_xz = sx > sz ? sx : sz;
        const float m_yz = sy > sz ? sy : sz;
        const float m = sx > sy ? m_xz : m_yz;
        sph[3] = s0 * m;
    }
    if (w3 & 1) {                                                                             // 0x808282e4
        R[11] = 0.0f;
        R[7] = 0.0f;
        R[3] = 0.0f;
        h86 = inst.h86_flags | 0x100;
    } else {
        h86 = inst.h86_flags & 0xfffffeffu;
    }
    inst.h86_flags = (uint16_t)h86;
    // R = R A: row k = R[k].x A0 + R[k].y A1 + R[k].z A2, then (0, 0, 0, R[k].w) +            0x80828300..0x80828354
    float P[12];
    for (int k = 0; k < 3; k++) {
        for (int l = 0; l < 4; l++) {
            float p = a[l] * R[4 * k + 0];
            p = std::fma(a[4 + l], R[4 * k + 1], p);
            p = std::fma(a[8 + l], R[4 * k + 2], p);
            P[4 * k + l] = (l == 3 ? R[4 * k + 3] : 0.0f) + p;
        }
    }
    std::memcpy(R, P, sizeof P);
    const uint32_t f = inst.h86_flags;
    inst.h86_flags = (uint16_t)(f & 0xfffffffdu);                                             // 0x80828360
    // the ring step                                                                           0x80828364..0x8082839c
    const uint32_t h88 = inst.h88_ring;
    const uint64_t base = (uint64_t)(h88 >> 2 & 3) * inst.h84_index;                          // umull x13
    const uint32_t next = ring_next(h88);
    inst.h88_ring = (uint16_t)((h88 & 0xfffc) | next);
    if (f & 0x80) {
        // identity: member 0 = g_84c9dee0, members 5 and 7 = g_84c9ddc0                         0x80828e30
        static const float identity[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};   // [g_84c9dee0] = 0x83f04fc4
        static const float zero[3] = {0, 0, 0};                                   // [g_84c9ddc0] = 0x83f04f90
        ShpRingCtx ctx{inst.q10_buf, base, &inst.q78_dirty, &inst.h88_ring};
        hook_shp_ring_member_mat(ctx, 0, identity, next);
        hook_shp_ring_member_vec3(ctx, 5, zero, inst.h88_ring & 3u);
        hook_shp_ring_member_vec3(ctx, 7, zero, inst.h88_ring & 3u);
    } else {
        // member 0 = R                                                                         0x80828408
        const uint32_t s0slot = (uint32_t)(base + next);
        std::memmove(hook_shp_ring_block(inst.q10_buf, s0slot) + tab.off[0], R, 0x30);
        hook_shp_ring_flush(inst.q10_buf, s0slot);
        uint64_t x = inst.q78_dirty;                                                          // 0x80828464
        if (next == 0) x = (x & 0xffffffeffffbfffeull) | 0x40000 | 0x1000000000ull;
        else if ((next & 0xff) == 1) x = (x & 0xffffffeffffbfffeull) | 1 | 0x1000000000ull;
        else x = (x & 0xffffffefffffffffull) | 0x40001;                                       // 0x808290f0
        inst.q78_dirty = x;
        // member 5: the unscaled translation with +0x86 bit 8, else 0                          0x80828498
        const uint32_t cur5 = inst.h88_ring & 3u;
        const uint32_t s5 = (uint32_t)(base + cur5);
        uint8_t* blk5 = hook_shp_ring_block(inst.q10_buf, s5);
        if (inst.h86_flags & 0x100) {
            put_f(blk5, tab.off[5] + 0, r[3]);                                                // +0x3c, +0x4c, +0x5c
            put_f(blk5, tab.off[5] + 4, r[7]);
            put_f(blk5, tab.off[5] + 8, r[11]);
        } else {
            const uint32_t z = 0;
            const uint64_t zz = 0;
            std::memcpy(blk5 + tab.off[5] + 8, &z, 4);                                        // str wzr, [x8, #8]
            std::memcpy(blk5 + tab.off[5] + 0, &zz, 8);                                       // str xzr, [x8]
        }
        hook_shp_ring_flush(inst.q10_buf, s5);
        x = inst.q78_dirty;
        if (cur5 == 0) x = ((x & ~0x20ull) | 0x800000) | 0x20000000000ull;
        else if (cur5 == 1) x = ((x & ~0x800000ull) | 0x20) | 0x20000000000ull;
        else {
            x |= 0x800020;
            if (cur5 == 2) x &= ~0x20000000000ull;
            else x |= 0x20000000000ull;
        }
        inst.q78_dirty = x;
        // member 7 = R's translation (after the product)                                       0x80828584
        const uint32_t cur7 = inst.h88_ring & 3u;
        const uint32_t s7 = (uint32_t)(base + cur7);
        uint8_t* blk7 = hook_shp_ring_block(inst.q10_buf, s7);
        put_f(blk7, tab.off[7] + 0, R[3]);
        put_f(blk7, tab.off[7] + 4, R[7]);
        put_f(blk7, tab.off[7] + 8, R[11]);
        hook_shp_ring_flush(inst.q10_buf, s7);
        x = inst.q78_dirty;
        if (cur7 == 0) x = ((x & ~0x80ull) | 0x2000000) | 0x80000000000ull;
        else if (cur7 == 1) x = ((x & ~0x2000000ull) | 0x80) | 0x80000000000ull;
        else {
            x |= 0x2000080;
            if (cur7 == 2) x &= ~0x80000000000ull;
            else x |= 0x80000000000ull;
        }
        inst.q78_dirty = x;
    }
    // the spread into the other copies                                                        0x80828650
    const uint32_t h = inst.h88_ring;
    const uint32_t cur = h & 3;
    const uint32_t shift = (cur << 1) | (cur << 4);   // lsl #1, bfi #4, #2: 18 cur
    if ((0x3ffffull << shift) & inst.q78_dirty) {
        if ((h >> 2 & 3) >= 2) hook_shp_instance_dirty_spread(inst, tab);                     // 0x8082881c
    }
    inst.h86_flags = (uint16_t)(inst.h86_flags & 0xffffffefu);                                // 0x80828680
}

// shape_block_lod_seed_write 0x800a9540: the +0x34 store (0x800a95d8, 0x800a97c4..0x800a9904, 0x800ab350, 0x800abeac)
void shape_instance_seed_store(ShpInstance& inst, const ShpMemberTable& tab) {
    const float seed = (float)inst.slot_w08_hash * 0x1p-32f;                                  // ucvtf s, fmul 0x2f800000
    const uint32_t h88 = inst.h88_ring;
    const uint32_t next = ring_next(h88);
    const uint32_t slot = (h88 >> 2 & 3) * inst.h84_index + next;                             // madd 0x800a9854
    put_f(hook_shp_ring_block(inst.q10_buf, slot), tab.off[2], seed);                         // str s8, [x8, x21]
    hook_shp_ring_flush(inst.q10_buf, slot);
    const uint64_t mask = 0xffffffbfffeffffbull;
    uint64_t x = inst.q78_dirty;
    if (next == 0) x = (x & mask) | 0x100000 | 0x4000000000ull;
    else if ((next & 0xff) == 1) x = (x & mask) | 4 | 0x4000000000ull;
    else x = (x & mask) | 0x100004;
    inst.q78_dirty = x;
    inst.h86_flags = (uint16_t)(inst.h86_flags | 0x10);                                       // 0x800a98ec
}

}  // namespace hr::port
