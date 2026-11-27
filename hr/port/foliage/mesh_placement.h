// UNVERIFIED: vegetation_mesh_placement 0x808833e0..0x80884a04 (whole function), checked by tests/mesh_placement
//
// Translation unit (I): vegetation_mesh_placement 0x808833e0 (1418 instructions), one function, called by
// cull_pass_vegetation 0x808832f0 once per item (after the grid draw-list dispatch when C+0x138 bit 13 is set). The
// gates and variation choices are mesh_placement_variation.cpp's (vegetation_mesh_placement_choices, called here);
// this file adds what follows each choice: the program bind, the named binds, the textures, the flush of the
// dispatched list's block and the indirect dispatch, in the engine's order.
//
// Hooks (types.h FoliageHooks), each one engine call: program_bind (shader_program_bind 0x802a1760), ubo_bind_named
// (cull_ubo_bind_named 0x80583170), header_bind_named (cull_header_bind_named 0x805848d0, label x4), list_bind_named
// (cull_list_bind_named 0x80585c40, x4 = 0), texture_bind (shader_program_texture_bind 0x802a67c0), env_block_claim
// (the inline ldset [env+0xc0]), env_block_write (ubo_env_block_write 0x808a3050), dispatch_indirect / barrier (the
// NVN pfns [g_84cad928] / [g_84cadaa8] on [cmd+0xd8]), block_flush_for_read / block_barrier / block_alignment (a
// block's vfuncs +0x10 / +0x58 / +0x28 when not the image defaults). Every bound object is passed as its guest
// address (object + offset as the engine computes it); the list of names and objects is in mesh_placement.cpp.
#pragma once

#include "port/foliage/cull_dispatch.h"
#include "port/foliage/mesh_placement_variation.h"
#include "port/foliage/types.h"

namespace hr::port::foliage {

/// Object a's ([C+0x340]) SsboMeshTemp lists the second pass dispatches from (0x28-byte Lists; the ring at list +0x10
/// index, +0x18 count, +0x20 the 0x90 blocks). Blocks are needed for the rings the dispatch reads.
struct MeshTempLists {
    ObjectRing groups[4];   // a + 0x70 + g * 0x28 (ring at +0x80 + g * 0x28): g 0 / 1 the Undergrowth4 / 8 groups,
                            // 3 LowTree (+0xe8, ring +0xf8); 2 is not read (Ornament binds no SsboMeshTemp)
    ObjectRing turf;        // a + 0x610 (ring +0x620)
};

/// vegetation_mesh_placement 0x808833e0 (ctx, cmd, pipeline). `in.ctx->mesh_objects` is object a; `in.ctx->scene`
/// needs its grid records' draw_list rings (records 0, 1, 3) and its draw_lists' rings filled with blocks;
/// `textures` is the impostor texture 0's source (here X+0x30 == 1, cmp #1 at 0x808834a4, where cull_dispatch_lists
/// tests bit 0); `pipe` gives [a2+0xf0] (texture 1), [a2+0x598] (Env) and a2 itself (ubo_env_block_write's x0).
void vegetation_mesh_placement(const DispatchInputs& in, GuestAddr cmd, const PipelineInputs& pipe,
                               const ImpostorTextureSource& textures, const MeshTempLists& temps, FoliageHooks& hooks);

}  // namespace hr::port::foliage
