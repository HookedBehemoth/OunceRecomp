// Verified against cull_task_block_create 0x80c5da90..0x80c5e628, f_803616d0 0x803616d0..0x803619f0 and ubo_object_init
// 0x80c5f080..0x80c5f14c by line on 2026-11-27: 1 deviation fixed (the hook order: the header block's allocation comes
// before f_803616d0's writes and flush)
// Rules and inputs: task_block_create.h.
#include "port/foliage/task_block_create.h"

#include <cstring>

namespace hr::port::foliage {

namespace {

struct Layout {
    std::vector<BlockMember>& members;
    uint32_t& size;
    uint32_t capacity;
    /// One member: offset = (size + a - 1) & -a, size += count * words * 4, a 0x40 align once the table is full
    void add(uint32_t count, uint32_t words, uint8_t type, uint32_t align) {
        size = (size + align - 1) & (0u - align);
        members.push_back({size, type});
        size += words * count * 4;
        if (members.size() == capacity) size = (size + 0x3f) & ~0x3fu;
    }
};

uint32_t round4(uint32_t x) { return ((x - 1) & ~3u) + 4; }

void put_u32(uint8_t* p, uint64_t off, uint32_t v) { std::memcpy(p + off, &v, 4); }

}  // namespace

void task_block_layout(uint32_t n, int32_t s, int32_t b, bool col3, std::vector<BlockMember>& members, uint32_t& size) {
    members.clear();
    size = 0;
    Layout l{members, size, 10};
    const uint32_t w = col3 ? 1 : 4;                        // i7: +0x4b bit 3 ? 1 : 4
    l.add(1, 1, 2, 4);                                      // 0x80c5dcf4..0x80c5dea8
    l.add(1, 1, 2, 4);
    l.add(1, 1, 2, 4);
    l.add(1, 1, 2, 4);
    l.add(4, w, 2, w * 4);                                  // 0x80c5dee0
    l.add(0x200, w, 2, w * 4);                              // 0x80c5df80
    l.add(n, 0x10, 0x14, 4);                                // 0x80c5e010
    l.add(round4(n), w, 2, w * 4);                          // 0x80c5e08c
    l.add(round4((uint32_t)s), w, 2, w * 4);                // 0x80c5e128
    l.add(round4(((uint32_t)b + 3) >> 2), w, 2, w * 4);     // 0x80c5e1c4
}

void cull_task_block_create(TaskRecord& rec, uint32_t n, int32_t s, int32_t b, TaskBlockCreateHooks& h) {
    rec.toggle = 0;
    if (s < 2) s = 1;
    if (b < 2) b = 1;
    const bool two = rec.mode == 0;
    const uint32_t lists = two ? 2 : 1;
    if (two) {
        s = 1;
        b = 1;
        n = 0x400;
    }
    rec.lists = lists;
    rec.headers.assign(lists, TaskBlock{});
    rec.set = TaskBlockSet{};
    rec.set.count = lists;
    rec.set.lists.assign(lists, TaskBlockList{});
    for (uint32_t i = 0; i < lists; ++i) {
        TaskBlockList& list = rec.set.lists[i];
        list.index = 0;
        list.count = 1;
        list.blocks.assign(1, TaskBlock{});
        TaskBlock& blk = list.blocks[0];
        blk.block.element_count = 1;                        // +0x48 0x08010001
        blk.block.copies = 1;
        blk.flags_4b = 8 | 1;                               // ubo_object_init: |= 1
        task_block_layout(n, s, b, (blk.flags_4b & 8) != 0, blk.members, blk.block.size);
        h.pool_alloc(blk);

        // the header block: one 0x14 member, 2 words at 8-byte alignment (0x80c5e29c..0x80c5e310)
        TaskBlock& hdr = rec.headers[i];
        hdr.block.element_count = 1;
        hdr.block.copies = 1;
        hdr.flags_4b = 8 | 1;
        hdr.members = {{0, 0x14}};
        hdr.block.size = 0x40;                              // 8, then the full table's 0x40 alignment
        h.pool_alloc(hdr);
        // f_803616d0 (rec's n / s / b, the list) after the header's allocation (0x80c5e368): the list's current
        // block's first contents, then its flush
        auto stride = [&](const BlockMember& m) {
            return (uint64_t)kElementStrides[m.type * 4 + ((blk.flags_4b & 8) ? 3 : 2)];
        };
        put_u32(blk.data, blk.members[0].offset, 0);
        put_u32(blk.data, blk.members[1].offset, 0);
        put_u32(blk.data, blk.members[2].offset, 0x200);
        put_u32(blk.data, blk.members[3].offset, n);
        put_u32(blk.data, blk.members[4].offset, (uint32_t)s);
        put_u32(blk.data, blk.members[4].offset + stride(blk.members[4]) * 4, (uint32_t)b);
        if (rec.mode == 0)
            for (uint32_t k = 0; k < 0x200; ++k)
                put_u32(blk.data, blk.members[5].offset + (uint64_t)k * stride(blk.members[5]) * 4, k);
        h.flush(blk);

        std::memcpy(hdr.data, &blk.block.gpu_address, 8);   // 0x80c5e3e4: [list block +0x80]
        h.flush(hdr);

        if (two) rec.toggle = 1 - rec.toggle;               // 0x80c5e44c
    }
    rec.set.index = rec.toggle;
}

}  // namespace hr::port::foliage
