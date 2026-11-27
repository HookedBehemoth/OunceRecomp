// Verified against cull_task_block_fill 0x80cb2a40..0x80cb30b4 and f_80cb30c0 0x80cb30c0..0x80cb3144 by line on 2026-11-27: 1 deviation fixed
// cull_task_block_fill 0x80cb2a40..0x80cb30b4 and f_80cb30c0 0x80cb30c0..0x80cb3144. Inputs and hooks: task_block_fill.h.
#include "port/foliage/task_block_fill.h"

#include <cstring>

namespace hr::port::foliage {

namespace {

/// The member's element stride in words (0x83f49262 + 4 * type, or + 3 with flags_4b bit 3)
uint32_t member_stride(const TaskBlock& b, int32_t member) {
    const uint8_t type = b.members[(size_t)member].type;
    return kElementStrides[(size_t)type * 4 + ((b.flags_4b & 8u) ? 3 : 2)];
}

uint32_t read_u32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

void write_u32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }

/// The block the record's lists select (rec index / count, then the list's): smaddl at both levels
TaskBlockList& current_list(TaskBlockSet& s) { return s.lists[(size_t)(int64_t)(int32_t)(s.index < s.count ? s.index : 0u)]; }
TaskBlock& current_block(TaskBlockList& l) { return l.blocks[(size_t)(int64_t)(int32_t)(l.index < l.count ? l.index : 0u)]; }

}  // namespace

void block_member_words_write(const TaskBlock& b, uint8_t* data, int32_t member, const uint32_t* src, int32_t first,
                              int32_t count) {
    const uint32_t stride = member_stride(b, member);                                   // 0x80cb30c8..0x80cb30e0
    // mul w10, w4, w8 (32-bit, wraps); add x0, x9, w10, sxtw #2
    const int32_t at = (int32_t)((uint32_t)first * stride);
    uint8_t* dst = data + b.members[(size_t)member].offset + (int64_t)at * 4;              // 0x80cb3100..0x80cb3104
    if (count == 1 || stride == 1) {                                                    // 0x80cb3100
        std::memcpy(dst, src, (size_t)((int64_t)count << 2));                           // sign-extended count * 4
        return;
    }
    for (int32_t i = count; i > 0; i--) {                                               // 0x80cb3108..0x80cb3134
        std::memcpy(dst, src++, 4);
        dst += (size_t)stride * 4;
    }
}

void cull_task_block_fill(UnitRecord& rec, GuestAddr rec_address, GuestAddr handle, GuestAddr pool_arg,
                          GuestAddr mgr, TaskBlockHooks& h) {
    if (rec.enabled == 0) return;                                                       // 0x80cb2a68
    const uint8_t* file = h.placement_file(handle);                                     // 0x80cb2a8c..0x80cb2adc
    if (file) {
        // 0x80cb2ae0..0x80cb2afc, 0x80cb30a4..0x80cb30b4: the header
        const uint32_t k = read_u32(file + 0), n = read_u32(file + 4), version = read_u32(file + 8);
        const bool v2 = version >= 2;                                                   // w28
        const uint8_t* src = v2 ? file + 0x20 : file + 0x10;                            // x26
        const uint32_t b_bytes = v2 ? read_u32(file + 0x10) : 1u;                       // w4 ([x29-4])
        const uint32_t s_words = v2 ? read_u32(file + 0x14) : 1u;                       // w3 ([sp+0x1c])

        TaskBlockSet& set = h.task_block_create(rec_address, pool_arg, n, s_words, b_bytes);   // 0x80cb2b20
        rec.count = n;                                                                  // str w24, [x19, #0x20]
        TaskBlockList& list = current_list(set);                                        // [sp+0x20]
        TaskBlock& blk = current_block(list);                                           // x25
        // (each member write re-reads [blk+0x18] and calls the alignment slot twice, results dropped)
        write_u32(blk.data + blk.members[1].offset, v2 ? 1u : 0u);                      // m1 (0x80cb2b98)
        write_u32(blk.data + blk.members[0].offset, n);                                 // m0 (0x80cb2bcc)

        // 0x80cb2bd0..0x80cb2c98: m5, the kinds' parameter ids by name (0x100 bytes a name, looked up from +1)
        if (k != 0) {
            const uint32_t names = (k - 1u < 0x1ffu ? k - 1u : 0x1ffu) + 1u;            // csel lo
            for (uint32_t i = 0; i < names; i++) {
                const char* name = (const char*)src + 1;                                // x27
                const int32_t id = rec.kind == 0                                        // [x19+0xc] per name
                                       ? h.shoot_branch_id(mgr + ManagerOffset::kShootBranchIds, name)
                                       : h.shoot_leaf_id(mgr + ManagerOffset::kShootLeafIds, name);
                src += 0x100;
                const uint32_t value = (uint32_t)id & ~(uint32_t)(id >> 31);            // bic w28, w0, w0, asr #31
                const uint32_t at = i * member_stride(blk, 5);                          // mul w9, w23, w9
                write_u32(blk.data + blk.members[5].offset + (uint64_t)at * 4, value);  // str [x8, w9, uxtw #2]
            }
        }

        // 0x80cb2c9c..0x80cb2cdc: m6, the 0x40-byte records
        std::memcpy(blk.data + blk.members[6].offset, src, (size_t)((int64_t)(int32_t)n << 6));   // sxtw; lsl #6
        if (v2) {
            src += (uint64_t)n << 6;                                                    // x22 = n zero-extended
            // 0x80cb2ce4..0x80cb2d7c, 0x80cb2f70: m7, n words
            uint8_t* dst = blk.data + blk.members[7].offset;
            const uint32_t s7 = member_stride(blk, 7);
            if (n == 1 || s7 == 1) {
                std::memcpy(dst, src, (size_t)((int64_t)(int32_t)n << 2));
            } else if ((int32_t)n >= 1) {
                const uint8_t* p = src;
                for (uint32_t i = n; i != 0; i--, p += 4, dst += (size_t)s7 * 4) std::memcpy(dst, p, 4);
            }
            src += (uint64_t)n << 2;                                                    // x24 (0x80cb2d84)
            // 0x80cb2d88..0x80cb2dcc: m8, the s words
            if (s_words != 0) {
                block_member_words_write(blk, blk.data, 8, (const uint32_t*)src, 0, (int32_t)s_words);
                src += (uint64_t)s_words << 2;                                          // uxtw #2
            }
            // 0x80cb2dd0..0x80cb2e68, 0x80cb2f80: m9, the b bytes as ((b - 1) >> 2) + 1 words
            if (b_bytes != 0) {
                const uint32_t words = ((b_bytes - 1u) >> 2) + 1u;
                uint8_t* d9 = blk.data + blk.members[9].offset;
                const uint32_t s9 = member_stride(blk, 9);
                if (b_bytes < 5 || s9 == 1) {
                    std::memcpy(d9, src, (size_t)words << 2);                           // ubfiz #2, #32
                } else {
                    const uint8_t* p = src;
                    for (uint32_t i = words; i != 0; i--, p += 4, d9 += (size_t)s9 * 4) std::memcpy(d9, p, 4);
                }
            }
        }

        // 0x80cb2e6c..0x80cb2f6c: flush the current copy (the list's block re-selected)
        const TaskBlock& fb = current_block(list);
        uint32_t a, al;
        if (fb.block.vtable->alignment == kSsbAlignmentGet) a = al = fb.block.storage_alignment;
        else a = h.block_alignment(fb.block), al = h.block_alignment(fb.block);
        if (fb.block.pool != 0 && (h.memory_pool_flags(fb.block.pool) & 4u)) {            // tbnz w0, #2
            const uint32_t per_copy = (uint32_t)((uint64_t)(fb.block.copies >> 4) * fb.block.element_count);   // umull
            const uint32_t aligned = (fb.block.size + a - 1u) & (0u - al);
            const uint64_t at = fb.pool_offset + (uint64_t)per_copy * aligned;                // umaddl
            const uint64_t begin = at & ~0x3full;
            const uint64_t end = ((uint64_t)fb.block.size + at + 0x3f) & ~0x3full;
            h.memory_pool_flush(fb.block.pool, begin, end - begin);
        }
        rec.flags |= 1u;                                                                // 0x80cb2ef4
    }
    h.placement_file_release(handle);                                                   // 0x80cb2efc
    if (rec.flags & 1u) return;                                                         // 0x80cb2f04

    // 0x80cb2fe0..0x80cb30a0: no file: an empty block
    TaskBlockSet& set = h.task_block_create(rec_address, pool_arg, 1, 1, 1);
    TaskBlockList& list = current_list(set);
    TaskBlock& blk = current_block(list);
    write_u32(blk.data + blk.members[0].offset, 0);                                     // m0 = 0 (0x80cb3054)
    h.block_flush(current_block(list), 0);                                              // ubo_object_flush (0x80cb3080)
}

}  // namespace hr::port::foliage
