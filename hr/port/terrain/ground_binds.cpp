// Verified against draw_deformable_model 0x80436140..0x80436844 / 0x80438144..0x804382f8 and f_8043cbf0 0x8043cbf0..0x8043cf08 by line on 2026-11-27: 0 deviations fixed
// The Ground stage drawer's texture and block binds (see ground_binds.h for the ranges): tera_texture_bind f_8043cbf0
// and its inline copies, tera_shape_binds 0x80436140..0x80436844, tera_record_binds 0x80438144..0x804382f8.
#include "port/terrain/ground_binds.h"

#include <bit>

#include "port/render/occlusion_gated_draw.h"

namespace hr::port::terrain {
namespace {

using render::ShaderStage;

constexpr uint32_t kModeGraphics = 0xff;
constexpr uint32_t kModeMesh = 0xfe;
constexpr uint32_t kModeCompute = 0xfd;
constexpr uint32_t kModeStage8 = 0xfc;
constexpr uint32_t kModeAllStages = 0xfb;
constexpr uint32_t kNoSlot = 0xff;
constexpr uint64_t kNoSamplerId = 0xffff;

int32_t sxtb(uint32_t v) { return (int8_t)(uint8_t)v; }

void bind(uint64_t cmd, int32_t stage, int32_t slot, uint64_t handle) {
    tera_nvn_bind_texture(cmd, (ShaderStage)stage, slot, handle);
}

/// The texture of a list entry's resource slot in the node (0x804383e4..0x80438458 and its copies); null: the
/// engine faults (no resource for the slot: x20 = 0 and ldr [x20+0x14]; or no data: the texture is address 8)
const TeraBindTexture* node_texture(const TeraNode* node, const TeraTextureKind* kind) {
    const uint32_t bits = node->resource_mask;                           // ldr w9, [x0, #0xc]
    const uint32_t shift = kind->resource_slot & 31u;                    // ldrb w8, [x8, #1] (lsr / lsl: mod 32)
    if (!((bits >> shift) & 1u)) return nullptr;                         // tbz w10, #0 -> x20 = 0
    const uint32_t below = bits & ~(0xffffffffu << shift);               // lsl w8, w11, w8; bic
    const TeraResource* res = node->resources[std::popcount(below)];     // the SWAR popcount; ldr x20, [x10, w8, uxtw #3]
    // w[res+0x14] bit 13 clear or a null data pointer: f_83a6b270 (node, sp+0x120, kind) builds a
    // name into a local buffer (its only stores outside: a 0 terminator at the end of the kind's two name buffers
    // [kind+0x60] / [kind+0x80]; not ported, nothing here reads them), then data is re-read
    if (res->data == nullptr) return nullptr;                            // [res+8] + 8 = 8: faults at its +0x90
    return reinterpret_cast<const TeraBindTexture*>(reinterpret_cast<const uint8_t*>(res->data) + 8);
}

/// One rebind (0x804383dc..0x8043855c and its five copies): the node becomes the slot's, its texture is bound
bool rebind(const TeraBindArgs& a, TeraBindFrame& f, int32_t slot, const TeraNode* node,
            const TeraTextureKind* kind) {
    if (node == nullptr) return false;                                   // ldr w9, [x0, #0xc] faults
    f.nodes[slot] = node;                                                // str x0, [sp+0x218 + 8 slot]
    const TeraBindTexture* tex = node_texture(node, kind);
    if (tex == nullptr) return false;
    f.textures[slot] = tex;                                              // str x8, [sp+0x318 + 8 slot]
    tera_texture_bind(a, f, f.sampler_of_slot[slot]);                    // the inlined f_8043cbf0 (ldrsw map)
    return true;
}

/// The slot word, -1 when the program has no sampler for it (0x80436430..0x80436504)
int32_t mapped(const TeraBindFrame& f, int32_t slot) {
    if (slot != -1 && f.sampler_of_slot[slot] == -1) return -1;          // cmn; ldr w9, [x9, w, sxtw #2]; cmn
    return slot;
}

/// The first list entry of the kind, else the default (0x80436528..0x80436644)
const TeraTextureKind* find_kind(const TeraBindArgs& a, uint8_t kind) {
    for (int32_t i = 0; i < a.kind_count; ++i)
        if (a.kinds[i]->kind == kind) return a.kinds[i];                 // ldrb w, [entry]; cmp
    return a.kind_default;                                               // g_84cac5c8
}

}  // namespace

void tera_texture_bind(const TeraBindArgs& a, const TeraBindFrame& f, int32_t sampler) {
    const TeraBindProgram& p = *a.program;
    const uint8_t slot = p.samplers[sampler].texture_slot;              // smaddl x8, w4, #0x18, x0; ldrb [+0x18]
    const TeraBindTexture* tex = f.textures[slot];                       // ldr x9, [x3, x8, lsl #3]
    if (tex == nullptr) {                                                // B13
        const TeraMaterialTexture* m = a.material->textures[slot];       // [[a2+0x50] + 8 slot]
        if (m == nullptr) return;
        tex = m->texture;                                                // [+0x40]
        if (tex == nullptr) return;
    }
    const int32_t texture_id = tex->texture_id;                          // ldr w1, [x9, #0x90]
    const uint64_t sampler_id = p.res->sampler_ids[slot];                // [[[x0]+0x90] + 8 slot]
    if (texture_id == -1 || (sampler_id & kNoSamplerId) == kNoSamplerId) return;   // cmn; bics / cset eq
    const uint32_t loc = p.samplers[sampler].location;                   // ldr w21, [x0 + 0x18 i + 8]
    const uint64_t handle = tera_nvn_get_texture_handle(a.device, texture_id, (int16_t)(uint16_t)sampler_id);   // sxth
    const uint64_t cmd = a.cmd;                                          // ldr x20, [x1, #0xd8]
    const uint32_t mode = loc >> 24;                                     // lsr w24, w21, #0x18
    const uint32_t compute = mode == kModeCompute ? loc : kNoSlot;       // w9 (B17 / B4)
    const uint32_t b0 = loc & 0xff;
    const uint32_t b1 = (loc >> 8) & 0xff;                               // ubfx w23
    const int32_t s0 = sxtb(loc);
    const int32_t s1 = sxtb(loc >> 8);
    const int32_t s2 = sxtb(loc >> 16);                                  // sbfx w2, w21, #16, #8
    if (mode == kModeGraphics) {                                         // B6..B9, B25
        if (b0 != kNoSlot) bind(cmd, 0, s0, handle);
        if (s2 != -1) bind(cmd, 1, s2, handle);
        if (b1 != kNoSlot) bind(cmd, 2, s1, handle);
        return;
    }
    if (mode == kModeMesh) {                                             // B19..B24
        if (s2 != -1) bind(cmd, 1, s2, handle);
        if (b0 != kNoSlot) bind(cmd, 6, s0, handle);
        if (b1 != kNoSlot) bind(cmd, 7, s1, handle);
        return;
    }
    if (mode == kModeAllStages) {                                        // B30, B31
        if (b0 == kNoSlot) return;
        for (int32_t stage : {0, 1, 2, 5, 6, 7}) bind(cmd, stage, s0, handle);
        return;
    }
    if (sxtb(compute) != -1) bind(cmd, 5, sxtb(compute), handle);        // B32, B33
    if (mode == kModeStage8 && b0 != kNoSlot) bind(cmd, 8, s0, handle);  // B34..B36
}

TeraShapeSlots tera_shape_binds(const TeraBindArgs& a, TeraBindFrame& f) {
    // 0x80436168..0x804362cc: the tables
    for (int i = 0; i < 32; ++i) {
        f.nodes[i] = nullptr;
        f.textures[i] = nullptr;
        f.sampler_of_slot[i] = -1;
    }
    // 0x804361b4..0x80436414: the view block (member 0), location locations[w[U+0x13a4] + 1]
    render::uniform_object_bind_location(*a.view_object, a.cmd, 0, a.locations[(int64_t)a.view_block + 1]);
    // 0x80436414..0x80436420, 0x80436a1c..0x80436af0: the sampler map
    const TeraBindProgram& p = *a.program;
    for (uint32_t i = 0; i < p.sampler_count; ++i) f.sampler_of_slot[p.samplers[i].texture_slot] = (int32_t)i;
    // 0x80436424..0x80436504: U's slots of the material slot
    TeraShapeSlots s;
    const int32_t* u = a.unit_slots;
    s.slot0 = mapped(f, u[0]);
    s.slot1 = mapped(f, u[1]);
    s.slot2 = mapped(f, u[2]);
    s.slot3 = mapped(f, u[3]);
    s.slot6 = mapped(f, u[6]);
    s.slot7 = mapped(f, u[7]);
    s.slot8 = mapped(f, u[8]);
    // 0x80436508..0x80436650, 0x80437208..0x80437230: the list entries
    s.kind0 = find_kind(a, 0);
    s.kind8 = find_kind(a, 8);
    s.kind1 = find_kind(a, 1);
    s.kind_c40 = find_kind(a, a.kind_c40);
    s.kind_c48 = find_kind(a, a.kind_c48);
    s.kind_c38 = find_kind(a, a.kind_c38);
    // 0x80436654..0x80436688, 0x80437234..0x80437240: mesh 0's primitive restart
    if (a.mesh0_restart_default) tera_nvn_set_primitive_restart(a.cmd, 1, 0xffff);
    else tera_mesh_vfunc38(a.mesh0, a.holder);
    // 0x8043669c..0x80436840: the drawer's textures
    if (s.slot6 != -1) {
        f.textures[s.slot6] = a.drawer_textures[0];                      // x12 + 0xa8
        tera_texture_bind(a, f, f.sampler_of_slot[s.slot6]);             // bl f_8043cbf0
    }
    if (s.slot7 != -1) {
        f.textures[s.slot7] = a.drawer_textures[1];                      // x12 + 0x378
        tera_texture_bind(a, f, f.sampler_of_slot[s.slot7]);             // inline 0x804366e4..0x80436814
    }
    if (s.slot8 != -1) {
        f.textures[s.slot8] = a.drawer_textures[2];                      // x12 + 0x648
        tera_texture_bind(a, f, f.sampler_of_slot[s.slot8]);             // bl f_8043cbf0
    }
    return s;
}

bool tera_record_binds(const TeraBindArgs& a, TeraBindFrame& f, const TeraShapeSlots& s, const TeraRecord* record,
                       const TeraTextureEntry* entry) {
    // 0x80438144..0x80438284 and its out-of-line blocks: the record block, member h[record+0]
    render::uniform_object_bind_location(*a.record_object, a.cmd, record->index,
                                         a.locations[(int64_t)a.record_block + 1]);
    // 0x80438284..0x804382f4: the rebinds (k=0 / 2 / 3 without a null test)
    if (s.slot0 != -1) {
        const TeraNode* node = std::bit_cast<const TeraNode*>(record->unk_28);   // [x27+0x28]
        if (f.nodes[s.slot0] != node && !rebind(a, f, s.slot0, node, s.kind0)) return false;   // 0x80438728
    }
    if (s.slot2 != -1) {
        const TeraNode* node = entry->extras[0].node;                    // [x26+0x18]
        if (f.nodes[s.slot2] != node && !rebind(a, f, s.slot2, node, s.kind8)) return false;   // 0x80438dd4
    }
    if (s.slot3 != -1) {
        const TeraNode* node = entry->extras[1].node;                    // [x26+0x28]
        if (f.nodes[s.slot3] != node && !rebind(a, f, s.slot3, node, s.kind1)) return false;   // 0x804388a8
    }
    if (s.slot6 != -1) {
        const TeraNode* node = entry->extras[2].node;                    // [x26+0x38]; cbz
        if (node != nullptr && f.nodes[s.slot6] != node && !rebind(a, f, s.slot6, node, s.kind_c40)) return false;
    }
    if (s.slot7 != -1) {
        const TeraNode* node = entry->extras[3].node;                    // [x26+0x48]; cbz
        if (node != nullptr && f.nodes[s.slot7] != node && !rebind(a, f, s.slot7, node, s.kind_c48)) return false;
    }
    if (s.slot8 != -1) {
        const TeraNode* node = entry->extras[4].node;                    // [x26+0x58]; cbz
        if (node != nullptr && f.nodes[s.slot8] != node && !rebind(a, f, s.slot8, node, s.kind_c38)) return false;
    }
    return true;
}

}  // namespace hr::port::terrain
