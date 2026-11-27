// Verified against the engine's builders by differential test (tests/primitive_shapes: the builders under emulation from
// the image, every produced byte, descriptor word and NVN vertex-state call compared) on 2026-11-27: 0 deviations.
//
// The engine's primitive shapes object PS = [[g_84ca9c30]] (agl::PrimitiveShape: created by f_80c4b2e0 0x80c4b2e0,
// constructor f_80c4b4f0, filled by f_8090b360 from dta_create 0x80c4a500) and the vertex arrays of
// VA = [[g_84ca9c38]] (agl_primitive_shapes_init 0x80905430, dta_create 0x80c4a530): the parts pass_occlusion_depth
// 0x802ad740 and the occlusion queries f_80684b20 draw. Pure functions: the bytes the GPU reads and the descriptors.
//
// Objects (C, the listings):
//  - A vertex buffer object (agl, 0x128 bytes; constructor f_80c4bdc0): +0x38 sixteen stream elements of 12 bytes
//    {u32 NVN format, u32 offset, u8 +8, u8 +9 instanced} (constructed {1, 0, 0, 0}; +0xa..+0xb never written),
//    +0x118 stride, +0x11c vertex count = size / stride, +0x120 size (f_80906bd0 0x80906bd0, which also makes the NVN
//    buffer over the block).
//  - An index mesh (0x68 bytes; constructor f_80c4bd90: +8 = 1, +0xc = 4): +8 index type (0 u8, 1 u16, 2 u32),
//    +0xc NVN draw primitive (4 triangles, 1 lines), +0x30 index count, +0x34 bytes an index ([0x83f49528 + 4 type]:
//    1, 2, 4), +0x38 the NVN buffer (agl_index_buffer_setup 0x8090ca10 (mesh, span, type, count)).
//  - A vertex array (0x1e0 bytes, VA + 8 + 0x1e0 n): +0x08 + 0x10 i slot i's vertex buffer, +0x10 + 0x10 i its
//    element index (i8), +0x11 + 0x10 i its buffer index (i8); +0x108 buffer count, +0x110 the buffer array; +0x11c
//    16 NVNvertexAttribState, +0x160 16 NVNvertexStreamState (the states VA+0x124 / VA+0x168 for VA+8).
//
// What is built, in order:
//  1. The box, f_8090df00 (PS): 24 vertices (6 faces x 4; the cube +-0.5, per-face normal, uv 0/1) each packed by
//     agl_vertex_pack 0x8090ea70 into 8 halves {position xyz, normal xyz, uv} (0x8090df7c..0x8090e3d4), copied to
//     PS+0x578's block, vertex buffer PS+0x638 stride 0x10, size 0x180 (0x8090e874); elements {0x29 RGBA16F, 0},
//     {0x29, 6}, {0x11 RG16F, 0xc}, each +8 = 1 (0x8090e8bc..0x8090e8e0). Mesh PS+0x760: the 0x24 bytes at
//     0x83f4975e as u8 indices (0x8090e910..0x8090e960), primitive the constructor's 4; mesh PS+0x7c8: the 0x30 bytes
//     at 0x83f49782, u8, primitive 1 (0x8090e9d0..0x8090ea4c).
//  2. The unit cylinder, f_8090bd80: vertex buffer PS+0x2298 by f_809105a0 (0x262 vertices of 8 halves, stride 0x10,
//     size 0x2620; the same elements, 0x80910c08..0x80910c30): radius 0.5, y from 0.5 to -0.5, 32 around: top centre,
//     top rim (normal +y), 17 side rings (normal radial), bottom rim (normal -y), bottom centre. Meshes by f_8090cbd0
//     (mesh, span, mode, level), step 1 << level, u16: PS+0x23c0 + 0x68 k triangles level k, PS+0x24f8 + 0x68 k lines
//     level k (k = 0..2).
//  3. The vertex arrays: f_80905310 (array, 1, heap) (one buffer), f_80905a80 (array, slot, vertex buffer, element)
//     per slot, f_80905cc0 (array) (the NVN states). VA+8: slot 0 = element 0 of PS+0x638 (0x80905458..0x80905484);
//     VA+0x5a8: slots 0, 1 = elements 0, 1 of PS+0x2298 (0x80905510..0x8090554c).
//
// Float math: agl_vertex_pack's float -> half (and f_809105a0's inline copies): truncating, no rounding, NaN kept
// quiet/signalling by mantissa bit 22. The angles ((float)i * [0x83e600e4] (2 pi)) * 0.03125 (ucvtf, fmul, fmul), then
// math_cosf 0x8574b240 / math_sinf 0x85751760 through the PLT (0x83c61d60 / 0x83c61d50): math/sincosf.h's port gives
// the same words on all 32 angles (compared in the test), so it stands for both. The ring heights (float)r * -0.0625
// + 0.5 are fmul then fadd (0x809107cc, 0x809107d0), not fused.
//
// Not reproduced (engine detail outside the bytes): the block allocation ubo_object_block_alloc_b 0x80522910 and
// span 0x8090ba80, the NVN buffer objects (nvnBufferInitialize over the block) and their flush; f_80905cc0's
// SetDivisor on stream -1 (an instanced element whose slot found no buffer: it writes VA+0x158, attribute state 15),
// which the shape arrays never reach (one buffer each).
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace hr::port::render {

/// One stream element of a vertex buffer object (VB+0x38 + 0xc i)
struct PrimitiveVertexElement {
    uint32_t format = 1;     // +0: NVN format (0x29 RGBA16F, 0x11 RG16F; the constructor's 1)
    uint32_t offset = 0;     // +4: byte offset in the vertex
    uint8_t b8 = 0;          // +8: 1 for the set elements (not read by the vertex array)
    uint8_t instanced = 0;   // +9: 1 = the stream gets divisor 1 (f_80905cc0 0x80905f0c)
    bool operator==(const PrimitiveVertexElement&) const = default;
};

/// A vertex buffer object: its block's bytes and descriptor
struct PrimitiveVertexBuffer {
    std::vector<uint8_t> bytes;                       // the block the NVN buffer covers (size bytes)
    uint32_t stride = 0;                              // +0x118
    uint32_t count = 0;                               // +0x11c
    uint32_t size = 0;                                // +0x120
    std::array<PrimitiveVertexElement, 16> elements;  // +0x38
};

/// An index mesh
struct PrimitiveIndexMesh {
    uint32_t index_type = 1;     // +0x08: 0 u8, 1 u16, 2 u32
    uint32_t primitive = 4;      // +0x0c: NVN draw primitive (4 triangles, 1 lines)
    uint32_t count = 0;          // +0x30: indices drawn
    uint32_t index_size = 0;     // +0x34: bytes an index
    std::vector<uint8_t> bytes;  // count * index_size bytes, little endian
};

namespace PrimitiveFormat {
constexpr uint32_t kRGBA16F = 0x29, kRG16F = 0x11;   // NVN_FORMAT_*
}
namespace PrimitiveDraw {
constexpr uint32_t kLines = 1, kTriangles = 4;       // NVN_DRAW_PRIMITIVE_*
}

/// agl_vertex_pack's float -> half (one component, the float's bits): exponent above 0x8e (> 0x47000000) gives inf,
/// at or below 0x70 (<= 0x38000000) signed zero, else ((bits >> 13) & 0x7fff | sign) ^ 0x4000 (truncated); inf stays
/// inf, a NaN with mantissa bit 22 clear 0x7dff | sign, set (bits >> 16) | 0x7fff
uint16_t primitive_half(uint32_t bits);

/// agl_vertex_pack 0x8090ea70 (out, position, normal, uv): 8 halves
void primitive_vertex_pack(uint8_t out[16], const float position[3], const float normal[3], const float uv[2]);

/// The box's 24 agl_vertex_pack arguments (f_8090df00 0x8090df7c..0x8090e3d4): {position xyz, normal xyz, uv}
extern const float kPrimitiveBoxVertices[24][8];

/// PS+0x638: the box's vertex buffer (f_8090df00)
PrimitiveVertexBuffer primitive_box_vertices();
/// PS+0x760: the box's triangles (36 u8 indices, primitive 4)
PrimitiveIndexMesh primitive_box_triangles();
/// PS+0x7c8: the box's edges (48 u8 indices, primitive 1)
PrimitiveIndexMesh primitive_box_lines();

/// PS+0x2298: the unit cylinder's vertex buffer (f_809105a0, 0x262 vertices)
PrimitiveVertexBuffer primitive_cylinder_vertices();
/// f_8090cbd0 (mesh, span, mode, level): mode bit 0 clear triangles, set lines; step 1 << (level & 31). The engine's:
/// PS+0x23c0 + 0x68 k = (false, k), PS+0x24f8 + 0x68 k = (true, k), k = 0..2
PrimitiveIndexMesh primitive_cylinder_indices(bool lines, uint32_t level);

/// A vertex array's NVN state as f_80905cc0 sets it: the attribute and stream states start at NVN's defaults
/// (format 0, offset 0, stream 0; stride 0, divisor 0)
struct PrimitiveVertexAttrib {
    uint32_t format = 0, offset = 0;
    int32_t stream = 0;
    bool operator==(const PrimitiveVertexAttrib&) const = default;
};
struct PrimitiveVertexStream {
    uint32_t stride = 0, divisor = 0;
    bool operator==(const PrimitiveVertexStream&) const = default;
};
struct PrimitiveVertexArray {
    std::array<PrimitiveVertexAttrib, 16> attribs;     // +0x11c
    std::array<PrimitiveVertexStream, 16> streams;     // +0x160
    std::vector<const PrimitiveVertexBuffer*> buffers; // +0x110 (+0x108 of them): stream j's vertex buffer
};

/// One f_80905a80 call: slot, vertex buffer, element
struct PrimitiveVertexBinding {
    int32_t slot = 0;
    const PrimitiveVertexBuffer* buffer = nullptr;
    uint8_t element = 0;
};

/// f_80905310 (array, buffer_count) on a fresh array, f_80905a80 per binding in order, f_80905cc0. buffer_count >= 1
/// (the engine with 0 stores through a null array)
PrimitiveVertexArray primitive_vertex_array(uint32_t buffer_count, const PrimitiveVertexBinding* bindings, uint32_t n);
/// VA+8: slot 0 = element 0 of box (PS+0x638)
PrimitiveVertexArray primitive_vertex_array_box(const PrimitiveVertexBuffer& box);
/// VA+0x5a8: slots 0, 1 = elements 0, 1 of cylinder (PS+0x2298)
PrimitiveVertexArray primitive_vertex_array_cylinder(const PrimitiveVertexBuffer& cylinder);

}  // namespace hr::port::render
