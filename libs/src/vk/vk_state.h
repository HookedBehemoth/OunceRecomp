// The NVN state of a list: what the emitted ops set, in the layout the translator's questions and the driver banks are
// read from. A list starts from NVN's defaults (it inherits nothing from the list before it); the recording thread's
// alone. The generation counters say what changed since a draw last read it (vk_draw.cpp keeps its copies by them).
#pragma once

#include <cstdint>

#include "nn/gfx/gfx_FixedState.h"
#include "vk_internal.h"
#include "nn/gfx/gfx_Enum.h"
#include "vk_program.h"

namespace hsd {

/// NVN's stages: vertex 0, fragment 1, geometry 2, tessellation 3 / 4, compute 5; NVN2's task 6 and mesh 7
constexpr int kStages = 8;
/// The stages a bank is kept for, by NVN stage (every one; the mesh stage's draws read theirs)
constexpr int kBankStages = kStages;
/// A stage's push constants (nvnCommandBufferPushGraphicsConstants), at most: the NVN2 driver sends no more. They are root
/// table 0, which Ampere shaders read as bank 24
constexpr uint32_t kPushBytes = 0x100;
constexpr int kRootBank = 24;

struct BufBind {
    uint64_t addr = 0;
    uint64_t size = 0;
};

struct DState {
    ProgramRef prog;         // (bound last: none, or one of no stage, draws nothing)
    bool has_prog = false;   // (it has a stage)
    BufBind ubo[kStages][16]{}, ssbo[kStages][16]{};
    // (the handles' low words, which the banks hold: the graphics stages')
    uint32_t tex[kBankStages][128]{}, img[kBankStages][32]{};
    // (a deferred bind's source: the guest address of the slot's handle in the game's array, read at the guest's submit; 0:
    // immediate. Kept for the stages whose banks a draw makes)
    uint64_t tex_src[kBankStages][128]{}, img_src[kBankStages][32]{};
    uint32_t deferred[kBankStages]{};   // (slots of the stage bound deferred now)
    uint8_t push[kBankStages][kPushBytes]{};   // (the graphics stages' push constants: their root tables)
    uint32_t pushed = 0;                       // (the stages the list pushed constants for, by bit)
    // (a list that binds none draws with the defaults)
    nn::gfx::BlendTargetState blend[8];
    nn::gfx::ColorState color;
    nn::gfx::ChannelMaskState chmask;
    nn::gfx::MultisampleState ms;
    nn::gfx::PolygonState poly;
    nn::gfx::DepthStencilTestState ds;
    nn::gfx::VertexAttribState vattr[16];
    int nvattr = 0;
    nn::gfx::VertexStreamState vstream[16];
    nn::gfx::BufferRange vbuf[16]{};
    float viewport[4]{};
    float depth_near = 0.0f, depth_far = 1.0f;
    int32_t scissor[4]{};
    uint32_t stencil_value_mask[2]{0xff, 0xff}, stencil_mask[2]{0xff, 0xff}, stencil_ref[2]{0, 0};
    float poly_offset[3]{};
    float blend_color[4]{};
    bool restart = false;
    bool depth_clamp = false, raster_discard = false, render_enabled = true;
    bool conditional = false;   // (a render condition is set: the draws after it are skipped until RENDER_ENABLE)
    // (what changed: bumped by the ops)
    uint32_t bank_gen[kBankStages]{};   // (a stage's textures, samplers, images, storage buffers or push constants: its banks)
    uint32_t ubo_gen = 0;               // (any uniform buffer)
    uint32_t prog_gen = 0;
    uint32_t vi_gen = 0;    // (attributes or streams: the vertex input a draw sets)
    uint32_t dyn_gen = 0;   // (any state the dynamic state is made from)
};

/// Direct typed state updates (the recording thread)
void state_set_viewports(DState& s, int first, int n, const float (*rects)[4]);
void state_set_scissor(DState& s, int x, int y, int w, int h);
void state_set_depth_range(DState& s, float near_z, float far_z);
void state_bind_program(DState& s, vk::Program* prog, nn::gfx::ProgramStageBit stages);
void state_bind_blend(DState& s, const nn::gfx::BlendTargetState& st);
void state_bind_color(DState& s, const nn::gfx::ColorState& st);
void state_bind_channel_mask(DState& s, const nn::gfx::ChannelMaskState& st);
void state_bind_multisample(DState& s, const nn::gfx::MultisampleState& st);
void state_bind_polygon(DState& s, const nn::gfx::PolygonState& st);
void state_bind_depth_stencil(DState& s, const nn::gfx::DepthStencilTestState& st);
void state_bind_vertex_attribs(DState& s, int first, int n, const nn::gfx::VertexAttribState* st);
void state_bind_vertex_streams(DState& s, int first, int n, const nn::gfx::VertexStreamState* st);
void state_bind_vertex_buffers(DState& s, int first, int n, const nn::gfx::BufferRange* ranges);
void state_bind_uniform_buffer(DState& s, int stage, int slot, uint64_t addr, uint64_t size);
void state_bind_storage_buffer(DState& s, int stage, int slot, uint64_t addr, uint64_t size);
void state_bind_textures(DState& s, int stage, int first, int n, uint64_t src, const uint64_t* handles);
void state_bind_images(DState& s, int stage, int first, int n, uint64_t src, const uint64_t* handles);
void state_push_constants(DState& s, uint32_t stage, uint32_t offset, uint32_t size, const void* data);
void state_set_stencil(DState& s, int face, int which, int value);
void state_set_polygon_offset(DState& s, float factor, float units, float clamp);
void state_set_blend_color(DState& s, const float rgba[4]);
void state_set_primitive_restart(DState& s, bool enable);
void state_set_depth_clamp(DState& s, bool enable);
void state_set_rasterizer_discard(DState& s, bool enable);
void state_set_render_enable(DState& s, bool enable);
void state_set_render_enable_conditional(DState& s);
/// A driver bank word (c0 / c2) as the NVN driver lays it out for the graphics stage (shader-contract.md section 2,
/// "Banks")
uint32_t bank_word(const DState& s, int bank, int stage, uint32_t offset);
/// Where the handle of a driver bank word is read at the submit, for a slot bound deferred; 0: the word is what bank_word says
uint64_t bank_word_source(const DState& s, int bank, int stage, uint32_t offset);
/// The first n bytes of a graphics stage's driver bank (c0, c2) or root table (kRootBank). A stage the list pushed no
/// constants for has the console's blit block there, for a render area of w x h (shader-contract.md, "Banks")
void bank_fill(const DState& s, int bank, int stage, uint8_t* d, uint32_t n, uint32_t w, uint32_t h);

void state_stats(char* out, size_t cap, double frames);

}  // namespace hsd
