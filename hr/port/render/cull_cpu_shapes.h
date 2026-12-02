// The block writers of the cull_cpu_shapes unit (0x8009b7b0..0x800acf98) that live ports still declare against. Their
// code and the cull_cpu_shapes function 0x8009bb80 run on libs: gsys_ShapeCull, nn::g3d's MaterialObj / ShapeObj (the
// port retired 2026-12-02; the tests cull_shapes, cull_shapes_blocks, material_copy_write, shape_world_block and
// lod_seed_write check libs against the engine).
#pragma once

#include <cstdint>

#include "port/block/types.h"
#include "port/render/cull_cpu_shapes_types.h"

namespace hr::port::render {

using block::Mat44;
using block::Material;
using block::MemberTable;
using block::ShapeInstance;
using block::ShapeModel;
using block::ShapeUnit;

/// The integration: pfn_nvnBufferMap (gfx_buffer_map's call), the CPU address of the buffer's memory
uint8_t* nvn_buffer_map(uint64_t nvn_buffer);

/// The integration: pfn_nvnBufferFlushMappedRange (gfx_buffer_flush_cached's call)
void nvn_buffer_flush_mapped_range(uint64_t nvn_buffer, uint64_t offset, uint64_t size);

/// The integration: shape_weights_write 0x814e7dc0 (item, copy): the key shape blend into the item's per-copy vertex
/// buffers (not c4). Ported as block::shape_weights_write (block/shape_weights.h, its ShapeWeightsItem read from the
/// same item)
void shape_weights_write(block::ShapeItem* item, uint32_t copy);

/// ubo_material_copy_write 0x8009b7b0: copy `copy` of the material's c5 brought up to date
void ubo_material_copy_write(Material& mat, uint32_t copy);

/// shape_world_write_billboard 0x8009b8a0 (model, view, V, copy)
void shape_world_write_billboard(ShapeModel& model, uint32_t view, const Mat44& v, uint32_t copy);

/// shape_world_write_units 0x8009ba60 (model, copy)
void shape_world_write_units(ShapeModel& model, uint32_t copy);

/// shape_unit_seed_write 0x800a87a0 (s0 the seed, unit)
void shape_unit_seed_write(float s0, ShapeUnit& unit, const MemberTable& tab);

/// shape_block_lod_seed_write 0x800a9540, the +0x34 store for one instance: (float)hash * 2^-32 into member 2 of the
/// instance's next ring copy
void shape_instance_seed_store(ShapeInstance& inst, const MemberTable& tab);

}  // namespace hr::port::render
