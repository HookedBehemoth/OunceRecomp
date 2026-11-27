// The engine objects the uniform block writers share: a material's parameter state (c5), the GPU buffer record a
// block copy lives in, and the shape side of c4 (the per-shape items, the skeleton they take their matrices from, the
// per-instance ring of block copies). Each struct mirrors one engine object; a field's engine offset is in its
// trailing comment. The ports take these structs as inputs and never read engine memory. Owners: "file" (a file's
// value), "engine" (written by the engine's model setup), "game logic" (written by the game's update, comes from a
// capture), "unknown" (writer not found).
//
// Verified layout (offsets against the readers' asm, 2026-11-27): the material against ubo_material_copy_write
// 0x8009b7b0, ubo_param_dirty_write 0x814f2c80, ubo_param_dirty_spread 0x814f1400 and model_unit_material_param_set
// 0x80513400; the shapes against shape_world_block_write 0x814e86b0, shape_world_write_units 0x8009ba60,
// shape_world_write_billboard 0x8009b8a0, shape_unit_seed_write 0x800a87a0; the instance against
// model_world_matrix_set_full 0x80828170 and shape_block_lod_seed_write 0x800a9540; the skeleton against
// shape_billboard_matrix 0x814ffe20 (on the literal forms hr/port/material_block.h, param_dirty_spread.h,
// shape_block.h, shape_billboard_matrix.h; this file is their readability pass, object code identical:
// work/handover/tools/port_neutral.py).
#pragma once

#include <cstdint>

namespace hr::port::block {

// ---- the GPU buffer record (0x48 bytes) ----------------------------------------------------------------------------

/// One block copy's buffer record (0x48 bytes in the engine): a material's per-copy buffer ([mat+0x40] + 0x48 c) and
/// a shape's slot record (ShapeItem::slots) are records of this kind. Owner: engine (model setup).
struct GfxBuffer {
    uint8_t flags = 0;            // +0x01: see GfxBufferFlag
    uint64_t nvn_buffer = 0;      // +0x08: the NVNbuffer (opaque to the port)
};

namespace GfxBufferFlag {
constexpr uint8_t kCpuCached = 1u << 1;   // the memory is CPU cached: gfx_buffer_flush_cached flushes the write
}  // namespace GfxBufferFlag

// ---- the material (c5) ---------------------------------------------------------------------------------------------

/// One shader parameter record (0x18 bytes) of the shading's table. Owner: file (the ResShaderParam table); the
/// converter slot is filled by ubo_param_converters_install 0x814ec300 for type >= ParamType::kSrt2d.
struct ParamRecord {
    uint64_t converter = 0;       // +0x00: the converter's guest address (ConverterAddress), or 0: the plain copy
    uint16_t value_offset = 0;    // +0x10: the value's offset in the material's value store
    uint8_t type = 0;             // +0x12: the ResShaderParam type (ParamType)
};

/// The ResShaderParam types (bfres PARAM_TYPE) as the writers test them
namespace ParamType {
constexpr uint8_t kLastVector = 0x0f;   // bool .. float4: one vector of (type & 3) + 1 words
constexpr uint8_t kFirstMatrix = 0x10;  // 0x10 .. 0x1b: the matrices, rows of (type & 3) + 1 words
constexpr uint8_t kLastMatrix = 0x1b;
constexpr uint8_t kSrt2d = 0x1c;        // from here on a converter is installed
constexpr uint8_t kSrt3d = 0x1d;
constexpr uint8_t kTexSrt = 0x1e;
}  // namespace ParamType

/// X = [[M+0x10]], the shading's parameter table
struct ParamTable {
    const ParamRecord* records = nullptr;   // +0x20
    uint16_t count = 0;                     // +0x4a
};

/// M = [mat+0], the material's shading data. Owner: file (bfres and the shader archive)
struct MaterialShading {
    const ParamTable* const* table = nullptr;   // +0x10: a pointer to X's pointer
    const int32_t* block_offsets = nullptr;     // +0x60: per param its byte offset in the block (< 0: not in it)
    const uint32_t* shared_mask = nullptr;      // +0x80: the shading's own dirty mask, (count + 31) / 32 words
                                                //        (ORed into every copy's, never cleared; writer unknown)
    uint16_t always_write = 0;                  // +0xa4: non-zero writes a copy even when its dirty bit is clear
                                                //        (writer unknown)
};

/// The dirty state at mat+0x10 (offsets relative to it; the material's in brackets). Owner: the material, written by
/// model_unit_material_param_set (the shared mask, DirtyFlag::kSharedPending) and ubo_material_copy_write
/// (copy_dirty).
struct MaterialDirty {
    uint32_t* shared = nullptr;     // +0x00 [mat+0x10]: the shared mask (words words)
    uint32_t* copies = nullptr;     // +0x08 [mat+0x18]: the per-copy masks, copy c at words * c
    int32_t copy_count = 0;         // +0x10 [mat+0x20]
    int32_t words = 0;              // +0x14 [mat+0x24]: the mask's word count
    int32_t unk_18 = 0;             // +0x18 [mat+0x28]: must be >= 1 for the spread (meaning unknown)
    uint8_t flags = 0;              // +0x1c [mat+0x2c]: see DirtyFlag
    uint8_t copy_dirty = 0;         // +0x1d [mat+0x2d]: one bit per copy: that copy must be written
};

namespace DirtyFlag {
constexpr uint8_t kSharedPending = 1u << 0;   // the shared mask has bits not yet spread into the copies
}  // namespace DirtyFlag

/// copy_dirty with every copy's bit set
constexpr uint8_t kAllCopiesDirty = 0xff;

/// The material (0x80 bytes: ModelUnit +0x108 + 0x80 i, or [[ModelUnit+0x110] + 8 i])
struct Material {
    const MaterialShading* shading = nullptr;   // +0x00
    MaterialDirty dirty;                        // +0x10..+0x2d
    const GfxBuffer* buffers = nullptr;         // +0x40: one record per copy (engine)
    uint8_t* values = nullptr;                  // +0x48: the value store: the bfres param data, then the game's
                                                //        writes (model_unit_material_param_set)
    uint64_t block_size = 0;                    // +0x60: non-zero when the material has buffers; the flush size
    uint64_t unk_68 = 0;                        // +0x68: passed to each converter as x3 (meaning unknown; the
                                                //        standard converters ignore it)
};

// ---- the skeleton and the matrices ---------------------------------------------------------------------------------

/// A 4x4 column-major matrix as the engine keeps it (c[column][lane])
struct Mat44 {
    float c[4][4] = {};
};

/// A bone (0x58 bytes, [skel+0x10] + 0x58 i). Owner: file (the model's bones), unknown for sure
struct Bone {
    uint16_t parent = 0xffff;       // +0x28: the parent bone, kNoParentBone for none
    uint16_t flags = 0;             // +0x2e: bits 0..2 the billboard mode (kBillboardModeMask)
};

constexpr uint16_t kNoParentBone = 0xffff;
constexpr uint16_t kBillboardModeMask = 7;   // Bone::flags: the billboard mode (0: none)

/// A bone record (0x60 bytes, [skel+0x18] + 0x60 i); the mode functions get its +0x20. Owner unknown
struct BoneRecord {
    float direction[2] = {};        // +0x30 (R+0x10): mode 4's 2D direction
};

/// The skeleton ([model+0x20] of the shape writers' model)
struct Skeleton {
    const Bone* bones = nullptr;            // +0x10
    const BoneRecord* records = nullptr;    // +0x18
    const Mat44* world = nullptr;           // +0x20: the bone world matrices (game logic: the skeleton pass)
};

// ---- the shapes (c4) -----------------------------------------------------------------------------------------------

/// The block member offsets (*[[g_84cb5a08]+0xa0], entry i at +0xc i, the offset at +4). Owner: engine
struct MemberTable {
    uint32_t offset[16] = {};   // offset[i] = w[table + 0xc i + 4]
};

/// The c4 members the writers address through the table
namespace ShapeMember {
constexpr int kWorld = 0;     // +0x00..+0x2c: the world rows (an instance's ring)
constexpr int kSeed = 2;      // +0x34
constexpr int kOffset = 5;    // the unscaled translation
constexpr int kTranslation = 7;   // the world translation after the product
}  // namespace ShapeMember

/// A shape's slot record: a GfxBuffer of 0x48 bytes in the engine, opaque here (the integration maps it)
struct ShapeSlot;

/// The integration, for a shape's slot record (rec may be null: the engine's own behaviour then): gfx_buffer_map
/// 0x800a8df0, the mapped 0x100-byte block
uint8_t* map_shape_slot(ShapeSlot* rec);
/// The integration: gfx_buffer_flush_cached 0x800a9510(rec, 0, 0x100), the mapped range written
void flush_shape_slot(ShapeSlot* rec, uint64_t off, uint64_t size);
/// The integration: f_80021a00(rec), the mapping's release (a bare ret in the engine)
void release_shape_slot(ShapeSlot* rec);

/// The shape resource ([item+0])
struct ShapeRes {
    uint16_t bone = 0;           // +0x54: the bone whose world matrix the shape takes
    uint8_t block_word_30 = 0;   // +0x5a: also c4 +0x30; non-zero skips the unit writers unless
                                 //        ShapeModelFlag::kAllShapes (meaning unknown)
};

/// A shape item (0x70 bytes, [model+0x28] / [unit+0x100]). Owner: engine
struct ShapeItem {
    const ShapeRes* res = nullptr;          // +0x00
    uint32_t flags = 0;                     // +0x08: see ShapeItemFlag
    uint8_t copy_count = 0;                 // +0x0c
    uint8_t per_view = 0;                   // +0x0d: non-zero: one slot per view and copy
    uint8_t enabled = 0;                    // +0x0e
    uint8_t view_stride = 0;                // +0x0f: the slots of one view
    ShapeSlot* slots = nullptr;             // +0x20: 0x48 bytes each
    const uint8_t* staging = nullptr;       // +0x50: the world offset words (+0x40..)
    uint64_t staging_size = 0;              // +0x58: sbfx 0, 34 & ~3 the bytes
};

namespace ShapeItemFlag {
constexpr uint32_t kHasSlots = 1u << 0;
constexpr uint32_t kWeights = 3u << 2;      // both bits: shape_weights_write (meaning of each bit unknown)
}  // namespace ShapeItemFlag

/// The slot record of item.slots[i] (the 0x48 stride is the engine's)
inline ShapeSlot* shape_slot(const ShapeItem& item, int64_t i) {
    return reinterpret_cast<ShapeSlot*>(reinterpret_cast<uintptr_t>(item.slots) + (uintptr_t)(i * 0x48));
}

/// The shape writers' model (unit + 0xd8). Owner: engine
struct ShapeModel {
    uint8_t billboard = 0;                  // +0x19: kBillboardModel: shape_world_write_billboard runs
    uint16_t shape_count = 0;               // +0x1c
    const Skeleton* skeleton = nullptr;     // +0x20
    ShapeItem* items = nullptr;             // +0x28: 0x70 each
    uint8_t flags = 0;                      // +0x78: see ShapeModelFlag
};

constexpr uint8_t kBillboardModel = 1;

namespace ShapeModelFlag {
constexpr uint8_t kAllShapes = 1u << 0;     // shapes with ShapeRes::block_word_30 are written too (meaning unknown)
}  // namespace ShapeModelFlag

/// The unit of shape_unit_seed_write. Owner: engine
struct ShapeUnit {
    bool count_is_default = true;      // vtable +0x1e8 == model_shape_item_count 0x80517330
    int32_t count_vfunc = 0;           // its result otherwise (a hook value)
    uint16_t ring = 0;                 // +0x14: see RingState (bits 4..6 the written mask)
    uint16_t shape_count = 0;          // +0xf4
    ShapeItem* items = nullptr;        // +0x100
    uint64_t* dirty = nullptr;         // +0x160: per shape 0x10 bytes, the q at +0 (here dirty[2 s])
};

/// The ring state word of a unit (+0x14) or an instance (+0x88): bits 0..1 the current copy, bits 2..3 the count
namespace RingState {
constexpr uint32_t kCopyMask = 3;
constexpr uint32_t kCountShift = 2;
constexpr uint32_t kWrittenShift = 4;   // ShapeUnit::ring bits 4..6: one bit per copy written
}  // namespace RingState

/// The ring step the code inlines: ((r & 3) + 1) mod ((r >> 2) & 3), udiv by 0 giving 0 (so the sum itself)
inline uint32_t ring_next(uint32_t r) {
    const uint32_t n = r >> RingState::kCountShift & 3, c = (r & RingState::kCopyMask) + 1;
    const uint32_t q = n ? c / n : 0;
    return c - q * n;
}

/// The dirty word of a ring (ShapeUnit::dirty, ShapeInstance::dirty): bit member + 18 copy
constexpr uint64_t member_dirty_bit(int member, int copy) { return 1ull << (member + 18 * copy); }

/// An instance's ring buffer ([I+0x10]), opaque here
struct RingBuffer;

/// An instance (game logic: the placement)
struct ShapeInstance {
    RingBuffer* ring_buffer = nullptr;  // +0x10
    uint32_t placement_hash = 0;        // [+0x18]+8: the placement hash (murmur3 of the hash string)
    float* world_out = nullptr;         // +0x20: (null: a stack 3x4)
    const float* sphere = nullptr;      // +0x28: (x, y, z, r)
    float rows[12] = {};                // +0x30..+0x5c: the 3x4 rows (row-major, t at +0xc / +0x1c / +0x2c)
    float scale[3] = {};                // +0x60..+0x68
    uint64_t dirty = 0;                 // +0x78: member_dirty_bit(member, copy)
    uint16_t ring_index = 0;            // +0x84
    uint16_t flags = 0;                 // +0x86: see InstanceFlag
    uint16_t ring = 0;                  // +0x88: see RingState
    float* spheres_out = nullptr;       // +0x90: (InstanceFlag::kSecondSphere: the second, +0x80 bytes)
};

namespace InstanceFlag {
constexpr uint32_t kWorldPending = 1u << 1;    // cleared by the world write (meaning unknown)
constexpr uint32_t kSeedStored = 1u << 4;      // set by the seed store, cleared by the world write
constexpr uint32_t kIdentity = 1u << 7;        // the world write stores the identity
constexpr uint32_t kSplitOffset = 1u << 8;     // the translation goes whole into member 5
constexpr uint32_t kSecondSphere = 1u << 9;    // the sphere goes to the second slot
constexpr uint32_t kKeepSphere = 1u << 10;     // the sphere is copied, not computed
}  // namespace InstanceFlag

/// The context the identity path passes (sp+0xe8: buf, slot base, &I+0x78, &I+0x88)
struct RingContext {
    RingBuffer* buffer = nullptr;
    uint64_t slot_base = 0;
    uint64_t* dirty = nullptr;
    uint16_t* ring = nullptr;
};

/// The integration: the 0x100-byte block of ring slot `slot`: [buf+0x18] + ((w[buf+0x40] + a - 1) & -a) slot, a =
/// 0x100 when the vtable +0x28 is g_84cb56e0, else that vfunc's result
uint8_t* ring_block(RingBuffer* buffer, uint32_t slot);
/// The integration: the pool flush of one write (nvnMemoryPoolGetFlags bit 2, then g_84cadbd0 over the 0x40-aligned
/// range)
void ring_block_flush(RingBuffer* buffer, uint32_t slot);

// ---- appended: the c4 member layout the ring copies' refresh walks (model_world_matrix_set_full 0x8082881c..) --------

/// One copy's member bits in a ring's dirty word (member_dirty_bit): bits 0..9 are MemberTable entries 0..9, bits
/// 10..17 the eight 16-byte rows of entry 14 (ShapeMember::kRows). A set bit marks the member stale in that copy.
constexpr int kMemberBitsPerCopy = 18;
constexpr uint64_t kCopyMemberBits = 0x3ffff;   // (1 << kMemberBitsPerCopy) - 1
constexpr int kSingleMemberBits = 10;           // bits 0..9: one table entry each

namespace ShapeMember {
constexpr int kRows = 14;              // eight 16-byte rows (dirty bits 10..17; meaning unknown)
constexpr uint32_t kRowStride = 0x10;
}  // namespace ShapeMember

/// The bytes of members 0..9 as the refresh copies them (member 0 the 3x4 rows, 5 and 7 a vec3, the rest one word)
inline constexpr uint32_t kSingleMemberBytes[kSingleMemberBits] = {0x30, 4, 4, 4, 4, 0xc, 4, 0xc, 4, 4};

}  // namespace hr::port::block
