// Verified against 0x80a36390..0x80a364dc and 0x80a364e0..0x80a366b0 by line on 2026-11-27: 0 deviations fixed
#include "port/terrain/resource_slots.h"

#include <cstring>

namespace hr::port::terrain {

namespace {

template <typename T>
void put(uint8_t* p, uint32_t off, T v) {
    std::memcpy(p + off, &v, sizeof v);
}

}  // namespace

uint8_t* tera_descriptor_get_or_add(TeraDescriptorList* list, uint8_t kind) {
    const int32_t count = list->count;                         // ldrsw x8, [x0]
    for (int32_t i = 0; i < count; i++)                        // 0x80a363b8..0x80a363cc
        if (list->items[i][0] == kind) return list->items[i];
    if (count >= list->capacity) return nullptr;               // b.ge 0x80a364d8
    uint8_t* e = list->free_list;                              // 0x80a363dc
    if (e) std::memcpy(&list->free_list, e, 8);
    e[1] = (uint8_t)count;                                     // strb w8, [x20, #1]
    put<uint32_t>(e, 0x2, 0);
    put<uint64_t>(e, 0xd, 0);
    put<uint64_t>(e, 0x15, 0);
    put<uint64_t>(e, 0x1d, 0);
    put<uint64_t>(e, 0x25, 0);
    put<uint16_t>(e, 0xa, 0x707);                              // the three dependency kinds: 7 (none)
    e[0xc] = 7;
    uint32_t w6;
    std::memcpy(&w6, e + 6, 4);
    w6 = (w6 & 0xc0000000u) | 0x08838000u;                     // bfxil w8, w10, #0, #30
    put<uint64_t>(e, 0x40, (uint64_t)(uintptr_t)(e + 0x4c));
    e[0] = kind;
    put<uint64_t>(e, 0x2d, 0);
    put<uint64_t>(e, 0x35, 0);
    put<uint32_t>(e, 0x3c, 0);
    put<uint32_t>(e, 0x48, 0x10);
    e[0x5b] = 0, e[0x4c] = 0;
    put<uint32_t>(e, 0x68, 0x10);
    e[0x7b] = 0, e[0x6c] = 0, e[0x93] = 0, e[0x8c] = 0;
    put<uint16_t>(e, 0x98, 0);
    put<uint32_t>(e, 0x1a8, 0x10);
    put<uint16_t>(e, 0x1ca, 0);
    put<uint16_t>(e, 0x1ac, 0);
    put<uint32_t>(e, 0x6, w6);
    put<uint64_t>(e, 0x60, (uint64_t)(uintptr_t)(e + 0x6c));
    put<uint64_t>(e, 0x80, (uint64_t)(uintptr_t)(e + 0x8c));
    put<uint32_t>(e, 0x88, 8);
    put<uint64_t>(e, 0x1a0, (uint64_t)(uintptr_t)(e + 0x1ac));
    std::memset(e + 0xa0, 0, 0x100);                           // libc_memset 0x80a364a0
    if (list->count < list->capacity) {                        // ldp w8, w9, [x19] (re-read)
        list->items[list->count] = e;
        list->count = list->count + 1;
    }
    return e;
}

void tera_node_resources_set(TeraNodeResourceSlots* node, uint32_t n, const TeraDescriptorList* list,
                             TeraNodeResourceHooks& h) {
    // (the engine's array is 16 entries at sp; 32 here so a slot of 16..31, U in the engine, stays in bounds)
    const void* by_slot[32] = {};
    for (uint32_t i = 0; i != n; i++) {                        // 0x80a36534..0x80a365a0
        const void* r = h.resource((int32_t)i);
        if (!r) continue;
        uint8_t kind;
        std::memcpy(&kind, (const uint8_t*)r + 0x10, 1);
        int32_t slot = -1;
        const int32_t count = list->count;                     // ldrsw x11, [x22]
        for (int32_t j = 0; j < count; j++)
            if (list->items[j][0] == kind) {
                slot = j;
                break;
            }
        if (slot >= 0) by_slot[slot & 31] = r;                 // (slot -1: below the engine's array, U)
        node->resource_mask |= 1u << ((uint32_t)slot & 31u);   // lsl w8, w26, w8
    }
    const uint32_t present = (uint32_t)__builtin_popcount(node->resource_mask);   // the SWAR popcount 0x80a365a4..
    const void** arr = h.alloc(present * 8u + 8u);
    node->resources = arr;
    uint32_t bits = node->resource_mask;
    uint32_t k = 0;
    for (uint32_t s = 0; bits != 0; s++, bits >>= 1)           // 0x80a3661c..0x80a3663c
        if (bits & 1u) node->resources[k++] = by_slot[s];
    node->resources[present] = nullptr;                        // str xzr, [x0, w21, uxtw #3]
}

}  // namespace hr::port::terrain
