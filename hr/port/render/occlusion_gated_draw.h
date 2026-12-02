// The uniform bind draw_occlusion_gated_b 0x800955a0 inlines for each instance (occlusion_gated_draw.cpp). The function
// itself is libs' gsys::DrawOcclusionGated (gsys_InstanceDraw.cpp).
#pragma once

#include <cstdint>

#include "port/render/occlusion_gated_draw_types.h"

namespace hr::port::render {

// ---- hooks: engine functions the integration defines --------------------------------------------------------------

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
/// The member `element` of the object's current copy bound at the stages and slots the location word names, on the
/// given command buffer (inlined in draw_deformable_model for the view block (0x804362bc..0x80436414) and the record
/// block (0x8043815c..0x80438284))
void uniform_object_bind_location(const UniformObject& obj, uint64_t cmd, uint32_t element, uint32_t location);

}  // namespace hr::port::render
