// UNVERIFIED. f_807319e0 (shadow_target_sync; 151 instructions, 0x807319e0..0x80731c3c, whole). Caller:
// sun_shadow_view_update 0x80731040 (x0 F+0x398, w1 the clamped cascade count; its hook view_update_target_sync).
// Test: hr/port/tests/shadow_target_sync/.
//
// The sun shadow target's texture descriptors from the graphics globals G = [[g_84ca2d50]]:
//  - w1 == 1 and T+0xd0 bit 0 clear: only f_809e8270 (T+0x1e8, [G+0xd8]) (a hook; a tail call).
//  - Else from S = [G+0xe8]: T+0x1e8..+0x24f = S+0x00..+0x67 (the words as loaded; +0x228..+0x24f by memcpy);
//    the old view id T+0x250, when not -1, is released into the texture manager M = [g_84ca2d60] (its slot
//    [M+0x9f8] + 0x28 · (id - M+0xa62 < M+0x9f0 ? id - M+0xa62 : 0) decremented; at 1 -> 0, M+0xa68 decremented and,
//    under the mutex M+0x9d0, the slot's address appended to the free list M+0xa00 + 0x10 · (M+0xa60 < 2 ? it : 0)
//    when it has room), and T+0x250 = -1, T+0x258 / +0x268..+0x29f = 0 (+0x260 kept);
//    then T+0x250..+0x29f = S+0x68..+0xb7 (+0x278..+0x29f by memcpy), and the new id, when not -1, is referenced
//    (its slot incremented; from 0, the slot is zeroed and a new view registered: desc_register_view (M,
//    &{T+0x258, +0x260, +0x268, +0x270}, T+0x278, 0, "countup", 0) (a hook) into T+0x250);
//    T+0x2a0 / +0x2a2 = S+0xb8 / +0xba; T+0x2d4 |= 1.
// The atomics (ldadd, swp, ldset) are plain read-modify-writes here.
//
// Game state read (hr takes it from captures): G's descriptor source S, M's slots, lists and counters, T's fields.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hr::port::shadow {

/// A 0x28-byte texture descriptor record as T and S hold it (+0x1e8 / +0x258 in T, +0 / +0x70 in S's halves)
struct TargetDescriptor {
    uint64_t unk_00 = 0;                  // +0x00
    uint32_t unk_08 = 0;                  // +0x08
    uint32_t unk_0c = 0;                  // +0x0c: not copied
    uint64_t unk_10 = 0, unk_18 = 0;      // +0x10, +0x18 (only in the first half)
    uint64_t unk_20 = 0;                  // +0x20
};

/// S = [G+0xe8]: the descriptor source (exact layout over 0..+0xbb)
struct TargetDescSource {
    uint64_t a_00 = 0;                    // +0x00
    uint32_t a_08 = 0, pad_0c = 0;        // +0x08
    uint64_t a_10 = 0, a_18 = 0, a_20 = 0;   // +0x10..+0x27
    uint32_t a_28 = 0, pad_2c = 0;        // +0x28
    uint64_t a_30 = 0, a_38 = 0;          // +0x30, +0x38
    uint8_t a_40[0x28] = {};              // +0x40: memcpy
    int32_t view_id = -1;                 // +0x68
    uint32_t pad_6c = 0;
    uint64_t b_70 = 0;                    // +0x70
    uint32_t b_78 = 0, pad_7c = 0;        // +0x78
    uint64_t b_80 = 0, b_88 = 0;          // +0x80, +0x88
    uint8_t b_90[0x28] = {};              // +0x90: memcpy
    uint16_t b_b8 = 0;                    // +0xb8
    uint8_t b_ba = 0;                     // +0xba
};
static_assert(offsetof(TargetDescSource, view_id) == 0x68 && offsetof(TargetDescSource, b_90) == 0x90 &&
              offsetof(TargetDescSource, b_b8) == 0xb8 && offsetof(TargetDescSource, b_ba) == 0xba);

/// The graphics globals G = [[g_84ca2d50]]: the fields read
struct TargetGraphicsGlobals {
    const void* default_view = nullptr;   // +0xd8: f_809e8270's x1
    const TargetDescSource* source = nullptr;   // +0xe8
};

/// A free list of the texture manager (exact layout)
struct TexSlotList {
    int32_t count = 0;                    // +0x00 (signed compare)
    int32_t capacity = 0;                 // +0x04
    uint64_t* items = nullptr;            // +0x08: the slots' addresses
};
static_assert(sizeof(TexSlotList) == 0x10);

/// A slot of the texture manager (0x28 bytes): its reference count
struct TexSlot {
    int32_t refcount = 0;                 // +0x00 (ldadd / swp)
    uint8_t unk_04[0x24] = {};
};
static_assert(sizeof(TexSlot) == 0x28);

/// The texture manager M = [g_84ca2d60]: the fields read and written
struct TexManager {
    uint32_t slot_count = 0;              // +0x9f0 (unsigned compare)
    TexSlot* slots = nullptr;             // +0x9f8
    TexSlotList lists[2];                 // +0xa00, +0xa10
    uint8_t list_select = 0;              // +0xa60: >= 2 takes lists[0]
    uint16_t id_base = 0;                 // +0xa62
    int32_t live = 0;                     // +0xa68: decremented per freed slot
};

/// The target object T = F+0x398: the fields written (layout of the read / written ranges kept as the engine's)
struct ShadowTargetDescs {
    uint8_t unk_d0 = 0;                   // +0xd0: bit 0 clear (with one cascade): only f_809e8270
    uint8_t view_1e8[0x68] = {};          // +0x1e8..+0x24f: S+0x00..+0x67 (f_809e8270's x0 is its address)
    int32_t view_id = -1;                 // +0x250
    uint8_t view_254[0x50 - 4] = {};      // +0x254..+0x29f (+0x254..+0x257 untouched)
    uint16_t unk_2a0 = 0;                 // +0x2a0
    uint8_t unk_2a2 = 0;                  // +0x2a2
    uint32_t dirty = 0;                   // +0x2d4: |= 1
};

// ---- hooks ----------------------------------------------------------------------------------------------------

/// f_809e8270 (x0 T+0x1e8, x1 [G+0xd8])
void target_view_refresh(void* view, const void* default_view);
/// os_lock_mutex / os_unlock_mutex (M+0x9d0)
void tex_manager_lock(TexManager* m);
void tex_manager_unlock(TexManager* m);
/// desc_register_view 0x834bf750 (x0 M, x1 &{T+0x258, T+0x260, T+0x268, T+0x270} (0x20 bytes), x2 T+0x278, x3 0,
/// x4 "countup" (0x83d07e0a), w5 0): the new id
int32_t tex_register_view(TexManager* m, const uint8_t desc[0x20], const void* x2);

// ---- the port -------------------------------------------------------------------------------------------------

/// f_807319e0 (x0 T, w1 the cascade count)
void shadow_target_sync(ShadowTargetDescs& t, int32_t cascades, const TargetGraphicsGlobals& g, TexManager& m);

}  // namespace hr::port::shadow
