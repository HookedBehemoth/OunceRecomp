// Verified against draw_deformable_model 0x80436140..0x80436844 / 0x80438144..0x804382f8 and f_8043cbf0 0x8043cbf0..0x8043cf08 by line on 2026-11-27: 0 deviations fixed
// The Ground stage drawer's texture and block binds: draw_deformable_model 0x80435bc0's per-shape setup
// 0x80436140..0x80436844 (434 instructions with its branches 0x80436a04..0x80436a08, 0x80436a1c..0x80436af0 (the
// sampler map), 0x80436b98..0x80436be4, 0x80436be4..0x80436c64 / 0x80437028..0x80437208 / 0x8043751c..0x80438094
// (the view block's stages), 0x80436c64, 0x80436bdc, 0x80436ddc, 0x80437020, 0x80437208..0x80437240, 0x8043733c,
// 0x80437374..0x80437424, 0x80437734..0x80437990), its per-record part 0x80438144..0x804382f8 (the record block bind
// and the texture rebinds, with 0x80438560.., 0x804383c0.., 0x804386ec, 0x80438708, 0x80438728.., 0x804388a8..,
// 0x80438dd4.., 0x80438f40.., 0x804390ac.., 0x80439308.., 0x804394a8.., 0x80439518.., 0x80439568.., 0x80439584..,
// 0x80439644..0x804399xx), and f_8043cbf0 (0x8043cbf0, 198 instructions: one texture slot's bind, also inlined at
// 0x804366e4..0x80436814, 0x804387a0..0x8043889c and in each rebind block). The record and seam loops around these
// are terrain/ground_draw; the mask cache before them libs' tera::MaskCacheLookup.
//
// What it binds (C from the code; the texture meanings are I). Per shape:
//   1. the view block: the view entry's uniform object (entry +0x38) member 0 of its current copy, at the location
//      word locations[w[U+0x13a4] + 1] (render::uniform_object_bind_location).
//   2. the sampler map: per program sampler i (b[program+0x308] of them), map[its texture slot] = i.
//   3. U's seven texture slots of the shape's material slot m (w[U + 0x1284 + 0x24 m + 4k], k = 0, 1, 2, 3, 6, 7, 8);
//      a slot the program has no sampler for becomes -1.
//   4. the texture list kinds (the drawer's list S+0x80 / +0x88, searched by the entries' first byte; default
//      g_84cac5c8): kind 0 for slot k=0, 8 for k=2, 1 for k=3, [g_84ca7c40] for k=6, [g_84ca7c48] for k=7,
//      [g_84ca7c38] for k=8. The entry's byte +1 is the resource slot the rebind takes from a node.
//   5. mesh 0's primitive restart (vfunc +0x38; the default inlined as nvnCommandBufferSetPrimitiveRestart(cmd, 1,
//      0xffff)).
//   6. the drawer's own textures: slot k=6 <- drawer +0xa8, k=7 <- +0x378, k=8 <- +0x648, each bound at once.
// Per drawn record (the record loop):
//   7. the record block: the stage's uniform object (stage +0x120) member h[record+0] at the location word
//      locations[w[U+0x13a8] + 1].
//   8. the rebinds, in this order: k=0 the record's own node (record +0x28), k=2 / k=3 the entry's extras[0] / [1]
//      nodes, k=6 / k=7 / k=8 the extras[2] / [3] / [4] nodes (a null node keeps the slot as it is). A node equal to
//      the slot's last bound node is skipped; else the slot takes the node's resource for the list entry's resource
//      slot, its texture (resource +8, +8), and is bound.
// Slot k=1 (w[U+0x1288+0x24m]) is mapped but not bound here (sp+0x90; the record loop's setup overwrites it).
//
// Inputs (I, game state): the program (the shape's pass slot +0x30), its samplers and sampler ids, the material,
// U's slot table, the view entry's and the stage's uniform objects, the drawer's texture list and textures, the
// nodes' resources, the location words, the device and command buffer.
#pragma once

#include <cstdint>

#include "port/render/occlusion_gated_draw_types.h"
#include "port/terrain/ground_draw.h"
#include "port/terrain/ground_select.h"

namespace hr::port::terrain {

/// A texture object with its NVN texture id (the drawer's +0xa8 / +0x378 / +0x648, a resource's data + 8, a material
/// texture's +0x40)
struct TeraBindTexture {
    uint8_t unk_00[0x90];
    int32_t texture_id;                // +0x90 (-1: none, no bind)
};

/// One program sampler (program + 8 + 0x18 i)
struct TeraProgramSampler {
    uint32_t location;                 // +0x00 (gsys location word: the stages' slots)
    uint8_t unk_04[0xc];
    uint8_t texture_slot;              // +0x10 (the slot index into the frame's tables)
    uint8_t unk_11[0x7];
};
static_assert(sizeof(TeraProgramSampler) == 0x18);

/// The program's resource object ([program])
struct TeraProgramResource {
    uint8_t unk_00[0x90];
    const uint64_t* sampler_ids;       // +0x90: per texture slot, the sampler id (low 16 bits; 0xffff: none)
};

/// The shading program of the shape's pass ([[shape+0x68] + 0x40 pass + 0x30])
struct TeraBindProgram {
    const TeraProgramResource* res;    // +0x000
    TeraProgramSampler samplers[32];   // +0x008
    uint8_t sampler_count;             // +0x308
};
static_assert(__builtin_offsetof(TeraBindProgram, sampler_count) == 0x308);

/// A material texture ([material+0x50][slot]); its +0x40 is the texture
struct TeraMaterialTexture {
    uint8_t unk_00[0x40];
    const TeraBindTexture* texture;    // +0x40
};

/// The shape's material ([[shape+8]+0x110][h[shape+0x1a]], or [[shape+8]+0x108] + 0x80 h[shape+0x1a])
struct TeraBindMaterial {
    uint8_t unk_00[0x50];
    const TeraMaterialTexture* const* textures;   // +0x50 (per texture slot)
};

/// One entry of the drawer's texture list (S+0x88[i])
struct TeraTextureKind {
    uint8_t kind;                      // +0x0 (searched)
    uint8_t resource_slot;             // +0x1 (the node resource slot bit)
};

/// draw_deformable_model's frame tables (sp+0x198, sp+0x218, sp+0x318; 32 entries each, no bound checks: a slot or
/// byte >= 32 writes into the next table in the engine, U, not reached by the port's callers)
struct TeraBindFrame {
    int32_t sampler_of_slot[32];       // sp+0x198 (-1: the program has no sampler for the slot)
    const TeraNode* nodes[32];         // sp+0x218 (the node last bound per slot; 0 at the start)
    const TeraBindTexture* textures[32];   // sp+0x318 (0 at the start)
};

/// The seven texture slots of the shape (w[U + 0x1284 + 0x24 m + 4k] after the map test) and their list entries
struct TeraShapeSlots {
    int32_t slot0;                     // k=0 (sp+0xb0)
    int32_t slot1;                     // k=1 (sp+0x90; not bound here)
    int32_t slot2;                     // k=2 (sp+0xb8)
    int32_t slot3;                     // k=3 (sp+0xc0)
    int32_t slot6;                     // k=6 (sp+0xbc)
    int32_t slot7;                     // k=7 (sp+0xe0)
    int32_t slot8;                     // k=8 (sp+0xf8)
    const TeraTextureKind* kind0;      // sp+0x98 (kind 0)
    const TeraTextureKind* kind8;      // sp+0x48 (kind 8; slot 2)
    const TeraTextureKind* kind1;      // sp+0x70 (kind 1; slot 3)
    const TeraTextureKind* kind_c40;   // sp+0x58 ([g_84ca7c40]; slot 6)
    const TeraTextureKind* kind_c48;   // sp+0x68 ([g_84ca7c48]; slot 7)
    const TeraTextureKind* kind_c38;   // sp+0x40 ([g_84ca7c38]; slot 8)
};

/// Everything the binds read that is not a record
struct TeraBindArgs {
    const TeraBindProgram* program;
    const TeraBindMaterial* material;
    uint64_t cmd;                      // [[ctx+0x28]+0xd8] (the job holder's command buffer)
    uint64_t holder;                   // [ctx+0x28] (the mesh vfunc's argument)
    uint64_t device;                   // [[g_84cacc98]+0x170]
    const uint32_t* locations;         // [[args+0x10]+8]'s array: the location word of block b at [b + 1]
    const int32_t* unit_slots;         // U + 0x1284 + 0x24 m (m the material slot, umaddl): the nine words
    int32_t view_block;                // w[U+0x13a4] (ldrsw)
    int32_t record_block;              // w[U+0x13a8] (ldrsw)
    const render::UniformObject* view_object;     // the view entry +0x38
    const render::UniformObject* record_object;   // the stage +0x120
    const TeraTextureKind* const* kinds;          // S+0x88
    int32_t kind_count;                // w[S+0x80] (ldrsw)
    const TeraTextureKind* kind_default;          // [g_84cac5c8]
    uint8_t kind_c40, kind_c48, kind_c38;         // b[[g_84ca7c40]], b[[g_84ca7c48]], b[[g_84ca7c38]]
    const TeraBindTexture* drawer_textures[3];    // drawer +0xa8, +0x378, +0x648
    uint64_t mesh0;                    // the meshes table's entry 0 (the primitive restart vfunc's object)
    bool mesh0_restart_default;        // [[mesh0]+0x38] == [g_84cd9150]
};

/// f_8043cbf0 (program, holder, material, textures, sampler index): the texture of the sampler's slot (the frame's
/// texture, else the material's) bound at the stages of the sampler's location word, with the program's sampler id.
/// Nothing when there is no texture, its id is -1 or the sampler id's low 16 bits are 0xffff.
void tera_texture_bind(const TeraBindArgs& a, const TeraBindFrame& f, int32_t sampler);

/// 0x80436140..0x80436844: steps 1..6 (the frame is cleared first). Returns the slots for the record loop.
TeraShapeSlots tera_shape_binds(const TeraBindArgs& a, TeraBindFrame& f);

/// 0x80438144..0x804382f8: steps 7 and 8 for one drawn record (entry = the record's +0x78). false: the engine faults
/// (a rebound node without the list entry's resource slot, or a null node at k=0 / 2 / 3 that differs from the
/// slot's, or a resource without data).
bool tera_record_binds(const TeraBindArgs& a, TeraBindFrame& f, const TeraShapeSlots& s, const TeraRecord* record,
                       const TeraTextureEntry* entry);

// ---- engine functions the integration defines ----

/// pfn g_84cadb48: nvnDeviceGetTextureHandle(device, texture id, sampler id)
uint64_t tera_nvn_get_texture_handle(uint64_t device, int32_t texture_id, int32_t sampler_id);
/// pfn g_84cadb50: nvnCommandBufferBindTexture(cmd, stage, slot, handle)
void tera_nvn_bind_texture(uint64_t cmd, render::ShaderStage stage, int32_t slot, uint64_t handle);
/// pfn g_84cae768: nvnCommandBufferSetPrimitiveRestart(cmd, enable, index) (0x80436674..0x80436688)
void tera_nvn_set_primitive_restart(uint64_t cmd, uint32_t enable, uint32_t index);
/// [[mesh]+0x38](mesh, holder) when it is not the default (0x80437234)
void tera_mesh_vfunc38(uint64_t mesh, uint64_t holder);

}  // namespace hr::port::terrain
