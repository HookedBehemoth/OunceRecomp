// render_job_record's job context setup 0x80085560..0x80085b8c; the overview is in render/job_context.h. UNVERIFIED.
// Stores are listed in the code's order where they overlap; the constants the later stores overwrite whole (the
// blend table's three 64-bit patterns at 0x800856fc..0x80085798, ctx+0x3c's FLT_MAX / -FLT_MAX pair) are left out.
#include "port/render/job_context.h"

#include <cstring>

#include "port/math/a64_arith.h"
#include "port/os_core.h"

namespace hr::port::render {

namespace {

uint32_t fcvtzu32(float x) {   // fcvtzu w, s: toward zero, saturating, NaN 0
    if (!(x > -1.0f)) return 0;                     // NaN, <= -1
    if (x >= 4294967296.0f) return 0xffffffffu;
    return x < 0.0f ? 0u : (uint32_t)x;
}

float f32(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
uint32_t bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }

uint64_t view_address(const JobPass& p, uint64_t index) { return (uint64_t)(uintptr_t)p.views + 0x480ull * index; }
JobPassView& view_at(uint64_t address) { return *reinterpret_cast<JobPassView*>((uintptr_t)address); }

}  // namespace

void job_viewport_set(uint64_t cmd, int32_t x, int32_t y, int32_t w, int32_t h, const JobKey& key) {
    command_set_scissor(cmd, x, y, w, h);                                     // 0x80085568
    command_set_viewport(cmd, x, y, w, h);                                    // 0x80085590
    command_set_depth_range(cmd, f32(key.depth_range[0]), f32(key.depth_range[1]));   // 0x800855a8
}

uint64_t job_context_setup(JobContext& c, const JobPass& p, const JobKey& k, const JobContextInputs& in) {
    // 0x800855ac..0x80085600, 0x80086d2c, 0x80086ebc..0x80086ed8, 0x80086d44, 0x80086d94, 0x80086d54: the mode, the
    // blend colour source and the flags
    uint64_t flags = k.pass_flags;
    uint32_t mode = ((uint32_t)flags >> 20 & 4) | ((uint32_t)flags >> 16 & 8);
    const uint32_t select = (flags >> 21 & 1) ? 1u : p.mode_select;
    if (select == 1) mode |= 0x10;
    else if (select == 2) mode |= 0x20;
    const uint32_t* color_source = (flags >> 15 & 1) ? k.blend_color : p.blend_color;
    if ((mode & 0x30) == 0x20 || (mode & 0x30) == 0x10) flags |= 0x8000;
    if (p.flags >> 3 & 1) flags |= 0x50000;

    // 0x80085604..0x80085640, 0x80086edc: the pass word
    const uint32_t vi = k.view_index < p.view_count ? k.view_index : 0u;
    const JobPassView& view = view_at(view_address(p, (uint64_t)(int64_t)(int32_t)vi));           // smaddl
    const uint64_t word = flags | (((uint64_t)view.flags << 4) & 0x40);
    const uint64_t mask_word = (k.channel_mask >> 32 & 1) ? k.channel_mask : p.channel_mask;     // 0x80086d3c

    // 0x80085648..0x800857b4: the stores
    c.unk_3a = (uint8_t)mode;
    c.pass_byte = (uint8_t)k.pass_byte;
    c.item_mask = k.item_mask;
    c.unk_0c = k.unk_10;
    c.pass = (uint64_t)(uintptr_t)&p;
    c.pass_20 = (uint64_t)(uintptr_t)&p + 0x20;
    c.pass_word = word;
    c.unk_10 = k.unk_2c;
    c.rect_area = 0;                                    // stur xzr, [ctx+0x4c] (8 bytes)
    c.triangle_count = 0;
    c.occluder_index_threshold = 0;                     // stur xzr, [ctx+0x53] (8 bytes)
    c.polygon_offset_mode = 0;
    c.group_bits = 0;
    c.state_class = 0;
    c.view_slot = p.view_slot;
    c.flags = 0;                                        // stur 0xffff00ff00000000, [ctx+0x5c]
    c.unk_60 = 0xff;
    c.unk_61 = 0;
    c.slot_override = 0xff;
    c.view_index = 0xff;
    for (uint64_t& u : c.unk_78) u = ~0ull;
    c.unk_98 = -1;
    c.pass_kind = 0xffffffffu;                          // stp x13 (-1), xzr, [sp+0x1a0]
    c.blend_color_source[0] = c.blend_color_source[1] = 0;
    c.state_group = 0xff;
    c.cascade = 0xff;
    c.state_class_mask = 0;
    c.unk_6c = 0;
    c.channel_mask = 0xffffffffu;                       // mov w10, #-1; stp xzr, x10, [sp+0x170]
    c.unk_74 = 0;
    c.unk_c8 = -1;
    c.unk_160 = -1;
    c.bound_channel_mask = -1;
    c.job = in.job;
    c.view_block = 0;
    c.geometry_mode = 0;
    c.blend_color_source[2] = c.blend_color_source[3] = 0;
    c.unk_b2 = 0;
    c.table_item = 0;
    c.render_disabled = 0;
    c.unk_d0[0] = c.unk_d0[1] = c.unk_d0[2] = 0;
    c.occluder = 0;
    c.unk_f2 = 0;
    c.stencil_test = 0;
    c.offset_factor = c.offset_units = 0;
    c.offset_clamp = 0;
    c.polygon_offset_enables = 0;
    c.depth_clamp = 0;
    c.scratch = 0;
    c.unk_b0 = p.unk_4c0;
    c.unk_178 = in.unk_c0;
    c.depth_test = 1;
    c.depth_write = 1;
    c.blend_targets = 0xff;                             // stur 0x3f800000000000ff, [ctx+0xf4]
    c.blend_color[0] = 0x3f800000u;
    c.blend_color[1] = c.blend_color[2] = c.blend_color[3] = 0x3f800000u;
    c.unk_108 = 0;
    c.stencil_ref = 0;
    c.stencil_value_mask = -1;                          // str 0xffffffff00000000, [ctx+0x110]
    c.scratch_size = 0;
    c.unk_174 = 0xffffffffu;                            // the same, [ctx+0x170]
    c.cull_face = 2;
    c.unk_156 = 5;                                      // strh 0x502, [ctx+0x155]
    c.stencil[0] = c.stencil[1] = c.stencil[2] = c.stencil[3] = 1;
    c.polygon_mode = c.polygon_mode_last = 2;           // strh 0x202, [ctx+0x15b]

    // 0x800857b8..0x800857cc, 0x80086ee4
    c.depth_func = (word >> 6 & 1) ? 7 : 4;
    c.blend_targets = 0;
    c.unk_f2 = 0;

    // 0x800857d0..0x8008589c, 0x80086eec..0x80086f34: the blend targets
    uint8_t s, d;
    if (flags >> 15 & 1) {
        c.blend[0][0] = 0x61, c.blend[0][1] = 0x61, c.blend[0][2] = 0x64, c.blend[0][3] = 0x64;
        s = 0x61, d = 0x64;
    } else if (flags >> 14 & 1) {
        c.blend[0][0] = c.blend[0][1] = c.blend[0][2] = c.blend[0][3] = 2;
        s = 2, d = 2;
    } else if (flags >> 13 & 1) {
        c.blend[0][0] = 9, c.blend[0][1] = 9, c.blend[0][2] = 1, c.blend[0][3] = 1;
        s = 9, d = 1;
    } else {
        c.blend[0][0] = 5;
        c.blend[0][1] = (flags >> 16 & 1) ? 1 : 5;      // strh 0x601 / 0x605, [ctx+0x119]
        c.blend[0][2] = 6;
        c.blend[0][3] = 6;
        s = 5, d = 6;
    }
    c.blend[0][4] = c.blend[0][5] = 1;
    for (int t = 1; t < 8; ++t) {
        c.blend[t][0] = c.blend[t][1] = s;
        c.blend[t][2] = c.blend[t][3] = d;
        c.blend[t][4] = c.blend[t][5] = 1;
    }

    // 0x80085894..0x8008590c, 0x800865dc..0x800865e4, 0x80086f38, 0x80086c78, 0x80086c80: the channel mask
    uint32_t a = (flags & 0x80) == 0 ? 1u : 0u;         // cset eq
    uint32_t b;
    const uint32_t pb = c.pass_byte;
    if (pb - 1u < 2u || pb == 8) a = 0, b = 0;
    else if (pb == 4) b = 0;
    else b = 1;
    if (flags >> 8 & 1) a = 1;
    if (flags >> 11 & 1) a = 0, b = 0;
    else b |= (uint32_t)(flags >> 9 & 1);
    const uint64_t on = (b & 1) ? 0xffffffffull : 0x77777777ull;
    const uint64_t off = (b & 1) ? 0x88888888ull : 0ull;
    const uint64_t channel = ((a & 1) ? on : off) & mask_word;
    c.channel_mask = (uint32_t)channel;
    c.unk_74 = 1;                                       // orr x9, x9, #0x100000000 (the and's high word is 0)

    // 0x8008590c..0x80085940, 0x80086f40, 0x80086d9c: the context flags
    uint32_t f = c.flags;
    if (!(word >> 32 & 1) && !(p.queue_flags >> 2 & 1)) f |= 0x7c;
    uint32_t g = f | 0x80;
    c.flags = g;
    if ((word >> 20 & 1) || (p.flags >> 2 & 1)) c.flags = g = f | 0x280;
    if (p.flags >> 8 & 1) c.flags = g | 0x80000;

    // 0x80085944..0x80085a3c: the view
    c.state_class = 0xff;
    if (k.view_index != c.view_index) {                 // w K+8 vs the byte 0xff
        c.view_index = (uint8_t)k.view_index;
        const uint32_t vb = c.view_index;
        view_at(view_address(p, vb < p.view_count ? vb : 0u)).flags |= 1;                  // umaddl
        c.view_block = view_address(p, vb < p.view_count ? vb : 0u) + 0x3e0;
        c.unk_78[3] |= 0xffffffffull;                   // str w9 (-1), [sp+0x198]: ctx+0x90, unk_78[3]'s low word
        bool bit = false;
        if (p.flags >> 1 & 1) {
            const uint32_t i = k.view_index < p.view_count ? k.view_index : 0u;
            const JobPassView& v = view_at(view_address(p, (uint64_t)(int64_t)(int32_t)i));   // smaddl
            bit = (v.flags_468 >> 4 & 1) && !(word >> 28 & 1);                              // ldrb [sp+0x10b] bit 4
        }
        c.flags = bit ? (c.flags | 0x100) : (c.flags & ~0x100u);
        const uint32_t vb2 = c.view_index;
        if (p.flags >> 4 & 1) c.occluder = view_at(view_address(p, vb2 < p.view_count ? vb2 : 0u)).occluder;
        else c.occluder = 0;
        c.occluder_index_threshold =
            view_at(view_address(p, vb2 < p.view_count ? vb2 : 0u)).occluder_index_threshold;
    }

    // 0x80085a40..0x80085a78: the blend colour source
    const float w = f32(color_source[3]);
    for (int i = 0; i < 3; ++i) c.blend_color_source[i] = bits(a64::fmul(f32(color_source[i]), w));   // fmul si, s3
    c.blend_color_source[3] = color_source[3];

    // 0x80085a7c..0x80085adc, 0x80086f50, 0x80086f58: the per-core scratch (two core reads)
    const uint32_t c1 = os_core_index(in.core_tls_slot);
    const uint64_t slots = (uint64_t)(uintptr_t)in.slots;
    const auto slot = [&](uint32_t core) -> const cull::ArenaSlot& {
        return *reinterpret_cast<const cull::ArenaSlot*>((uintptr_t)(slots + 0x18ull * (uint64_t)(int64_t)(int32_t)core));
    };
    const uint64_t scratch = slot(c1).cursor;
    const uint32_t c2 = os_core_index(in.core_tls_slot);
    const cull::ArenaSlot& e = slot(c2);
    const uint32_t next_word = reinterpret_cast<const uint32_t*>(&e)[6];   // w [e+0x18]: the next slot's +0
    c.scratch = scratch;
    c.scratch_size = next_word + (e.unk_08 - (uint32_t)e.cursor);

    // 0x80085ae0..0x80085b34, 0x80086f60, 0x80086c88: the key's bytes and the rectangle
    c.unk_61 = (uint8_t)k.unk_28;
    c.slot_override = (uint8_t)k.slot_override;
    c.pass_kind = k.pass_kind;
    for (int i = 0; i < 4; ++i) c.rect[i] = k.rect[i];
    const float x0 = f32(k.rect[0]), y0 = f32(k.rect[1]), x1 = f32(k.rect[2]), y1 = f32(k.rect[3]);
    if (x0 > x1 || y0 > y1) c.rect_area = 0;
    else c.rect_area = fcvtzu32(a64::fsub(y1, y0)) * fcvtzu32(a64::fsub(x1, x0));

    // 0x80085b38..0x80085b7c, 0x80086c68, 0x80086c70: the cascade and the table item
    c.cascade = (uint8_t)k.cascade;
    if (k.table_index != -1) {
        const uint32_t ti = (uint32_t)k.table_index < p.table_count ? (uint32_t)k.table_index : 0u;
        const JobPassTableEntry& te = *reinterpret_cast<const JobPassTableEntry*>(
            (uintptr_t)((uint64_t)(uintptr_t)p.table + 0x18ull * (uint64_t)(int64_t)(int32_t)ti));   // smaddl
        const uint64_t ii = te.count > te.index ? te.index : 0u;
        c.table_item = *reinterpret_cast<const uint64_t*>((uintptr_t)((uint64_t)(uintptr_t)te.items + 8 * ii));
    }

    // 0x80085b80..0x80085b8c, 0x8008666c
    if (!(flags >> 1 & 1)) c.state_class_mask = k.state_class_mask;
    if (flags >> 31 & 1) c.unk_6c = k.state_class_mask;
    return flags;
}

void draw_context_values(DrawContext& out, const JobContext& c) {
    out.pass_word = c.pass_word;
    out.view_slot = c.view_slot;
    out.pass_byte = c.pass_byte;
    out.geometry_mode = c.geometry_mode;
    out.triangle_count = c.triangle_count;
    out.occluder_index_threshold = c.occluder_index_threshold;
    out.state_class = c.state_class;
    out.state_group = (int8_t)c.state_group;
    out.flags = c.flags;
    out.unk_61 = c.unk_61;
    out.slot_override = c.slot_override;
    out.view_index = c.view_index;
    out.state_class_mask = c.state_class_mask;
    out.scratch_size = c.scratch_size;
}

}  // namespace hr::port::render
