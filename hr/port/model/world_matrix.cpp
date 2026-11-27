// An instance's world matrix set in full (model_world_matrix_set_full 0x80828170); the overview is in
// model/world_matrix.h.
#include "port/model/world_matrix.h"

#include <cmath>
#include <cstring>

namespace hr::port::model {

namespace {

void put_f(uint8_t* blk, uint32_t off, float v) { std::memcpy(blk + off, &v, 4); }

/// lsl / lsr x by a register: the amount taken mod 64
uint64_t lsl64(uint64_t v, uint32_t n) { return v << (n & 63); }
uint64_t lsr64(uint64_t v, uint32_t n) { return v >> (n & 63); }

/// A member table offset as the refresh loads it (ldrsw)
int64_t member_offset(const MemberTable& tab, int entry) { return (int64_t)(int32_t)tab.offset[entry]; }

namespace InstanceFlag = block::InstanceFlag;
namespace ShapeMember = block::ShapeMember;
using block::member_dirty_bit;

constexpr int kSecondSphereBit = 9;   // InstanceFlag::kSecondSphere
/// The world member dirty in all three copies
constexpr uint64_t kWorldDirtyAllCopies = member_dirty_bit(ShapeMember::kWorld, 0) |
                                          member_dirty_bit(ShapeMember::kWorld, 1) |
                                          member_dirty_bit(ShapeMember::kWorld, 2);

}  // namespace

// model_world_matrix_set_full 0x80828170..0x80829550
void model_world_matrix_set_full(float s0, ShapeInstance& inst, const float* center, const float* a, uint32_t w3,
                                 const MemberTable& tab) {
    float local[12];
    float* R = inst.world_out ? inst.world_out : local;                                           // csel 0x808281b0
    const float* r = inst.rows;
    const float* sc = inst.scale;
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
    uint32_t h86 = inst.flags;                                                            // 0x80828250
    float* sph = inst.spheres_out + (((h86 >> 2) & (1u << (kSecondSphereBit - 2))) / 4);   // the second: +0x80 bytes
    if (h86 & InstanceFlag::kKeepSphere) {
        std::memcpy(sph, inst.sphere, 16);                                                // 0x80828e24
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
        h86 = inst.flags | InstanceFlag::kSplitOffset;
    } else {
        h86 = inst.flags & ~InstanceFlag::kSplitOffset;
    }
    inst.flags = (uint16_t)h86;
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
    const uint32_t f = inst.flags;
    inst.flags = (uint16_t)(f & ~InstanceFlag::kWorldPending);                                             // 0x80828360
    // the ring step                                                                           0x80828364..0x8082839c
    const uint32_t h88 = inst.ring;
    const uint64_t base = (uint64_t)(h88 >> block::RingState::kCountShift & 3) * inst.ring_index;                          // umull x13
    const uint32_t next = block::ring_next(h88);
    inst.ring = (uint16_t)((h88 & (0xffff & ~block::RingState::kCopyMask)) | next);
    if (f & InstanceFlag::kIdentity) {
        // identity: member 0 = g_84c9dee0, members 5 and 7 = g_84c9ddc0                         0x80828e30
        static const float identity[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};   // [g_84c9dee0] = 0x83f04fc4
        static const float zero[3] = {0, 0, 0};                                   // [g_84c9ddc0] = 0x83f04f90
        RingContext ctx{inst.ring_buffer, base, &inst.dirty, &inst.ring};
        ring_member_write_mat34(ctx, ShapeMember::kWorld, identity, next);
        ring_member_write_vec3(ctx, ShapeMember::kOffset, zero, inst.ring & block::RingState::kCopyMask);
        ring_member_write_vec3(ctx, ShapeMember::kTranslation, zero, inst.ring & block::RingState::kCopyMask);
    } else {
        // member 0 = R                                                                         0x80828408
        const uint32_t s0slot = (uint32_t)(base + next);
        std::memmove(block::ring_block(inst.ring_buffer, s0slot) + tab.offset[ShapeMember::kWorld], R, 0x30);
        block::ring_block_flush(inst.ring_buffer, s0slot);
        uint64_t x = inst.dirty;                                                          // 0x80828464
        if (next == 0) x = (x & ~kWorldDirtyAllCopies) | member_dirty_bit(ShapeMember::kWorld, 1) | member_dirty_bit(ShapeMember::kWorld, 2);
        else if ((next & 0xff) == 1) x = (x & ~kWorldDirtyAllCopies) | member_dirty_bit(ShapeMember::kWorld, 0) | member_dirty_bit(ShapeMember::kWorld, 2);
        else x = (x & ~member_dirty_bit(ShapeMember::kWorld, 2)) | (member_dirty_bit(ShapeMember::kWorld, 0) | member_dirty_bit(ShapeMember::kWorld, 1));                                      // 0x808290f0
        inst.dirty = x;
        // member 5: the unscaled translation with +0x86 bit 8, else 0                          0x80828498
        const uint32_t cur5 = inst.ring & block::RingState::kCopyMask;
        const uint32_t s5 = (uint32_t)(base + cur5);
        uint8_t* blk5 = block::ring_block(inst.ring_buffer, s5);
        if (inst.flags & InstanceFlag::kSplitOffset) {
            put_f(blk5, tab.offset[ShapeMember::kOffset] + 0, r[3]);                                                // +0x3c, +0x4c, +0x5c
            put_f(blk5, tab.offset[ShapeMember::kOffset] + 4, r[7]);
            put_f(blk5, tab.offset[ShapeMember::kOffset] + 8, r[11]);
        } else {
            const uint32_t z = 0;
            const uint64_t zz = 0;
            std::memcpy(blk5 + tab.offset[ShapeMember::kOffset] + 8, &z, 4);                                        // str wzr, [x8, #8]
            std::memcpy(blk5 + tab.offset[ShapeMember::kOffset] + 0, &zz, 8);                                       // str xzr, [x8]
        }
        block::ring_block_flush(inst.ring_buffer, s5);
        x = inst.dirty;
        if (cur5 == 0) x = ((x & ~member_dirty_bit(ShapeMember::kOffset, 0)) | member_dirty_bit(ShapeMember::kOffset, 1)) | member_dirty_bit(ShapeMember::kOffset, 2);
        else if (cur5 == 1) x = ((x & ~member_dirty_bit(ShapeMember::kOffset, 1)) | member_dirty_bit(ShapeMember::kOffset, 0)) | member_dirty_bit(ShapeMember::kOffset, 2);
        else {
            x |= member_dirty_bit(ShapeMember::kOffset, 0) | member_dirty_bit(ShapeMember::kOffset, 1);
            if (cur5 == 2) x &= ~member_dirty_bit(ShapeMember::kOffset, 2);
            else x |= member_dirty_bit(ShapeMember::kOffset, 2);
        }
        inst.dirty = x;
        // member 7 = R's translation (after the product)                                       0x80828584
        const uint32_t cur7 = inst.ring & block::RingState::kCopyMask;
        const uint32_t s7 = (uint32_t)(base + cur7);
        uint8_t* blk7 = block::ring_block(inst.ring_buffer, s7);
        put_f(blk7, tab.offset[ShapeMember::kTranslation] + 0, R[3]);
        put_f(blk7, tab.offset[ShapeMember::kTranslation] + 4, R[7]);
        put_f(blk7, tab.offset[ShapeMember::kTranslation] + 8, R[11]);
        block::ring_block_flush(inst.ring_buffer, s7);
        x = inst.dirty;
        if (cur7 == 0) x = ((x & ~member_dirty_bit(ShapeMember::kTranslation, 0)) | member_dirty_bit(ShapeMember::kTranslation, 1)) | member_dirty_bit(ShapeMember::kTranslation, 2);
        else if (cur7 == 1) x = ((x & ~member_dirty_bit(ShapeMember::kTranslation, 1)) | member_dirty_bit(ShapeMember::kTranslation, 0)) | member_dirty_bit(ShapeMember::kTranslation, 2);
        else {
            x |= member_dirty_bit(ShapeMember::kTranslation, 0) | member_dirty_bit(ShapeMember::kTranslation, 1);
            if (cur7 == 2) x &= ~member_dirty_bit(ShapeMember::kTranslation, 2);
            else x |= member_dirty_bit(ShapeMember::kTranslation, 2);
        }
        inst.dirty = x;
    }
    // the spread into the other copies                                                        0x80828650
    const uint32_t h = inst.ring;
    const uint32_t cur = h & block::RingState::kCopyMask;
    const uint32_t shift = (cur << 1) | (cur << 4);   // lsl #1, bfi #4, #2: 18 cur
    constexpr uint64_t kCopyMembersDirty = 0x3ffff;   // the 18 member bits of one copy
    if ((kCopyMembersDirty << shift) & inst.dirty) {
        if ((h >> block::RingState::kCountShift & 3) >= 2) ring_copies_refresh(inst, tab);                       // 0x8082881c
    }
    inst.flags = (uint16_t)(inst.flags & ~InstanceFlag::kSeedStored);                                // 0x80828680
}


// 0x8082881c..0x80828e0c, 0x80829250..0x808294ac (inline in model_world_matrix_set_full)
[[gnu::noinline]] void ring_copies_refresh(ShapeInstance& inst, const MemberTable& tab) {
    // 0x80828650..0x80828824: the values the code holds in registers, re-derived from the instance (nothing stores
    // +0x84 / +0x88 / +0x10 between their reads and here)
    const uint32_t h = inst.ring;                                                         // w9 (0x80828654)
    const uint32_t cur = h & block::RingState::kCopyMask;                                 // x24
    const uint32_t shift = (cur << 1) | (cur << 4);                                       // x27: 18 cur
    const uint64_t cur_stale = block::kCopyMemberBits << shift;                           // x28
    const uint32_t count = h >> block::RingState::kCountShift & 3;                        // w14
    const uint32_t base = (uint32_t)((uint64_t)count * inst.ring_index);                  // [x29-0x20]: umull x13, low word
    block::RingBuffer* const buf = inst.ring_buffer;                                            // [x29-0x28]
    uint64_t d = inst.dirty;                                                              // x8 (0x8082866c)

    // 0x80828828..0x808288e8: the current copy's bit masks (sp+0x20..0x88, x29-0x80..-0x60): (1 << b) << 18 cur
    uint64_t cur_bit[block::kMemberBitsPerCopy];
    for (int b = 0; b < block::kMemberBitsPerCopy; b++) cur_bit[b] = lsl64((uint64_t)1 << b, shift);

    // 0x808288ec..0x80828e08: walk back over the other copies, newest first: other = cur - i (mod count)
    uint32_t back = cur - 1;                                                              // w13
    uint32_t i = 1;                                                                       // w12
    for (;;) {
        const uint32_t wrap = i > cur ? count : 0;                                        // cmp w12, w24; csel hi
        const uint32_t other = wrap + back;
        const uint32_t oshift = (other + (other << 3)) << 1;                              // w21: 18 other (32-bit)
        const uint32_t todo = (uint32_t)lsr64(d, shift) & ~(uint32_t)lsr64(d, oshift);   // bic w10, w11, w10
        if (todo & block::kCopyMemberBits) {
            // 0x80828918..0x808289b8: the other copy's block (the source), then the current one's (the destination)
            const uint8_t* src = block::ring_block(buf, back + wrap + base);              // w19
            const uint32_t dst_slot = base + cur;                                         // w23, [sp+0x10]
            uint8_t* dst = block::ring_block(buf, dst_slot);
            d = inst.dirty;                                                               // 0x808289cc
            // 0x808289d0..0x80828b00 (and 0x808292a8..0x80829468): members 0..9, each copied when stale in the
            // current copy and not in the other one, then marked fresh in the current copy
            for (int b = 0; b < block::kSingleMemberBits; b++) {
                if (lsr64(d, oshift) >> b & 1) continue;                                  // tbnz w9, #b
                if (!(d & cur_bit[b])) continue;
                const int64_t o = member_offset(tab, b);
                const uint32_t bytes = block::kSingleMemberBytes[b];
                if (b == ShapeMember::kWorld) {
                    std::memmove(dst + o, src + o, bytes);                                // libc_memmove (0x808292c0)
                } else if (bytes == 0xc) {
                    uint64_t lo;                                                          // ldr x10; ldr w8, [+8]
                    uint32_t hi;
                    std::memcpy(&lo, src + o, 8);
                    std::memcpy(&hi, src + o + 8, 4);
                    std::memcpy(dst + o + 8, &hi, 4);                                     // str w8, [+8]; str x10
                    std::memcpy(dst + o, &lo, 8);
                } else {
                    uint32_t w;
                    std::memcpy(&w, src + o, 4);
                    std::memcpy(dst + o, &w, 4);
                }
                inst.dirty = inst.dirty & ~cur_bit[b];
                d = inst.dirty;
            }
            // 0x80828b04..0x80828d78: members 10..17, the rows of entry 14 (16 bytes each, offset + 0x10 (b - 10)
            // in 32 bits, then sxtw); the same rule, the two tests in the other order
            for (int b = block::kSingleMemberBits; b < block::kMemberBitsPerCopy; b++) {
                if (!(d & cur_bit[b])) continue;                                          // tst; b.eq
                if (d & lsl64((uint64_t)1 << b, oshift)) continue;                        // lsl x9, x9, x21; cbnz
                const int64_t o = (int64_t)(int32_t)(tab.offset[ShapeMember::kRows] +
                                                     ShapeMember::kRowStride * (uint32_t)(b - block::kSingleMemberBits));
                uint64_t q[2];
                std::memcpy(q, src + o, 16);                                              // ldp x10, x8
                std::memcpy(dst + o, q, 16);                                              // stp x10, x8
                inst.dirty = inst.dirty & ~cur_bit[b];
                if (b != block::kMemberBitsPerCopy - 1) d = inst.dirty;                   // not re-read after b 17
            }
            // 0x80828d7c..0x80828ddc, 0x80829250..0x808292a4: the current copy's block flushed
            block::ring_block_flush(buf, dst_slot);
            // 0x80828de0: done when the current copy has no stale member left
            d = inst.dirty;
            if (!(d & cur_stale)) return;                                                 // b.eq B40
        }
        // 0x80828df4..0x80828e08
        back--;
        i++;
        if (count == i) return;                                                           // b.ne B63
    }
}

}  // namespace hr::port::model
