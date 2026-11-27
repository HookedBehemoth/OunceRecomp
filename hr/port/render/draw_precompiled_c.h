// UNVERIFIED: not yet verified line by line
//
// Translation unit: 0x80296540..0x80296c30 (417 instructions), one function; ubo_object_bind 0x80296c30 (not ported,
// a hook of render/instance_drawers.h) follows it directly. Likely original unit (I): the uniform object binder's
// neighbourhood; the function itself is the instanced shape item's loop of drawer index 0x10c (render/instance_drawers.h)
// emitted outside the loop region with its per-instance draw inlined.
//
// draw_precompiled_c is entry 0x10c of the drawer table 0x84c304a0 (its only reference, C): the visible list
// (kContextBit8) with the per-instance draw of key 34 (kPrecompiledList | kMaskSel80: the query block and its slot
// count passed; 0x80523890 out of line). Its calls (C, the listing's call sites): the geometry mode (inline:
// f_835c3140), draw_material_bind, ubo_object_bind (called), [[M]+0x1e8], nvnCommandBufferResetCounter,
// nvnCommandBufferCallCommands with the inline list copy (memcpy), nvnBufferGetAddress, nvnCommandBufferReportCounter.
// The port is draw_instance_loop<0x10c> (I: the same behaviour; the inlined per-instance draw not compared with
// 0x80523890 line by line, which the port reaches through instance_draw_call).
#pragma once

#include "port/render/instance_drawers.h"

namespace hr::port::render {

/// draw_precompiled_c 0x80296540 (X, ctx, SI, lod, mask)
int32_t draw_precompiled_c(const InstanceDrawSet& set, InstanceDrawContext& ctx, const ShapeItem& item, int32_t lod,
                           uint32_t mask);

}  // namespace hr::port::render
