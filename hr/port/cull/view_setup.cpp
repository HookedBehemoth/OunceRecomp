// cull_view_setup 0x807cd670; the overview is in cull/view_setup.h (verified by line).
// The B<n> names are the basic blocks `tools/re/re --game games/oot fn 0x807cd670` prints.
#include "port/cull/view_setup.h"

namespace hr::port::cull {

CullViewSlot& cull_view_setup(CullViewList& list, const ViewSetupScene& l, const ViewSetupViewData& vd,
                              const ViewSetupRecords& vr) {
    // B0: the slot
    const uint32_t i = list.counter;                                        // ldadd w11 = 1
    list.counter = i + 1;
    const uint32_t slot = i < list.count ? i : 0;                           // cmp; csel lo
    CullViewSlot& V = list.views[(int64_t)(int32_t)slot];                   // smaddl
    uint32_t near_bits = vr.near_depth;                                     // s0 = VR+0x22c
    V.view_index = vd.view_index;                                           // ldrb; strh
    V.unk_03 = l.unk_3b39;
    for (int k = 0; k < 28; ++k) {                                          // 0x807cd6bc..0x807cda18 (interleaved)
        V.frustums[k] = vd.camera_records + 0x60 + 0x480ull * k;
        V.pass_frustums[k] = vd.camera_records + 0x2f0 + 0x480ull * k;
    }
    if (l.near_override != 0 && l.params_680->value != 0) near_bits = vd.near_depth_alt;   // B25: fcsel ne

    // B1
    V.near_flag_depth = near_bits ^ 0x80000000u;                            // fneg
    V.view_depth_limit = vd.view_depth ^ 0x80000000u;                       // fneg
    V.unk_0c = l.unk_3b44;
    V.camera_records = vd.camera_records;
    V.camera_records_1a8 = vd.camera_records + 0x1a8;
    V.cull_bits = 0;
    V.occluder = vr.occluder;

    // B1..B4, B23: the static depth shadow bit
    uint32_t bits = 0;
    if ((l.unk_d14 & 1) && l.settings->unk_520 == 1 && (l.static_shadow_bits & 3)) bits = 0x10;
    V.cull_bits = bits;                                                     // B5

    // B5..B8, B22: the 0x2f bits
    const ViewSetupSettings& s = *l.settings;
    const uint32_t view_bit = 1u << (vd.view_index & 31);                   // lsl w by register
    const bool open = s.unk_a40 == 1 && s.unk_4e0 == 1 && s.unk_19f8 == 0;
    if (open && (l.view_bits_e40 & view_bit) != 0) bits |= 0x2f;
    V.cull_bits = bits;

    // B8..B12, B21: flags bit 0
    uint32_t f0 = 0;
    if (s.unk_a40 == 1 && s.unk_4e0 == 1 && !(s.unk_19f8 & 1) && (l.view_bits_e40 & view_bit))
        f0 = (l.view_bits_e44 & view_bit) != 0;

    // B13: bits 0 and 2
    uint32_t f = (V.flags & 0xfeu) | f0;
    V.flags = (uint8_t)f;
    f = (f & ~4u) | (((uint32_t)(uint8_t)vd.flags >> 7) << 2);              // ldrb vd+0x54dc; lsr #7; bfi #2
    V.flags = (uint8_t)f;

    // B13, B26, B27, B14: bit 1
    if (l.unk_30f8 != 0 && l.obj_2f08_560->value == 1) f |= 2;
    else f &= ~2u;
    V.flags = (uint8_t)f;                                                   // B15

    // B15..B19, B24: bit 3 (V+0x700 read before the clears below)
    int32_t w700;
    __builtin_memcpy(&w700, reinterpret_cast<const uint8_t*>(&V) + 0x700, 4);
    if (l.obj_1b60_580->value == 1 && (vd.flags & 0x10) && w700 >= 1 && (vd.flags & 0x800)) f |= 8;
    else f &= ~8u;
    V.flags = (uint8_t)f;                                                   // B20

    // B20: the six pass records
    for (CullViewPassRecord& r : V.passes) {
        r.unk_1c = 0;
        r.unk_30 = 0;
        r.unk_00 = 0xffffffffull;                                             // mov w9, #-1 (zero-extended); stp x9
        r.unk_08 = 0;
    }
    return V;
}

}  // namespace hr::port::cull
