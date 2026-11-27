// Verified against 0x800a8400 .. 0x800a8764, 0x800a8000 .. 0x800a8104 by line on 2026-11-27: 0 deviations fixed, 0 listed
//   (the U on the inlined merge's stack tail words, below, stands: the port copies zeros there)
//
// One shape's world sphere and the sphere merge:
//   shape_sphere_world_update(entry, matrix buffer), 0x800a8400..0x800a8760 (217 instructions), and
//   shape_sphere_merge(out, a, b) = f_800a8000, 0x800a8000..0x800a8104 (65 instructions).
// Both are leaves but for math_sqrtf (f_83c61d40) on a NaN distance; std::sqrt here (I: the library's sqrtf gives the
// same NaN for a NaN operand; the operand is a sum of squares, so never negative).
//
// Callers: shape_sphere_world_update: 8 bl, among them cull_cpu_shapes 0x8009c264 (the model's shape list) and
// 0x8009d548 (the shapes linked from [[res+0x48]+0x640]), hr/port/ccs_entry.cpp. shape_sphere_merge: 8 bl, among them
// cull_cpu_shapes 0x8009c298 and 0x8009d57c (the model sphere accumulator [model+0x118]). shape_sphere_world_update
// inlines the merge (0x800a850c..0x800a8650) with the same operations.
//
// The sphere record (0x20 bytes): +0x00..+0x0c the centre's 4 lanes (x, y, z, w: w is the matrix's w row times the
// local centre, 1 for an affine matrix), +0x10 the radius; +0x14..+0x1f never written by these two except by the
// 32-byte copies (U: in the inlined merge's copy of its stack temporary, 0x800a8510, those words are the frame's earlier
// contents; this port copies zeros there).
//
// Fields read (offset, owner):
//   entry+0x00 res, entry+0x38 the record (out; null: nothing done)        port / file (the model's shape entries,
//                                                                          [model+0x100] + 0x70·k)
//   res+0x20 the matrix index list (h), res+0x40 the local spheres (x, y, z, r; 0x10 each), h[res+0x54] the rigid
//   matrix index, h[res+0x58] the sphere count (skinned), b[res+0x5a] skinned          file (the shape resource, FSHP)
//   mb+0x20 the matrices (0x40 bytes each, four column vectors of 4 floats)  game logic (the model's matrix buffer
//                                                                          [model+0xf8], the bones' world matrices)
//
// Where hr/ computes this differently (hr/model.cpp sphere_through / sphere_union / shape_rec, read only): the matrix
// there is the 3x4 with an implied (0, 0, 0, 1) w row (here the buffer's 4x4 as stored); its skinned path takes the
// count from the sphere list's size and the bones from Shape::skin_bones (here h[res+0x58] and the index list
// res+0x20); sphere_union's containment test is !(dd >= e) (a NaN distance keeps the larger sphere; here a NaN takes
// the merge path, b.pl at 0x800a8044 / b.mi at 0x800a8610).
#pragma once

#include <cstdint>

namespace hr::port::ccs {

/// The 0x20-byte sphere record (see the file comment)
struct SphereRec {
    float c[4] = {};       // +0x00..+0x0c
    float r = 0;           // +0x10
    uint32_t tail[3] = {}; // +0x14..+0x1f (U: copied, never computed)
};

/// One LOD of a shape (res+0x18 + 0x38·k): h+0x34 the LOD's submesh box count
struct ShapeLod {
    uint16_t h34 = 0;
};

/// One source box (res+0x38 + 0x18·k): centre +0x00..+0x08, half extent +0x0c..+0x14
struct ShapeBox {
    float c[3] = {};
    float e[3] = {};
};

/// The node of the list [[res+0x48]+0x640] (cull_cpu_shapes 0x8009d528)
struct ShapeLinkTarget {
    uint16_t h50 = 0;      // the linked shape's index into [model+0x100] / [model+0x158]
};
struct ShapeLink {
    const ShapeLinkTarget* q00 = nullptr;
    const ShapeLink* q08 = nullptr;    // next
};
struct ShapeRes48 {
    const ShapeLink* q640 = nullptr;
};

/// The shape resource [entry+0] (file: the FSHP and what the loader derives from it)
struct ShapeRes {
    const ShapeLod* q18 = nullptr;      // the LOD records (b5b of them)
    const uint16_t* q20 = nullptr;      // the matrix index per local sphere (skinned)
    const ShapeBox* q38 = nullptr;      // the source boxes
    const float* q40 = nullptr;         // the local spheres, (x, y, z, r) each
    const ShapeRes48* q48 = nullptr;
    uint16_t h54 = 0;                   // the rigid matrix index
    uint16_t h58 = 0;                   // the local sphere count (skinned path)
    uint8_t b5a = 0;                    // != 0: skinned
    uint8_t b5b = 0;                    // the LOD count
};

/// The model's matrix buffer [model+0xf8]
struct MatrixBuffer {
    const float* q20 = nullptr;         // 16 floats a matrix: column j at +0x10·j
};

/// A submesh box out (0x20 bytes): min (4 lanes), max (4 lanes)
struct WorldBox {
    float lo[4] = {};
    float hi[4] = {};
};

/// A shape entry [model+0x100] + 0x70·k (port / game logic: the model's instantiation)
struct ShapeEntry {
    const ShapeRes* q00 = nullptr;
    SphereRec* q38 = nullptr;           // the world sphere record
    WorldBox* q40 = nullptr;            // the world submesh boxes (all LODs, in LOD order)
};

/// f_800a8000 (out, a, b): the smallest sphere around a and b into out (out may be a)
void shape_sphere_merge(SphereRec& out, const SphereRec& a, const SphereRec& b);

/// shape_sphere_world_update 0x800a8400: entry.q38 from the local spheres through the matrix buffer
void shape_sphere_world_update(const ShapeEntry& entry, const MatrixBuffer& mb);

}  // namespace hr::port::ccs
