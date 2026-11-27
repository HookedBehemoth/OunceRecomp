// Verified against 0x8008fc00 .. 0x8008fc60, 0x80090478 .. 0x80090480, 0x80093cbc .. 0x80093cc8, 0x8008fd50 .. 0x8008fd94, 0x80444424 .. 0x8044448c, 0x80521bb8 .. 0x80521cb0, 0x80521df0 .. 0x80521e18 by line on 2026-11-27: 1 deviation fixed
// (the fixes: rjr_program.h)
#include "port/rjr_program.h"

namespace hr::port {

const RjrProgEntry* rjr_program_entry(const RjrCtx& ctx, const RjrItem& si) {
    uint32_t p = ctx.b62;                                                     // 0x8008fc00
    if (p == 0xff) p = si.b2c[ctx.b39];                                       // 0x8008fc10..0x8008fc18
    const int64_t e = si.b3b[(int64_t)(int8_t)(uint8_t)p];                    // 0x8008fc1c sxtb; ldrsb
    if (e == -1) return nullptr;                                              // 0x8008fc28 -> 0x80090478: [g_84cb5d10], q00 0 (I)
    const RjrProgEntry* entry = reinterpret_cast<const RjrProgEntry*>(si.q60 + (int64_t)si.b5f * e);   // smaddl
    if (entry->q00 == 0) return nullptr;                                      // 0x8008fc60 -> 0x80093cbc
    return entry;                                                             // [entry+8] at 0x8008fd50
}

void rjr_slot_table(const RjrShapeSlot slots[kRjrSlots], uint8_t table[kRjrSlots]) {
    uint32_t next = 0;                                                        // w10
    for (int u = 0; u < kRjrSlots; u++) {                                     // 0x80444454 x8 == 0x5c0
        if (slots[u].q18 == 0) continue;                                      // 0x8044446c
        const uint32_t owner = slots[u].b3d;                                  // 0x80444474
        if ((uint32_t)u == owner) table[u] = (uint8_t)next++;                 // 0x80444484
        else table[u] = table[owner];                                         // 0x80444444
    }
}

void rjr_binding_entries(RjrItem& si, uint8_t* entries, uint8_t& b59, const RjrShapeSlot slots[kRjrSlots]) {
    for (int u = 0; u < kRjrSlots; u++) {                                     // 0x80521c50 x9 == 0x17
        const int64_t e = si.b3b[u];                                          // 0x80521c58 ldrsb
        if (e == -1) continue;
        if (slots[u].b3d != (uint32_t)u) continue;                            // 0x80521c74
        RjrProgEntry* entry = reinterpret_cast<RjrProgEntry*>(entries + (int64_t)si.b5f * e);   // smaddl
        entry->q00 = slots[u].q18;                                            // 0x80521c88
        entry->q08 = slots[u].q20;                                            // 0x80521c90
        if (slots[u].q28 != nullptr && (slots[u].q28[0x58] >> 1 & 1)) b59 |= 4;   // 0x80521c98..0x80521cac
        if (si.q80 != nullptr && (hook_rjr_binding_query(si.q80, si.q70, entry) & 1))   // 0x80521c44, 0x80521dfc
            si.w54 = si.w54 | 0x18;                                           // 0x80521e0c
    }
}

}  // namespace hr::port
