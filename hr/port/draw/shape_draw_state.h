// Verified against 0x8044de80 .. 0x8044e00c by line on 2026-11-27: 1 deviation fixed
//   shape_draw_state_set: the geometry mode's source [SR+0x18] is the same word as slot 0's program (SR + 0x40·0 +
//     0x18, the slot loop's first ldur x12, [x10, #-0x20]); the port read a separate field. It now takes
//     geometry_source only when slots[0].program != 0 (a caller sets geometry_source to slot 0's program record).
//   Checked and true: the mesh kind = w[[mat+0x28][0]+0x22c] when < 4 (unsigned, csel lo) else 0, not written when
//     w[mat+0x20] < 1 (signed b.lt); 23 slots (0x5c0 / 0x40); the handle released when w[SR+0x6a8] != -1, then -1,
//     and -1 again after f_802a2bf0; crc32cx bit-exact against the A64 CRC32CX (hr/port/tests/crc32cx/).
//   (ported from the asm of 0x8044de80 .. 0x8044e00c, `tools/re/re --game games/oot fn 0x8044de80`)
//
// Translation unit: 0x8044d6c0..0x8044e020, the shape resource's setup: f_8044d6c0 (the shape resource's init from its
// FSHP: name hash, the LOD draw lists, mesh_task_count at +0x6a4), f_8044db80 (per shape of a material: the program
// setup, shape_material_list_driver, this function, the vertex scratch) and shape_draw_state_set 0x8044de80, adjacent.
// Only shape_draw_state_set is ported here. shape_material_list_driver 0x80443000 (its slot table: libs gsys::BuildShapeMaterialSlotTable) lies 12
// functions back: its own file. Likely original unit (I): the g3d shape resource (the ShapeResource of
// render/job_record_types.h, [SI+0x68]).
//
// shape_draw_state_set(SR, material) decides how render_job_record's whole-mesh path draws the shape
// (render/job_record.cpp draw_whole_mesh): ShapeResource::geometry_mode (+0x69e) from a byte pair reached from slot 0's
// program word [[[SR+0x18]+0x28]+0xb8] +6 / +7 (SR+0x18 is slot 0's ShapeSlot::program), and ShapeResource::mesh_kind (+0x69f) = the material's first
// program's word +0x22c when it is below 4 (else 0; left as it was when the material has no program). Then it
// releases the shape's handle +0x6a8 (f_83608e40), builds a local object (memset, f_802a2bf0: no store into SR, I)
// and writes each of the 23 pass slots' state key (+0x38 of slot u at SR+0x40u): the material's two mode bits and
// the geometry mode at bits 20.., and for a slot with a program the inverted crc32c of its program object (bits
// 7..19) and the low 7 bits of SR+0x6b0 (f_8044d6c0's crc32c of the shape's path name).
//
// Inputs, all file + load (I): the material record (the bfres material's runtime copy: [mat+0x28] its programs from
// the shader archive) and slot 0's program record. Rule C: the meaning of that chain's bytes +6 / +7 (0xff: none),
// of the program word +0x22c (MeshKind 0..2 are what render_job_record distinguishes; 3 draws nothing there), of the
// material bytes +0x158 / +0x15a and of the state key's use (a sort or state-change key, I) is unknown.
#pragma once

#include <cstdint>

#include "port/render/job_record_types.h"

namespace hr::port::draw {

using render::MeshKind;

/// [[SR+0x18]+0x28]+0xb8 -> the byte pair the geometry mode comes from (file + load; meaning unknown)
struct GeometryModeBytes {
    uint8_t unk_06 = 0xff;   // +0x06: != kNone: mode 1
    uint8_t unk_07 = 0xff;   // +0x07: else != kNone: mode 2
    static constexpr uint8_t kNone = 0xff;
};
/// [[SR+0x18]+0x28]
struct GeometryModeOwner {
    const GeometryModeBytes* bytes = nullptr;   // +0xb8
};
/// [SR+0x18]: slot 0's program (ShapeStateSlot::program of slots[0]) seen as its record
struct GeometryModeSource {
    const GeometryModeOwner* owner = nullptr;   // +0x28: null: mode 0
};

/// ShapeResource::geometry_mode values written here (render's GeometryMode::kMode1 is 1)
namespace ShapeGeometryMode {
constexpr uint8_t kNone = 0;
constexpr uint8_t kFromByte6 = 1;
constexpr uint8_t kFromByte7 = 2;
}  // namespace ShapeGeometryMode

/// A material's program ([mat+0x28][i]; file + load)
struct MaterialProgram {
    uint32_t mesh_kind_word = 0;   // +0x22c: below kMeshKindLimit: ShapeResource::mesh_kind
};
constexpr uint32_t kMeshKindLimit = 4;   // cmp w8, #4; csel lo

/// The material record x1 (the model's material table + 0x268·i; file + load)
struct ShapeMaterial {
    int32_t program_count = 0;                      // +0x20: < 1: mesh_kind not written (signed: b.lt)
    const MaterialProgram* const* programs = nullptr;   // +0x28
    uint8_t unk_158 = 0;                            // +0x158: bits 0..2 == 1: state key bit 20 (meaning unknown)
    uint8_t unk_15a = 0;                            // +0x15a: bits 0..1 != 1: state key bit 21 (meaning unknown)
};
constexpr uint8_t kMaterial158Mask = 7;
constexpr uint8_t kMaterial15aMask = 3;

/// A pass slot u of SR (SR + 0x40u; render::ShapeSlot's fields plus the state key)
struct ShapeStateSlot {
    uint64_t program = 0;          // +0x18: 0: the slot is empty (only the mode bits)
    uint64_t program_object = 0;   // +0x20: its 8 bytes go through crc32c
    uint32_t state_key = 0;        // +0x38: written
};

/// Bits of ShapeStateSlot::state_key
namespace StateKey {
constexpr int kModeShift = 20;              // the mode nibble (material bits 0, 1; geometry mode 4 / 8)
constexpr uint32_t kMaterial158 = 1u;       // in the nibble: (unk_158 & 7) == 1
constexpr uint32_t kMaterial15a = 2u;       // in the nibble: (unk_15a & 3) != 1
constexpr uint32_t kGeometryFromByte7 = 4u; // in the nibble: geometry mode kFromByte7
constexpr uint32_t kGeometryNone = 8u;      // in the nibble: geometry mode neither 1 nor 2
constexpr int kProgramHashShift = 7;        // bits 7..19: ~crc32c(-1, program_object) & kProgramHashMask
constexpr uint32_t kProgramHashMask = 0x1fff;
constexpr uint32_t kNameHashMask = 0x7f;    // bits 0..6: ShapeDrawResource::name_hash & 0x7f
}  // namespace StateKey

/// SR, the shape resource as shape_draw_state_set reads and writes it
struct ShapeDrawResource {
    const GeometryModeSource* geometry_source = nullptr;   // +0x18: = slots[0].program as a record (read only when != 0)
    ShapeStateSlot slots[render::kShapeSlotCount];          // +0x40·u (+0x18, +0x20, +0x38)
    uint8_t geometry_mode = 0;                              // +0x69e: see ShapeGeometryMode
    MeshKind mesh_kind = MeshKind::kIndexed;                // +0x69f (a byte; values 0..3)
    int32_t handle = kNoHandle;                             // +0x6a8: released when != kNoHandle
    uint32_t name_hash = 0;                                 // +0x6b0 (f_8044d6c0 0x8044d990)
    static constexpr int32_t kNoHandle = -1;
};

/// Hook: f_83608e40 ([g_84ca9c20], &SR+0x6a8): releases the shape's handle (not read, U)
void shape_handle_release(int32_t* handle);

/// Hook: f_802a2bf0 (the local object +8 at sp+0xd0), after the local's memset (0xba bytes at sp+8) and its vtable
/// word ([g_84cb5d38] + 0x10 at sp+0xc8): not read; nothing of it is stored into SR (I)
void shape_draw_state_local_init(uint8_t* local_object);

/// The global shape_draw_state_set reads
struct ShapeDrawGlobals {
    uint64_t local_vtable_base = 0;   // [g_84cb5d38]: + 0x10 is the local object's vtable word (a guest address)
};

/// crc32cx w, w, x: the A64 CRC-32C step over 8 bytes (little-endian, reflected polynomial 0x82f63b78, no inversion)
uint32_t crc32cx(uint32_t crc, uint64_t value);

/// shape_draw_state_set 0x8044de80 (100 instructions; callers f_8044db80 0x8044dcb8 and 0x8044ddc8)
void shape_draw_state_set(ShapeDrawResource& sr, const ShapeMaterial& material, const ShapeDrawGlobals& globals);

}  // namespace hr::port::draw
