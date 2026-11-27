// Verified by line on 2026-11-27 (0 deviations fixed): verifier A against gfx_bind / gsys_blend / agl_bind /
//   vertex_bind: GfxStage, VfxGfxShader, VfxBlendStateObject, VfxDepthStateObject, VfxRasterStateObject,
//   VfxVertexState +0x04..+0x18, VfxBufferRange, VfxGfxBuffer, VfxRingBuffer +0x08..+0x20 / +0x68 / +0x88,
//   VfxEmitterBuffer; verifier B the rest against 0x812902e0..0x8129052c, 0x81256a40..0x81257044, 0x8124dcc0,
//   0x8002ceb0..0x8002d4b0, 0x812aaa90 (VfxParticleResource, VfxVariationRecord, VfxVertexBufferBind,
//   VfxTextureListEntry, VfxRingBuffer +0x10 / +0x18, VfxEmitterBlock4f0, VfxTextureBindArgs)
// The Vfx3 draw path's bind inputs (phase 2): the particle renderer resource (vtable 0x84895858) and its per-variation
// records, the engine's state objects the binds pass to NVN (blend / depth / raster objects of nn::gfx), the ring
// buffers the uniform / storage binds address, and the blocks the bind callbacks get. Offsets are byte offsets in the
// guest objects (C: the listings named at each struct). Pointers are host pointers to the handed-over copies
// (hr/port/vfx/README.md); NVN state objects are passed to the hooks by their address in the copy.
#pragma once

#include <cstddef>
#include <cstdint>

#include "port/vfx/types.h"

namespace hr::port::vfx {

/// The particle resource's vtable (slot +0x358 vfx_particle_renderer_draw 0x812902e0)
constexpr uint64_t kParticleResourceVtable = 0x84895858;

/// The g3d shader stage numbers the vfx binds pass (nvn_shader_stage_from_g3d converts them: 0 -> 0, 4 -> 1)
enum class GfxStage : uint32_t {
    kVertex = 0,
    kFragment = 4,
    kCompute = 5,                        // vfx_compute_2x1 0x81260fc0
};

/// The per-variation buffer records' kind word (+4): which bind a slot pair gets
enum class BufferKind : int32_t {
    kUniform = 3,                        // nvnCommandBufferBindUniformBuffer
    kStorage = 4,                        // nvnCommandBufferBindStorageBuffer
};

// ---- nn::gfx objects (gfx_bind_program 0x812bd9d0, gfx_bind_blend_state 0x800381e0, gfx_bind_depth_state
//      0x80105ec0, gfx_bind_polygon_state 0x812bd8e0) ----

/// nn::gfx Shader (the variation record's +0x00)
struct VfxGfxShader {
    uint8_t unk_0;
    uint8_t flags;                       // +0x01 bit 0: the caller's g3d stage bits (converted), else +0x04
    uint8_t unk_2[2];
    uint32_t stage_bits;                 // +0x04 (NVN stage bits)
    const void* program;                 // +0x08 (the NVNprogram)
};
static_assert(offsetof(VfxGfxShader, stage_bits) == 0x4);
static_assert(offsetof(VfxGfxShader, program) == 0x8);

/// A blend state object (resource +0x80; the gsys object's three at [g_84e41668]+0xef18 / +0xef40 / +0xef68)
struct VfxBlendStateObject {
    const uint64_t* blend_states;        // +0x00 (NVNblendState, 8 bytes each, one per target)
    uint8_t color_state[4];              // +0x08 (NVNcolorState, in place)
    uint8_t channel_mask_state[4];       // +0x0c (NVNchannelMaskState, in place)
    float blend_color[4];                // +0x10
    uint8_t unk_20[5];
    uint8_t blend_state_count;           // +0x25 (ldrb: 0 binds none)
};
static_assert(offsetof(VfxBlendStateObject, color_state) == 0x8);
static_assert(offsetof(VfxBlendStateObject, blend_color) == 0x10);
static_assert(offsetof(VfxBlendStateObject, blend_state_count) == 0x25);
static_assert(sizeof(VfxBlendStateObject) == 0x28);

/// DepthStateObject +0x1a
enum DepthFlag : uint16_t {
    kDepthKeepBounds = 1u << 3,          // set: no nvnCommandBufferSetDepthBounds(false, 0, 1)
};

/// A depth / stencil state object (resource +0xa8)
struct VfxDepthStateObject {
    uint8_t depth_stencil_state[8];      // +0x00 (NVNdepthStencilState, in place)
    uint32_t stencil_value_mask;         // +0x08 (front and back)
    uint32_t stencil_mask;               // +0x0c (front and back)
    uint32_t stencil_ref_back;           // +0x10
    uint32_t stencil_ref_front;          // +0x14
    uint8_t unk_18[2];
    uint16_t flags;                      // +0x1a (DepthFlag)
};
static_assert(offsetof(VfxDepthStateObject, stencil_ref_front) == 0x14);
static_assert(offsetof(VfxDepthStateObject, flags) == 0x1a);
static_assert(sizeof(VfxDepthStateObject) == 0x1c);

/// RasterStateObject +0x2d
enum RasterFlag : uint8_t {
    kRasterSampleMask = 1u << 0,         // set: nvnCommandBufferSetSampleMask(+0x1c)
    kRasterDepthClip = 1u << 1,          // clear: depth clamp on
    kRasterEnable = 1u << 2,             // clear: rasterizer discard on
    kRasterConservative = 1u << 3,       // conservative raster enable
};

/// A polygon / multisample state object (resource +0xc4)
struct VfxRasterStateObject {
    uint8_t polygon_state[4];            // +0x00 (NVNpolygonState, in place)
    uint8_t multisample_state[0x18];     // +0x04 (NVNmultisampleState, in place)
    uint32_t sample_mask;                // +0x1c
    float offset_units;                  // +0x20 (s1)
    float offset_clamp;                  // +0x24 (s2)
    float offset_factor;                 // +0x28 (s0)
    uint8_t unk_2c;
    uint8_t flags;                       // +0x2d (RasterFlag)
};
static_assert(offsetof(VfxRasterStateObject, sample_mask) == 0x1c);
static_assert(offsetof(VfxRasterStateObject, offset_factor) == 0x28);
static_assert(offsetof(VfxRasterStateObject, flags) == 0x2d);

// ---- the particle resource and its variation records (vfx_particle_renderer_draw 0x812902e0) ----

/// The record's vertex state (+0x08; gfx_bind_vertex_state 0x802a0390 gets its address)
struct VfxVertexState {
    uint8_t present;                     // +0x00 (non-zero: bound)
    uint8_t unk_1[3];
    int32_t stream_count;                // +0x04
    int32_t attrib_count;                // +0x08
    uint8_t unk_c[4];
    const void* streams;                 // +0x10 (NVNvertexStreamState[])
    const void* attribs;                 // +0x18 (NVNvertexAttribState[])
};
static_assert(offsetof(VfxVertexState, streams) == 0x10);
static_assert(sizeof(VfxVertexState) == 0x20);

/// One vertex buffer bind of a variation (+0x38, stride 0x28)
struct VfxVertexBufferBind {
    uint8_t unk_0[2];
    int16_t location;                    // +0x02 (ldursh: < 0 binds nothing)
    uint16_t buffer;                     // +0x04 (ldrh: the primitive's vertex buffer index, passed as w2)
    uint8_t unk_6[0x22];
};
static_assert(sizeof(VfxVertexBufferBind) == 0x28);

/// A slot pair with its bind kind (the variation's +0x70..+0x98; the resource's +0x58 records)
struct VfxBufferSlots {
    int8_t slot[2];                      // +0x00 vertex, +0x01 fragment (ldrsb; < 0: none)
    uint8_t unk_2[2];
    int32_t kind;                        // +0x04 (BufferKind; any other value binds nothing)
};
static_assert(sizeof(VfxBufferSlots) == 0x8);

/// One texture of the resource's list (+0xb8, stride 0x40)
struct VfxTextureListEntry {
    uint64_t sampler;                    // +0x00 (the sampler descriptor id; -1: none; ldr w for the handle)
    uint64_t texture;                    // +0x08 (the texture descriptor id; -1: the entry is skipped)
    uint8_t unk_10[0x30];
};
static_assert(sizeof(VfxTextureListEntry) == 0x40);

/// The resource's per-variation record ([res+0x40] + 0x108 * index)
struct VfxVariationRecord {
    const VfxGfxShader* shader;          // +0x000
    VfxVertexState vertex;               // +0x008
    uint8_t unk_028[0x10];
    const VfxVertexBufferBind* vertex_buffers;   // +0x038
    int32_t vertex_buffer_count;         // +0x040 (ldrsw, cbz w)
    uint8_t unk_044[4];
    uint8_t bind_vertex_buffers;         // +0x048 (== 1)
    uint8_t unk_049[0x68 - 0x49];
    int8_t view_slots[2];                // +0x068 (c13: vertex, fragment; == -1: none)
    int8_t texture_a_slots[2];           // +0x06a (the per-core texture ri+0x00)
    int8_t texture_b_slots[2];           // +0x06c (the per-core texture ri+0x08)
    int8_t texture_c_slots[2];           // +0x06e (ri+0x10)
    VfxBufferSlots eset_owner_block;     // +0x070 ([eset+0x378] + 0xe8)
    VfxBufferSlots eset_block;           // +0x078 (eset + 0x1d8)
    VfxBufferSlots emitter_owner_block;  // +0x080 ([em+0x88] + 0xc8)
    VfxBufferSlots emitter_block;        // +0x088 (em + 0x1b8)
    VfxBufferSlots emitter_block_4f0;    // +0x090 (em + 0x4f0, 0x1d0 bytes)
    VfxBufferSlots emitter_block_288;    // +0x098 (em + 0x288, its copy by the emitter kind)
    const int8_t* texture_slots;         // +0x0a0 (two per list entry)
    uint8_t unk_0a8[0x10];
    const VfxTextureListEntry* textures; // +0x0b8
    int32_t texture_count;               // +0x0c0 (ldrsw, cbz w)
    uint8_t unk_0c4[0x108 - 0xc4];
};
static_assert(offsetof(VfxVariationRecord, vertex) == 0x8);
static_assert(offsetof(VfxVariationRecord, vertex_buffers) == 0x38);
static_assert(offsetof(VfxVariationRecord, bind_vertex_buffers) == 0x48);
static_assert(offsetof(VfxVariationRecord, view_slots) == 0x68);
static_assert(offsetof(VfxVariationRecord, eset_owner_block) == 0x70);
static_assert(offsetof(VfxVariationRecord, emitter_block_288) == 0x98);
static_assert(offsetof(VfxVariationRecord, texture_slots) == 0xa0);
static_assert(offsetof(VfxVariationRecord, textures) == 0xb8);
static_assert(offsetof(VfxVariationRecord, texture_count) == 0xc0);
static_assert(sizeof(VfxVariationRecord) == 0x108);

/// The particle renderer's resource ([r+0x190], vtable kParticleResourceVtable)
struct VfxParticleResource {
    uint64_t vtable;                     // +0x00
    int8_t variation_index[0x38];        // +0x08 (by the selector ri+0xac, sxtw: may read past; < 0: no draw state)
    const VfxVariationRecord* variations;    // +0x40
    uint8_t unk_48[0x10];
    const VfxBufferSlots* particle_blocks;   // +0x58 (per variation index: the particle buffer em + 0x2e0)
    uint8_t unk_60[0x10];
    VfxPrimitive* primitive;             // +0x70 (when no +0x370 module gives one)
    uint8_t unk_78[8];
    VfxBlendStateObject blend;           // +0x80
    VfxDepthStateObject depth;           // +0xa8
    VfxRasterStateObject raster;         // +0xc4
    uint8_t unk_f4[4];
    uint64_t view_block_alignment;       // +0xf8 (the c13 copy's alignment in the core ring buffer)
};
static_assert(offsetof(VfxParticleResource, variations) == 0x40);
static_assert(offsetof(VfxParticleResource, particle_blocks) == 0x58);
static_assert(offsetof(VfxParticleResource, primitive) == 0x70);
static_assert(offsetof(VfxParticleResource, blend) == 0x80);
static_assert(offsetof(VfxParticleResource, depth) == 0xa8);
static_assert(offsetof(VfxParticleResource, raster) == 0xc4);
static_assert(offsetof(VfxParticleResource, view_block_alignment) == 0xf8);

// ---- buffers ----

/// The address descriptor the uniform / storage binds take (&{address, extra}; f_812c3500 passes the address on)
struct VfxBufferRange {
    uint64_t address;                    // +0x0 (GPU address)
    uint64_t extra;                      // +0x8 (unused by the bind)
};

/// The gfx buffer record (gfx_buffer_map 0x800a8df0 / gfx_buffer_flush_cached 0x800a9510)
struct VfxGfxBuffer {
    uint8_t unk_0;
    uint8_t flags;                       // +0x01 bit 1: CPU cached (flushed after a write)
    uint8_t unk_2[6];
    uint64_t nvn_buffer;                 // +0x08 (the NVNbuffer, opaque)
};
static_assert(offsetof(VfxGfxBuffer, nvn_buffer) == 0x8);

/// A ring buffer: the per-core block (sys+0x718, stride 0x1d0) the c13 copy goes to, and the eset / emitter owner
/// blocks ([eset+0x378]+0xe8, eset+0x1d8, [em+0x88]+0xc8) whose copies the c14 binds address
struct VfxRingBuffer {
    uint8_t unk_00[8];
    uint64_t stride;                     // +0x08 (bytes per copy)
    uint64_t base;                       // +0x10 (GPU address of copy 0)
    uint64_t extra;                      // +0x18 (the descriptor's second word)
    VfxGfxBuffer buffer;                 // +0x20
    uint8_t unk_30[0x38];
    uint64_t size;                       // +0x68 (bytes bound / the core block's capacity per copy)
    uint8_t unk_70[0x18];
    uint64_t flush_size;                 // +0x88
};
static_assert(offsetof(VfxRingBuffer, buffer) == 0x20);
static_assert(offsetof(VfxRingBuffer, size) == 0x68);
static_assert(offsetof(VfxRingBuffer, flush_size) == 0x88);

/// An emitter buffer (em+0x1b8, +0x288, +0x2e0): copies of +0x08 bytes from +0x10, +0x30 bytes bound
struct VfxEmitterBuffer {
    uint8_t unk_00[8];
    uint64_t stride;                     // +0x08
    uint64_t base;                       // +0x10
    uint64_t extra;                      // +0x18
    uint8_t unk_20[0x10];
    uint64_t size;                       // +0x30
};
static_assert(offsetof(VfxEmitterBuffer, size) == 0x30);

/// The emitter's block at +0x4f0 (vfx_emitter_c14_write binds 0x1d0 bytes of copy w7)
struct VfxEmitterBlock4f0 {
    uint8_t unk_00[0x20];
    uint64_t base;                       // +0x20
    uint64_t extra;                      // +0x28
    uint64_t stride;                     // +0x30
};
static_assert(offsetof(VfxEmitterBlock4f0, stride) == 0x30);

// ---- the bind callbacks' blocks ----

/// The system texture callbacks' block (sys+0x950 / +0x958; f_81256bc0 sp+8)
struct VfxTextureBindArgs {
    VfxSystem* system;                   // +0x00 (ri+0x38)
    VfxCameraBlock* camera;              // +0x08 (ri+0x68)
    int32_t core;                        // +0x10 (ri+0xa4)
};

}  // namespace hr::port::vfx
