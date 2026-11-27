// Verified against actor_records_read_a 0x82c1d750 (the flip and the count reset) by line on 2026-11-27: 0 deviations
// fixed. See gather_list_reset.h.
#include "port/foliage/gather_list_reset.h"

#include <cstring>

namespace hr::port::foliage {

namespace {

uint32_t selected(const GatherList& l) {
    return l.cur < (uint32_t)l.ring.size() ? l.cur : 0;          // cmp w8, w9; csel lo (0x82c1d7bc / 0x82c1dc8c)
}

}  // namespace

uint32_t gather_list_flip(GatherList& l) {
    if (l.ring_count >= 2) l.cur = 1 - l.cur;                     // ldp w9, w8, [x0, #0x14]; cmp w9, #2; b.lo
    return selected(l);
}

void gather_list_counts_reset(GatherList& l) {
    GatherBlock& b = l.ring[selected(l)];
    static constexpr int kMembers[] = {0, 2, 3, 6, 7, 8, 9, 10, 11};   // 0x82c1dcc8..0x82c1de64
    const uint32_t zero = 0;
    for (int m : kMembers) std::memcpy(b.data + b.members[(size_t)m].offset, &zero, 4);
    if (l.flag == 1) {                                              // ldrb w8, [x19]; cmp w8, #1 (0x82c1de68)
        std::memcpy(b.data + b.members[1].offset, &zero, 4);        // 0x82c1dea8
        std::memcpy(b.data + b.members[4].offset, &zero, 4);        // 0x82c1ded8
    }
}

}  // namespace hr::port::foliage
