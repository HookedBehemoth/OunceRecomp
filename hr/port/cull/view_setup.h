// Verified against 0x807cd670..0x807cdc4c by line on 2026-11-27: 0 deviations fixed. Confirmed: the slot index csel lo
//   (unsigned) and smaddl (signed); VR+0x22c read before any store; the 56 frustum words (+0x60 / +0x2f0 + 0x480k,
//   k < 28); the view bit's lsl by register (mod 32) in both tests; flags bit 2 from the low byte of vd+0x54dc; b.lt on
//   w V+0x700 (signed), which the record clears (+0x6e8 / +0x6f0 / +0x704 / +0x718) do not touch; the six records'
//   stores. Tested by emulation: hr/port/tests/cull_view_setup.
//   C: every [vd+0x18] load is re-read after the slot stores (VR read once here: the same value unless V overlaps vd).
//
// Ports: cull_view_setup 0x807cd670 (375 instructions; one caller, job_calc_runner 0x800998a0 at +0x968 with
// x0 = L+0x31f8, x1 = L, x2 = vd; the caller does not read x0 after it).
//
// Translation unit: 0x807cd670..0x807cdc4c, one function (view_bias_table_update 0x807ce270 lies further on). Likely
// original unit (I): the model scene's calc job (the per-view cull setup before the model view loop).
//
// The cull view V of one view data block vd = [L+0x138] + 0x5548·v (docs/graphics/shadows.md "Where O lives"):
//   a slot of the view list ([list+0x88], 0x830 bytes each) taken by an atomic counter (list+0x10; an index at or
//   past list+0x80 uses slot 0);
//   h V+0 = b vd+8 (the view's bit index), b V+3 = b L+0x3b39;
//   V+0x18 + 8k = VR + 0x480k + 0x60 (camera record k's frustum), V+0xf8 + 8k = VR + 0x480k + 0x2f0 (its second
//     frustum, the pass cull volume), k < 28, VR = [vd+0x18];
//   V+4 = -(the near flag depth: f VR+0x22c, or f vd+0x54d0 when [L+0x3b70] and b [[L+0x168]+0x680] are nonzero),
//     V+8 = -f vd+0x54d4, V+0xc = w L+0x3b44 (copied);
//   V+0x820 = VR, V+0x828 = VR+0x1a8, V+0x818 = [VR+0x2d0] (the occluder);
//   V+0x10 (cull bits): 0x10 when h L+0xd14 bit 0, b [[L+0xae8]+0x520] == 1 and b L+0x190c & 3 (the static depth
//     shadow update, docs/graphics/shadows.md); | 0x2f when the settings' +0xa40 and +0x4e0 are 1, +0x19f8 is 0 and
//     the view's bit is in w L+0xe40;
//   V+2 (flags): bit 0 the view's bit in w L+0xe44 (with the same settings test, +0x19f8 bit 0 clear, and the bit in
//     +0xe40), bit 2 vd+0x54dc bit 7, bit 1 [L+0x30f8] nonzero and b [[L+0x2f08]+0x560] == 1, bit 3 b [[L+0x1b60]+0x580]
//     == 1, h vd+0x54dc bits 4 and 11 and w V+0x700 >= 1 (the previous frame's word: read before the clears); the
//     other bits kept;
//   the 6 records at V+0x1e8 + 0x100i: +0 = 0xffffffff (64 bits: mov w9, #-1), +8 = 0 (64 bits), +0x1c = 0, +0x30 = 0.
// The other words of V are left as they were.
//
// Exactness: fneg flips the sign bit (NaN payloads kept); the float copy w L+0x3b44 is a word copy; the view's bit is
// 1 << (b vd+8 mod 32) (lsl by register); the slot index is sign-extended (smaddl). The counter's ldadd is a plain add
// (single-threaded here).
#pragma once

#include <cstddef>
#include <cstdint>

namespace hr::port::cull {

/// One of V's six per-pass records (V+0x1e8 + 0x100i; the setup clears four words, the rest is the cull's)
struct CullViewPassRecord {
    uint64_t unk_00;                 // +0x00: 0x00000000ffffffff at the setup (meaning unknown)
    uint64_t unk_08;                 // +0x08: 0
    uint8_t unk_10[0x0c];
    uint32_t unk_1c;                 // +0x1c: 0
    uint8_t unk_20[0x10];
    uint32_t unk_30;                 // +0x30: 0
    uint8_t unk_34[0xcc];
};
static_assert(sizeof(CullViewPassRecord) == 0x100);

/// V, the cull view (0x830 bytes; exact layout; cull/types.h CullView is the subset the culls read)
struct CullViewSlot {
    uint16_t view_index;             // +0x000: b vd+8
    uint8_t flags;                   // +0x002: bits 0..3 (types.h ViewFlag; bit 2 vd+0x54dc bit 7)
    uint8_t unk_03;                  // +0x003: b L+0x3b39
    uint32_t near_flag_depth;        // +0x004: the float's bits
    uint32_t view_depth_limit;       // +0x008: the float's bits (-f vd+0x54d4)
    uint32_t unk_0c;                 // +0x00c: w L+0x3b44
    uint32_t cull_bits;              // +0x010
    uint32_t unk_14;
    uint64_t frustums[28];           // +0x018: VR + 0x480k + 0x60
    uint64_t pass_frustums[28];      // +0x0f8: VR + 0x480k + 0x2f0
    uint8_t unk_1d8[0x10];
    CullViewPassRecord passes[6];    // +0x1e8 (passes[5].unk_10 + 8 is V+0x700, read for flags bit 3)
    uint8_t unk_7e8[0x30];
    uint64_t occluder;               // +0x818: [VR+0x2d0]
    uint64_t camera_records;         // +0x820: VR
    uint64_t camera_records_1a8;     // +0x828: VR + 0x1a8
};
static_assert(offsetof(CullViewSlot, frustums) == 0x18);
static_assert(offsetof(CullViewSlot, pass_frustums) == 0xf8);
static_assert(offsetof(CullViewSlot, passes) == 0x1e8);
static_assert(offsetof(CullViewSlot, occluder) == 0x818);
static_assert(sizeof(CullViewSlot) == 0x830);

/// x0 = L+0x31f8, the cull view list
struct CullViewList {
    uint32_t counter = 0;            // +0x10 (ldadd 1)
    uint32_t count = 0;              // +0x80
    CullViewSlot* views = nullptr;   // +0x88
};

/// [L+0xae8] (game logic: the scene's render settings; names unknown)
struct ViewSetupSettings {
    uint8_t unk_4e0 = 0;             // +0x4e0
    uint8_t unk_520 = 0;             // +0x520: 1: the static depth shadow bits count
    uint8_t unk_a40 = 0;             // +0xa40
    uint8_t unk_19f8 = 0;            // +0x19f8: 0: the 0x2f bits; bit 0 clear: flags bit 0
};

/// One byte of an object L points at (b [[L+off]+field])
struct ViewSetupByte {
    uint8_t value = 0;
};

/// x1 = L, the model scene's list object, as the setup reads it
struct ViewSetupScene {
    const ViewSetupByte* params_680 = nullptr;     // [L+0x168] (+0x680; read only when near_override is nonzero)
    const ViewSetupSettings* settings = nullptr;   // [L+0xae8]
    uint16_t unk_d14 = 0;                          // +0xd14: bit 0
    uint32_t view_bits_e40 = 0;                    // +0xe40
    uint32_t view_bits_e44 = 0;                    // +0xe44
    uint8_t static_shadow_bits = 0;                // +0x190c (bits 0, 1)
    const ViewSetupByte* obj_1b60_580 = nullptr;   // [L+0x1b60] (+0x580)
    const ViewSetupByte* obj_2f08_560 = nullptr;   // [L+0x2f08] (+0x560; read only when unk_30f8 is nonzero)
    uint64_t unk_30f8 = 0;                         // +0x30f8
    uint8_t unk_3b39 = 0;                          // +0x3b39
    uint32_t unk_3b44 = 0;                         // +0x3b44 (a float's bits)
    uint64_t near_override = 0;                    // +0x3b70
};

/// x2 = vd, the view's data block, as the setup reads it
struct ViewSetupViewData {
    uint8_t view_index = 0;          // +0x8
    uint64_t camera_records = 0;     // +0x18: VR (guest or host address; the setup only adds offsets)
    uint32_t near_depth_alt = 0;     // +0x54d0 (a float's bits)
    uint32_t view_depth = 0;         // +0x54d4 (a float's bits)
    uint16_t flags = 0;              // +0x54dc: bits 4, 7, 11
};

/// The two words of VR the setup reads
struct ViewSetupRecords {
    uint32_t near_depth = 0;         // VR+0x22c (a float's bits)
    uint64_t occluder = 0;           // VR+0x2d0
};

/// cull_view_setup 0x807cd670 (list, L, vd); returns the slot it filled
CullViewSlot& cull_view_setup(CullViewList& list, const ViewSetupScene& l, const ViewSetupViewData& vd,
                              const ViewSetupRecords& vr);

}  // namespace hr::port::cull
