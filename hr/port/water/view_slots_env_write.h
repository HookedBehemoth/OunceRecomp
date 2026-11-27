// Verified against 0x803503c0..0x80350604 and 0x836211c0..0x836211d0 by line on 2026-11-27: 1 deviation fixed (a
//   comment: slot 25's second offset is + 0x2a8, not + 0x1e8; the code had none). Differential test:
//   tests/view_slots_env_write.
//
// Translation unit: view_system_slots_env_write 0x803503c0 (146 instructions) alone; its one callee
// view_ctx_object_get 0x836211c0 (5 instructions, 45 MiB on, another unit) is inlined here (a pure read).
//
// view_system_slots_env_write(src, scene, ctx, slots, sim) runs once per view per frame as a job of the per-view job
// dispatch (C: the seven bl sites are one switch case copied into each dispatcher, as for water_volume_view_list_build;
// dynres_a 0x8034ea18..0x8034ea2c: x0 = [scene+0xbe0], x1 = scene, x2 the dispatcher's x2 unchanged, x3 = the view's
// system slot table (the dispatcher's x1), x4 = [scene+0xc58] the water surface simulation). It overrides some of the
// view's system texture slots (k: the gsys system slot index; slot k's texture view address at +0x20 + 8k, its state
// byte at +0x188 + 0x10k whose bit 0 is cleared on each override, I: the "default" mark) (C):
//   24 user0      [[scene+0xc98]+0x528] + 8, when w[[scene+0xc98]+0xbc0] has bit 2 and any of bits 5 / 6
//   25 user1      [[scene+0xbd0]+0x10] + 0xc8 (+ 0x1e0 when w[[scene+0xbd0]+8] > 1, unsigned)
//   12            [[[scene+0xbd0]+0x10]] + 0xf8
//   13 gbuffer_shadow   the water surface sim's output view [sim+0x28] + 0x8b8·v + 0x718 while the timer f[sim+0x1e4]
//                 is not <= 0 (NaN counts as running), v = the view (view 0 when it is not below w[sim+0x20]); else
//                 [G+0x18] when set (G = [g_84ea1ba8], the system texture set)
//   16            [G+0x40] when set (after slot 13; also when the timer has run out and [G+0x18] is null)
//   22            unless src's h+0xa bit 1: [C+0x10] (C = [scene+0xbf0]) when b[C+0x40] bit 0, else [G+0x30] / [G+0x38]
//                 by bit 0 of b[O+0x472] (O = view_ctx_object_get(ctx + 0x2f00), none when O is null), when set
//   14            [[[scene+0xbd8]+0x10] + 0x20·v + 0x10] + 0x200 (v as above against w[[scene+0xbd8]+8])
//   26            src + 0x10 when src's h+0xa bit 0, else [G+0x20], when set
// The table's own flag b[slots+0xa] bit 1 (kLocked) suppresses every override (it is re-read after the two calls of
// view_ctx_object_get, as the engine does).
//
// Inputs (all engine state, from captures): the source object [scene+0xbe0] (h+0xa), the scene's four objects, the
// context's +0x2f00 sub-object (+0x1f0 a pointer O', O = O' + 0x848), the water surface simulation (+0x20, +0x28,
// +0x1e4: water_surface_sim_update writes the timer through its gate, U for the timer's writer here), the system
// texture set G. The meaning of slots 12, 14, 16, 22, 25, 26: U (water.md names 13 and 24).
#pragma once

#include <cstddef>
#include <cstdint>

namespace hr::port::water {

/// The slots this function overrides (gsys system slot indices: the table's index)
namespace SystemSlot {
inline constexpr int kUnk12 = 12;
inline constexpr int kGbufferShadow = 13;   // the water surface sim's output (the surface program's L5)
inline constexpr int kUnk14 = 14;
inline constexpr int kUnk16 = 16;
inline constexpr int kUnk22 = 22;
inline constexpr int kUser0 = 24;           // the sky LUT
inline constexpr int kUser1 = 25;
inline constexpr int kUnk26 = 26;
inline constexpr int kCount = 45;           // (I: 0x20 + 8·45 = 0x188, where the state array starts)
}  // namespace SystemSlot

/// Bits of ViewSystemSlots::flags (b[slots+0xa])
namespace ViewSlotsFlag {
inline constexpr uint8_t kLocked = 1u << 1;   // no override is written
}  // namespace ViewSlotsFlag

/// Bits of a slot's state byte
namespace SlotState {
inline constexpr uint8_t kDefault = 1u << 0;   // cleared by an override (I: the slot holds its default)
}  // namespace SlotState

/// x3: the view's system slot table (exact layout of the fields used; owner: the engine's view setup, U)
struct ViewSystemSlots {
    uint8_t unk_0[8];
    uint8_t view;                                   // +0x08: the view index
    uint8_t unk_9;
    uint8_t flags;                                  // +0x0a: see ViewSlotsFlag
    uint8_t unk_b[0x15];
    uint64_t texture[SystemSlot::kCount];           // +0x20: slot k's texture view (a guest address)
    struct State {
        uint8_t bits;                               // see SlotState
        uint8_t unk_1[0xf];
    } state[SystemSlot::kCount];                    // +0x188
};
static_assert(offsetof(ViewSystemSlots, view) == 0x8);
static_assert(offsetof(ViewSystemSlots, flags) == 0xa);
static_assert(offsetof(ViewSystemSlots, texture) == 0x20);
static_assert(offsetof(ViewSystemSlots, state) == 0x188);

/// x0 = [scene+0xbe0] (U: its type)
struct SlotSource {
    uint8_t unk_0[0xa];
    uint16_t flags;                                 // +0x0a: bit 0 slot 26 = this + 0x10; bit 1 no slot 22
    uint8_t unk_c[4];
    uint8_t texture_10[8];                          // +0x10: the address stored as slot 26 (I: a texture view)
};
static_assert(offsetof(SlotSource, flags) == 0xa);
static_assert(offsetof(SlotSource, texture_10) == 0x10);

namespace SlotSourceFlag {
inline constexpr uint16_t kOwnSlot26 = 1u << 0;
inline constexpr uint16_t kNoSlot22 = 1u << 1;
}  // namespace SlotSourceFlag

/// [scene+0xbd0]: w+8 the count, +0x10 an array (its address, + 0xc8 or + 0x2a8, is slot 25; its first word + 0xf8
/// slot 12)
struct SlotObjectBd0 {
    uint8_t unk_0[8];
    uint32_t count;                                 // +0x08
    uint8_t unk_c[4];
    uint64_t entries;                               // +0x10 (a guest address)
};
static_assert(offsetof(SlotObjectBd0, entries) == 0x10);

/// [scene+0xbd8]: per view a 0x20-byte entry, its +0x10 word + 0x200 is slot 14
struct SlotObjectBd8 {
    uint8_t unk_0[8];
    uint32_t count;                                 // +0x08
    uint8_t unk_c[4];
    uint64_t entries;                               // +0x10 (a guest address; entry k at + 0x20 k)
};
static_assert(offsetof(SlotObjectBd8, entries) == 0x10);

/// [scene+0xbf0]
struct SlotObjectBf0 {
    uint8_t unk_0[0x10];
    uint64_t texture;                               // +0x10: slot 22 when flags bit 0
    uint8_t unk_18[0x28];
    uint8_t flags;                                  // +0x40: bit 0 slot 22 from +0x10
};
static_assert(offsetof(SlotObjectBf0, texture) == 0x10);
static_assert(offsetof(SlotObjectBf0, flags) == 0x40);

/// [scene+0xc98], the sky state source (hr/port/env/types.h Sky's own view; these two fields only)
struct SlotSky {
    uint8_t unk_0[0x528];
    uint64_t lut;                                   // +0x528: + 8 is slot 24 (water.md: the sky LUT)
    uint8_t unk_530[0x690];
    uint32_t flags;                                 // +0xbc0: bit 2 and (bit 5 or 6): slot 24
};
static_assert(offsetof(SlotSky, lut) == 0x528);
static_assert(offsetof(SlotSky, flags) == 0xbc0);

/// x1: the scene (the four pointers read)
struct SlotScene {
    uint8_t unk_0[0xbd0];
    const SlotObjectBd0* bd0;                       // +0xbd0
    const SlotObjectBd8* bd8;                       // +0xbd8
    uint8_t unk_be0[0x10];
    const SlotObjectBf0* bf0;                       // +0xbf0
    uint8_t unk_bf8[0xa0];
    const SlotSky* sky;                             // +0xc98
};
static_assert(offsetof(SlotScene, bd0) == 0xbd0);
static_assert(offsetof(SlotScene, bd8) == 0xbd8);
static_assert(offsetof(SlotScene, bf0) == 0xbf0);
static_assert(offsetof(SlotScene, sky) == 0xc98);

/// view_ctx_object_get's object O ([ctx+0x2f00+0x1f0] + 0x848; U: its type)
struct SlotCtxObject {
    uint8_t unk_0[0x472];
    uint8_t flags;                                  // +0x472: bit 0 slot 22 = [G+0x38], else [G+0x30]
};
static_assert(offsetof(SlotCtxObject, flags) == 0x472);

/// x2 + 0x2f00, the argument of view_ctx_object_get
struct SlotCtxSub {
    uint8_t unk_0[0x1f0];
    uint64_t object;                                // +0x1f0: O' (O = O' + 0x848; 0: none)
};
static_assert(offsetof(SlotCtxSub, object) == 0x1f0);

/// x2 (the dispatcher's context; U: its type)
struct SlotCtx {
    uint8_t unk_0[0x2f00];
    SlotCtxSub sub;                                 // +0x2f00
};
static_assert(offsetof(SlotCtx, sub) == 0x2f00);

/// [g_84ea1ba8]: the system texture set G (the default system textures; U: its type)
struct SystemTextureSet {
    uint8_t unk_0[0x18];
    uint64_t water_sim_default;                     // +0x18: slot 13 when the sim is not running
    uint64_t slot26_default;                        // +0x20
    uint8_t unk_28[8];
    uint64_t slot22[2];                             // +0x30 / +0x38: slot 22 by O's flag bit 0
    uint64_t slot16;                                // +0x40
};
static_assert(offsetof(SystemTextureSet, water_sim_default) == 0x18);
static_assert(offsetof(SystemTextureSet, slot22) == 0x30);
static_assert(offsetof(SystemTextureSet, slot16) == 0x40);

/// x4 = [scene+0xc58], the water surface simulation: the fields read here (water_surface_sim_update.h has the rest)
struct SlotWaterSim {
    uint8_t unk_0[0x20];
    uint32_t view_count;                            // +0x20
    uint8_t unk_24[4];
    uint64_t records;                               // +0x28: 0x8b8-byte records (a guest address)
    uint8_t unk_30[0x1b4];
    float timer;                                    // +0x1e4: seconds the sim keeps running
};
static_assert(offsetof(SlotWaterSim, records) == 0x28);
static_assert(offsetof(SlotWaterSim, timer) == 0x1e4);

inline constexpr uint64_t kSimRecordSize = 0x8b8;
inline constexpr uint64_t kSimRecordOutputView = 0x718;   // the RGBA16F output's view in a record

// ---- the integration (externs) --------------------------------------------------------------------------------------

/// [g_84ea1ba8]: the system texture set (read once at entry, as the engine's x19, and again at 0x80350570)
const SystemTextureSet* system_texture_set();

// ---- the functions --------------------------------------------------------------------------------------------------

/// view_ctx_object_get 0x836211c0 (5 instructions; was f_836211c0): [x+0x1f0] + 0x848, null when the word is 0
inline const SlotCtxObject* view_ctx_object_get(const SlotCtxSub* x) {
    const uint64_t o = x->object;
    return o == 0 ? nullptr : reinterpret_cast<const SlotCtxObject*>(o + 0x848);
}

/// view_system_slots_env_write 0x803503c0 (146 instructions; src x0, scene x1, ctx x2, slots x3, sim x4)
void view_system_slots_env_write(const SlotSource* src, const SlotScene* scene, const SlotCtx* ctx,
                                 ViewSystemSlots* slots, const SlotWaterSim* sim);

}  // namespace hr::port::water
