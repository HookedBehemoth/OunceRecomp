// UNVERIFIED (no line-by-line verification yet). Differential test: tests/shape_weights (the engine's 0x814e7dc0 with
//   its dispatchers and kernels under unicorn, bitwise).
//
// Translation unit: 0x814e6ec0..0x814e9f90 in part: vertex_format_components 0x814e6ec0, shape_weights_write
// 0x814e7dc0, its two dispatchers shape_weights_set 0x814e8060 / shape_weights_add 0x814e8270 and their 18 kernels
// 0x814e87e0..0x814e9f90 (shape_world_block_write 0x814e86b0 lies between them: block/shape_world_block.h). Likely
// original unit (I): the g3d shape object's key shape (blend shape) blending, by what it does: the shape's
// per-copy vertex buffers become the weighted sum of its key shapes' vertex attributes.
//
// shape_weights_write (item, copy): for each of the 18 attribute slots of the shape's key table (row 0, bytes 0..17,
// is the base shape: an attribute index + 1, 0 = no attribute) whose output buffer exists, the output buffer's copy
// `copy` is mapped (invalidated once per buffer when CPU cached) and, when the shape has key shapes, every key k whose
// weight is not below 0.001 in magnitude (a NaN weight is not skipped) and that has the slot (row k of the table)
// writes the slot's attribute in that copy: the first such key sets it (weight × the key's value), each later one
// adds weight × its value. The value types follow the base attribute's format (vertex_format_components and the
// kernels below); the key's own format is not read. A slot no key writes keeps the copy's previous bytes. Last each
// buffer touched is flushed (when CPU cached).
//
// Callers: shape_world_write_units 0x8009ba60 (render/cull_cpu_shapes.h) at 0x8009bae8, for an item whose flags have
// both bits of ShapeItemFlag::kWeights; f_814e7dc0 itself gates on flag bit 1 (ShapeWeightsFlag::kEnabled).
//
// Inputs (owners): the item's flags, weights and output buffers: engine (the model unit's setup) for the buffers,
// game logic for the weights (the shape animation: a capture's); the key table, the key count, the vertex attributes,
// the source buffers (the key shapes' vertex data), the buffer sizes and strides and the vertex count: file (bfres,
// FSHP / FVTX and the key shape data), set up by the engine. Nothing here is computed from other ports.
//
// Not ported (hooks below): the NVN procs (nvnBufferMap, nvnBufferInvalidateMappedRange, nvnBufferFlushMappedRange),
// nn::detail::UnexpectedDefaultImpl (an unknown format: vertex_format_components and the dispatchers fault there).
// f_80021a00, the mapping's release, is a bare ret: not called.
#pragma once

#include <cstdint>

#include "port/block/types.h"

namespace hr::port::block {

/// A vertex attribute (0x10 bytes, [V+0x08] + 0x10 i). Owner: file (FVTX attribute)
struct VertexAttr {
    uint32_t format = 0;    // +0x08: the attribute format (0x201 .. 0x1905; see vertex_format_components)
    uint16_t offset = 0;    // +0x0c: the byte offset in the vertex
    uint8_t buffer = 0;     // +0x0e: the vertex buffer index
};

/// The shape's vertex data V = [res+0x10] as shape_weights_write reads it. Owner: file / engine (model setup)
struct ShapeVertexData {
    const VertexAttr* attrs = nullptr;            // +0x08
    const GfxBuffer* const* sources = nullptr;    // +0x28: per buffer index, its record (the key shapes' data)
    const uint32_t* sizes = nullptr;              // +0x30: per buffer index (0x10-byte entries, w +0): the bytes
    const int32_t* strides = nullptr;             // +0x38: per buffer index (0x10-byte entries, w +0): the stride
    uint8_t buffer_count = 0;                     // +0x4d
    uint32_t vertex_count = 0;                    // +0x50
};

/// The shape resource ([item+0]) as shape_weights_write reads it. Owner: file
struct ShapeWeightsRes {
    const ShapeVertexData* vertex = nullptr;      // +0x10
    const uint8_t* key_table = nullptr;           // +0x28: 20 bytes per key (row 0 the base); slot s of key k at
                                                  //        20 k + s, attribute index + 1 (0: none)
    uint8_t key_count = 0;                        // +0x5c
};

/// The item ([model+0x28] + 0x70 i, the same object as ShapeItem) as shape_weights_write reads it
struct ShapeWeightsItem {
    const ShapeWeightsRes* res = nullptr;         // +0x00
    uint8_t flags = 0;                            // +0x08 (the low byte of ShapeItem::flags): ShapeWeightsFlag
    const float* weights = nullptr;               // +0x28: one per key (game logic: the shape animation)
    const GfxBuffer* const* outputs = nullptr;    // +0x48: per buffer index, null or its copies (0x48 bytes each)
};

namespace ShapeWeightsFlag {
constexpr uint8_t kEnabled = 1u << 1;   // tested first (tbz #1): clear does nothing (meaning beyond that unknown)
}  // namespace ShapeWeightsFlag

constexpr int kShapeWeightsSlots = 18;        // the slots of a key table row (0x12)
constexpr int kShapeWeightsRowBytes = 20;     // a key table row (0x14)

/// vertex_format_components 0x814e6ec0: the components of an attribute format (1..4); an unknown format faults
/// (shape_weights_unexpected)
int32_t vertex_format_components(uint32_t format);

/// shape_weights_write 0x814e7dc0 (item, copy)
void shape_weights_write(const ShapeWeightsItem& item, uint32_t copy);

/// The integration: pfn_nvnBufferMap (gfx_buffer_map 0x800a8df0's call), the CPU address of the buffer's memory
uint8_t* shape_weights_map(uint64_t nvn_buffer);
/// The integration: pfn_nvnBufferInvalidateMappedRange (f_812bd450 gfx_buffer_invalidate_cached's call)
void shape_weights_invalidate(uint64_t nvn_buffer, uint64_t offset, uint64_t size);
/// The integration: pfn_nvnBufferFlushMappedRange (gfx_buffer_flush_cached 0x800a9510's call)
void shape_weights_flush(uint64_t nvn_buffer, uint64_t offset, uint64_t size);
/// The integration: nn::detail::UnexpectedDefaultImpl (an attribute format no kernel takes). Must not return.
[[noreturn]] void shape_weights_unexpected(uint32_t format);

}  // namespace hr::port::block
