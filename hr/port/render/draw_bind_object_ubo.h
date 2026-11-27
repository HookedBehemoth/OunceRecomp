// UNVERIFIED: not yet verified line by line
//
// Translation unit: 0x800715e0..0x80072960 (1247 instructions), one function with no ported neighbour (render/
// job_scheduler starts at 0x8007fe60). Likely original unit (I): none of its own: the instanced shape item's loop of
// drawer index 0x008 (render/instance_drawers.h) emitted outside the loop region with its callees inlined.
//
// draw_bind_object_ubo is entry 0x008 of the drawer table 0x84c304a0 (its only reference, C): the instance walk with
// the per-instance draw instance_lod_list_draw (kPrecompiledList alone). Its calls (C, the listing's call sites): the
// geometry mode (nvnCommandBufferSetGeometryProcessingMode inline: f_835c3140), draw_material_bind, the uniform object's
// alignment and bind slots with nvnCommandBufferBindUniformBuffer / BindStorageBuffer inline (ubo_object_bind
// 0x80296c30 inlined), [[M]+0x1e8], nvnCommandBufferCallCommands and the inline list copy with memcpy
// (instance_lod_list_draw 0x836a8e40 inlined). The port is draw_instance_loop<8> (I: the same behaviour; the inlined
// bodies not compared with the out-of-line ones line by line).
#pragma once

#include "port/render/instance_drawers.h"

namespace hr::port::render {

/// draw_bind_object_ubo 0x800715e0 (X, ctx, SI, lod, mask)
int32_t draw_bind_object_ubo(const InstanceDrawSet& set, InstanceDrawContext& ctx, const ShapeItem& item, int32_t lod,
                             uint32_t mask);

}  // namespace hr::port::render
