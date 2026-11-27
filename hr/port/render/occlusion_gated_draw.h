// Verified against 0x800955a0 .. 0x80099440 by line on 2026-11-27: 0 deviations fixed
//
// Translation unit: render/ is one engine neighbourhood, 0x8007fe60..0x800acf98 (render/job_scheduler,
// render/job_record, render/cull_cpu_shapes: the functions in it lie 0-8 apart, the gaps are the huge functions). This
// file covers draw_occlusion_gated_b 0x800955a0..0x80099440 (3752 instructions; inside render/job_record's span, a file
// of its own because of its size). Likely original unit (I): the render job recorder of the engine's graphics system,
// the instanced shape item's drawer next to render_job_record's record loop.
//
// draw_occlusion_gated_b is the drawer (vtable slot +0x58) of the shape items of vtable 0x84c324d0, the instanced
// shape items (shape_item_create_b 0x8051df30, h[SI+0x5c] = 1; I). The record loop calls it in place of its own draw
// (render_job_record's item_draw_self, 0x800876f8). It picks one of 512 drawers of the model's instance set X =
// [[SI+8]+0x48] from the table 0x84c304a0 by nine bits of the job (the path flags, the context's flags, the pass, LOD
// 0's precompiled list) and inlines the three that draw the view's visible list with precompiled lists: the plain
// loop (draw_visible_list_loop 0x80861440), the queried loop (0x807cfa00: each instance's draw counted into its query
// slot) and the gated loop (0x808ef6b0: each instance drawn under conditional render on its query slot, then queried
// again). Every other entry is called (instance_set_drawer_call).
#pragma once

#include <cstdint>

#include "port/cull/instances_view.h"
#include "port/cull/visible_list.h"
#include "port/render/job_record.h"
#include "port/render/occlusion_gated_draw_types.h"

namespace hr::port::render {

// ---- hooks: engine functions and handle lookups the integration defines -------------------------------------------
// Reused from render/job_record.h: draw_material_bind, command_set_geometry_mode ([[g_84cae798]]: the same pfn slot
// 0x84d67d90), model_blocks_per_view, command_call_list ([[g_84cadab0]]), command_reset_counter ([[g_84cadad0]] =
// nvnCommandBufferResetCounter(cmd, 1); inline 0x8001054c), command_report_counter ([[g_84cadad8]] =
// nvnCommandBufferReportCounter(cmd, 1, address); the queried loop calls the same pfn slot 0x84d67f58 directly) and
// block_buffer_gpu_address ([[g_84ca9c40]] = nvnBufferGetAddress; here the pfn slot 0x84d674a8 directly).

/// The host instance set of DrawModel::unk_48 ([[SI+8]+0x48], 0x80095614: X)
const cull::InstanceSet* instance_set_from_handle(uint64_t handle);
/// The host uniform object of VisibleEntry::unk_00
const UniformObject* uniform_object_from_handle(uint64_t handle);
/// The host query block of VisibleEntry::query_block (nullptr for 0: the code tests the pointer)
QueryReportBlock* query_report_block_from_handle(uint64_t handle);

/// A drawer entry with DrawerEntry::kVirtual (none in the table, C): [[X + this_adjust] + offset] (0x80096d14)
uint64_t instance_set_virtual_drawer(const cull::InstanceSet* set, int64_t this_adjust, uint64_t offset);
/// The tail call `br x5` (0x800962b8) for every drawer not inlined: function(X + this_adjust, ctx, SI, lod, mask).
/// Entry 0x008 is draw_bind_object_ubo 0x800715e0, entry 0x10c draw_precompiled_c 0x80296540, the other 507 the
/// instance loops 0x8366d820..0x836a8ac0 (draw_instance_loop 0x83670280 among them: 135-140 instructions each, they
/// walk X's instances (+0x10, count +0x22), not the visible list, test Instance::flags kDraw, the view mask bit, unk_80
/// & mask, optionally a sphere against the view, bind the instance's uniform objects and draw the LOD; not ported)
void instance_set_drawer_call(uint64_t function, const cull::InstanceSet* set, int64_t this_adjust,
                              InstanceDrawContext* ctx, const ShapeItem* item, uint32_t lod, uint32_t mask);

/// [[obj]+0x28](obj) when it is neither kUboAlignmentGet nor kSsbAlignmentGet: the block alignment
uint32_t uniform_object_alignment(uint64_t function, const UniformObject* obj);
/// [[obj]+0x50](obj, cmd, stage, slot, address, size) when it is neither kUniformBlockBind nor kStorageBlockBind
void uniform_object_bind(uint64_t function, const UniformObject* obj, uint64_t cmd, ShaderStage stage, int32_t slot,
                         uint64_t address, uint64_t size);
/// nvnCommandBufferBindUniformBuffer ([[g_84cadb38]] / [[0x84d67c78]], the same pfn slot): cmd+0x10 = 1 is stored
/// first; for the stages vertex, fragment, geometry, task, mesh the engine writes the method words inline instead when
/// w[[g_84ca2dd8]] != 0 and 0x14 bytes are free (it writes 0xc bytes for size 0), e.g. 0x80096df8..0x80096e44;
/// compute and stage 8 always call
void command_bind_uniform_buffer(uint64_t cmd, ShaderStage stage, int32_t slot, uint64_t address, uint64_t size);
/// nvnCommandBufferBindStorageBuffer ([[g_84cadb40]] / [[0x84d67ca0]], the same pfn slot); no inline form, no store
void command_bind_storage_buffer(uint64_t cmd, ShaderStage stage, int32_t slot, uint64_t address, uint64_t size);
/// nvnCommandBufferSetRenderEnable ([[g_84cae868]], (cmd, kRenderEnable)): cmd+0x10 = 1 stored first; inline word
/// 0x80010e2a when w[[g_84ca2dd8]] != 0 and room (0x80096cf4)
void command_set_render_enable(uint64_t cmd, uint32_t enable);
/// nvnCommandBufferSetRenderEnableConditional ([[g_84cae870]], (cmd, kConditionalRenderMode, address)): cmd+0x10 = 1
/// stored first; inline 0xa0030e2c + the address words when w[[g_84ca2dd8]] != 0 and room (0x80096830)
void command_set_render_enable_conditional(uint64_t cmd, uint32_t mode, uint64_t address);

// ---- draw_occlusion_gated_b 0x800955a0 ----------------------------------------------------------------------------

/// 0x800955c4..0x80095658: the drawer index (see DrawerIndex)
uint32_t drawer_index(const ShapeItem& item, const DrawContext& ctx, uint32_t draw_flags);

/// draw_occlusion_gated_b(SI, ctx, lod, draw flags) with the drawer table (file data, kDrawerTableEntries entries)
void draw_occlusion_gated_b(const ShapeItem& item, InstanceDrawContext& ctx, uint32_t lod, uint32_t draw_flags,
                            const DrawerEntry* table);

/// The inline uniform bind of one instance (each loop's copy, e.g. 0x80095ff0..0x80096118 and the out-of-line
/// blocks): the member `element` of the object's current copy bound at the stages and slots the location word names
void instance_uniform_bind(const InstanceDrawContext& ctx, const UniformObject& obj, uint32_t element,
                           uint32_t location);
/// The same bind on a given command buffer (instance_uniform_bind is this with [[ctx+0x28]+0xd8]); also inlined
/// in draw_deformable_model for the view block (0x804362bc..0x80436414) and the record block (0x8043815c..0x80438284)
void uniform_object_bind_location(const UniformObject& obj, uint64_t cmd, uint32_t element, uint32_t location);

/// The inlined drawers over the view's visible list: the plain loop (entry 0x00c), the queried loop (0x08c), the
/// gated loop (0x14c). mask is the call's w4 (InstanceDrawContext::instance_mask, or 1 for 0).
void draw_visible_list_loop(const cull::InstanceSet& set, InstanceDrawContext& ctx, const ShapeItem& item,
                            uint32_t mask);
void draw_visible_list_queried(const cull::InstanceSet& set, InstanceDrawContext& ctx, const ShapeItem& item,
                               uint32_t mask);
void draw_visible_list_gated(const cull::InstanceSet& set, InstanceDrawContext& ctx, const ShapeItem& item,
                             uint32_t mask);

}  // namespace hr::port::render
