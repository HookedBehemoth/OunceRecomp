// Verified against 0x8034cea0 .. 0x8034d784 by line on 2026-11-27: 1 deviation fixed
//   (ported from the asm of 0x8034cea0 .. 0x8034d668 and 0x8034d670 .. 0x8034d780, `tools/re/re --game games/oot fn`)
//
// Translation unit: 0x8034cea0..0x8034d784: water_volume_view_list_build 0x8034cea0 and, adjacent (the next function,
// its only caller), instance_scaled_matrix_get 0x8034d670. No ported function is adjacent (the nearest, dynres_a
// 0x8034dac0, is a fragment of the view/clocks composition), so this is its own file. Likely original unit (I): the
// engine's water-volume renderer (the object at scene+0xc60 that texdata_water_volume_dummy 0x80c5f1e0 builds and
// pass_closest_surface 0x80299510 draws: its per-view lists, the per-volume uniform blocks, the volume table).
//
// water_volume_view_list_build(obj, view, F) runs once per view per frame as a job of the per-view job dispatch (C:
// the seven bl sites are one switch case copied into each dispatcher: f_80074b60 0x80075714, dynres_ratio_listener
// 0x80077880, dynres_update 0x8007cd38, dynres_a 0x8034ea50, lyr_hook_30_gpu_timing 0x803518bc,
// dynres_state_forward 0x803530fc, f_80ad5850 0x80ad5bfc; each passes x0 = [scene+0xc60], w1 the view index, x2 =
// the view record + 0x60, its frustum F). It does three things (C):
//   1. the list (0x8034ced0..0x8034d060): view `view`'s list (view 0 when view >= the view count) is emptied and every
//      registered volume item whose sphere is inside F is appended, in the order of the object's item array, while
//      the count is below the capacity (0x60). A plain item (VolumeItemFlag::kFromModel clear) is tested with its
//      own world sphere (+0x50) and no view mask; a model-backed item first needs its model's two view masks (or,
//      when the model has an instance set, its instance's kDraw flag and view mask) to hold the view's bit
//      (1 << (view & 31), the unclamped index), then the model's (instance's) sphere. The sphere test: the centre in
//      view space by F's 4x4 view columns (+0x108); near - r > -z culls, far < -z - r culls (both not on NaN); the 4
//      side planes (+0x08) n·p - d, max of the four >= r culls (also on NaN). Two flag bytes record that a plain
//      (+0xc0) or a model-backed (+0xc1) item was listed.
//   2. the volume table (+0x30, a ShaderStorageBlock of 0x60 16-byte entries): its current copy is flipped and its
//      CPU address set (0x8034d064..0x8034d10c).
//   3. per listed item (0x8034d118..0x8034d420): the item's 0x70-byte uniform block (the per-index block
//      list.volume_blocks[idx], idx = the item's pool slot + 0x40 for a model item): the copy flipped, (world rows
//      0-2, surface rows 3-5, (float(idx), 0, 0, 0)) copied in and the range flushed; then the table entry idx =
//      (float(WaterFogType), CausticsRatio, IsMainVolume or IsFollowMainVolumeHeight ? 1 : 0, surface row 1 .w).
//      The world rows: a plain item's own 3x4 (+0x20); a model item's from the model's vfunc +0x78 or, with an
//      instance set, instance_scaled_matrix_get of its instance. The surface rows: a plain item's world times the
//      rotation of sincosf(-pi/4) built at 0x8034d118..0x8034d1bc, with the translation moved by 0.5 of the item's
//      local y axis (rows' w lane gets 0.5·row.y: the B vector's w lane is 0.5); a model-backed item's world rows
//      unchanged. Finally the table's range is flushed (0x8034d424..0x8034d4c4).
// Values with sin = cos = 0.70710677 (sin negative): the rotation maps a row (x, y, z) to (x, -z, y) (I: up to the
// rounding of 2·s·s, the products with 0 kept), so the surface is the box's top face (local y = +0.5) turned to lie in
// local xz (I).
//
// Rule C (unknown): who fills the object's item array (+0xb8 / +0xc0; texdata_water_volume_dummy allocates it, 0x60
// pointers) and when; the writers of a plain item's world rows (+0x20) and sphere (+0x50); what VolumeItemFlag bits
// 0..2 mean (the register functions set 0xb with kFromModel, or 4); who reads the two flag bytes +0xc0 / +0xc1; the
// model's vfunc +0x78 (assumed to write rows 0-2 of the 0x70-byte frame, I: the 0x30 bytes the code reads back).
// The register functions water_volume_register_model 0x808a5120 sets item+0xb8 = 0 even when it sets kFromModel
// (then [item+0xb8]+0x48 is read here: a writer of +0xb8 is not traced, U).
//
// Inputs (all game logic, from captures): the object and its items (the pools' slots +8, numbered by
// water_volume_pool_init; WaterFogType / CausticsRatio / the two bits from water_volume_item_params 0x808a53e0, file
// data of the model / actor parameters through that function), the view frustum F (the camera: view_camera_set's
// F, libs gsys::SetCameraView), the uniform objects (texdata_water_volume_dummy's: per index one agl::UniformBlock of one
// 0x70-byte member, 2 copies; the table one ShaderStorageBlock of 0x60 x 0x10, 2 copies). The constant -pi/4 is
// the image's (g_83e60c3c).
#pragma once

#include <bit>
#include <cstdint>

#include "port/cull/types.h"
#include "port/math/sincosf.h"
#include "port/view/types.h"

namespace hr::port::water {

// ---- the image's constants ------------------------------------------------------------------------------------------

/// g_83e60c3c: the surface rotation's angle passed to sincosf (0xbf490fdb = -pi/4)
inline constexpr float kSurfaceAngle = std::bit_cast<float>(0xbf490fdbu);
/// The w lane of the rotation's second vector (movi v18.4s, #0x3f, lsl #24 at 0x8034d138)
inline constexpr float kSurfaceLift = 0.5f;

/// The alignment slot values the code compares a block's vtable +0x28 with (the values the pointer globals hold:
/// g_84cb56e0 holds ubo_alignment_get 0x8002a580 = view::kAlignmentGetAddress, returns 0x100; g_84cb4fa8 holds
/// ssb_alignment_get 0x80365940, returns [obj+0x88]; render::kUboAlignmentGet / kSsbAlignmentGet are the same)
inline constexpr uint64_t kUboAlignmentGet = view::kAlignmentGetAddress;
inline constexpr uint64_t kSsbAlignmentGet = 0x80365940u;
inline constexpr uint32_t kUboAlignment = view::kDefaultAlignment;

/// A model item's index offset (add w10, w9, #0x40 at 0x8034d240): actor items 0..0x3f, model items 0x40..0x5f
inline constexpr int32_t kModelIndexBase = 0x40;
/// The volume block's size (the memcpy at 0x8034d304) and the table entry's (lsl #4 at 0x8034d3c0)
inline constexpr uint32_t kVolumeBlockSize = 0x70;
inline constexpr int kTableEntryShift = 4;
/// The flush range's granularity (and x1, #0xffffffffffffffc0)
inline constexpr uint64_t kFlushGranule = 0x40;

// ---- the objects ----------------------------------------------------------------------------------------------------

/// Bits of the NVN memory pool flags (nvnMemoryPoolGetFlags, I: NVN_MEMORY_POOL_FLAGS_CPU_CACHED)
namespace NvnPoolFlag {
inline constexpr uint32_t kCpuCached = 1u << 2;   // the mapped range needs a flush (tbz / tbnz w0, #2)
}  // namespace NvnPoolFlag

/// A uniform object (agl::UniformBlock, 0x88 bytes, or agl::ShaderStorageBlock, 0x90): view::ViewBlock's fields (the
/// same object) plus the two this code also reads. Owner: the engine (texdata_water_volume_dummy's setup; the copy
/// nibble and the CPU address written here).
struct GpuBlock {
    view::ViewBlock block;          // +0x00 vtable slot +0x28, +0x10 layout, +0x18 current_cpu, +0x20 offset, +0x38
                                    // memory, +0x40 copy_size, +0x48 copy_stride, +0x4a copy_state
    uint64_t memory_pool = 0;       // +0x30: the NVN memory pool (0: no flush)
    uint32_t storage_alignment = 0; // +0x88: ssb_alignment_get's result (ShaderStorageBlock only)
};

/// Bits of WaterVolumeObject::flags (b[obj+0x290])
namespace WaterObjectFlag {
inline constexpr uint8_t kEnabled = 1u << 0;   // the pass runs (set by scene_rendering_mode_apply at 0x80ea2928)
}  // namespace WaterObjectFlag

/// Bits of VolumeItem::flags (h[item+0xd8]; written by the register functions and water_volume_item_params)
namespace VolumeItemFlag {
inline constexpr uint16_t kFromModel = 1u << 3;          // matrix and sphere from item.model / item.instance (set
                                                         // with bits 0, 1 by the register functions' arg bit 0, I)
inline constexpr uint16_t kIsMainVolume = 1u << 6;       // IsMainVolume (water_volume_item_params)
inline constexpr uint16_t kFollowMainHeight = 1u << 7;   // IsFollowMainVolumeHeight
}  // namespace VolumeItemFlag

/// [item+0xb8]: the item's model (I: the same object as render::Model / cull::CubeModel; game logic)
struct VolumeModel {
    uint64_t world_matrix_vfunc = 0;   // [model]+0x78: (model, out rows, 0), the world matrix (not ported)
    uint32_t view_mask = 0;            // +0x08: render::Model::view_mask
    uint32_t view_result = 0;          // +0x0c: cull::CubeModel::view_result (the views' result, I)
    const void* instance_set = nullptr;   // +0x48: non-null: the item's instance (+0xc0) is used
    const float* sphere = nullptr;     // +0x60: (x, y, z, r), world
};

/// [item+0xc0]: the item's instance in its model's instance set (I: the same object as cull::Instance; game logic)
struct VolumeInstance {
    const float* world_sphere = nullptr;   // +0x28: (x, y, z, r), world
    float matrix[3][4] = {};               // +0x30..+0x5f: 3 rows (x, y, z, t)
    float scale[3] = {};                   // +0x60..+0x6b
    uint32_t view_mask = 0;                // +0x70: cull::Instance::view_mask
    uint16_t flags = 0;                    // +0x86: cull::InstanceFlag (kDraw tested)
};

/// A registered water-volume item (a pool entry of water_volume_pool_init; game logic)
struct VolumeItem {
    uint32_t slot = 0;                     // +0x08: the pool slot (0..n-1)
    const void* model_unit = nullptr;      // +0x18: the model unit (water_volume_register_model); null: an actor item
    float world[3][4] = {};                // +0x20..+0x4f: the world matrix rows (writer U)
    float sphere[4] = {};                  // +0x50: (x, y, z, r), world (writer U)
    int32_t fog_type = 0;                  // +0x74: WaterFogType
    float caustics_ratio = 1.0f;           // +0x78: CausticsRatio
    VolumeModel* model = nullptr;          // +0xb8
    const VolumeInstance* instance = nullptr;   // +0xc0
    uint16_t flags = 0;                    // +0xd8: see VolumeItemFlag
};

/// One view's list (0xc8 bytes, obj.view_lists[view]); owner: this function (count, items, the flag bytes, the
/// table's copy) and texdata_water_volume_dummy (capacity 0x60, the blocks)
struct ViewVolumeList {
    int32_t count = 0;                        // +0x00
    int32_t capacity = 0;                     // +0x04
    VolumeItem** items = nullptr;             // +0x08
    GpuBlock* const* volume_blocks = nullptr; // +0x18: one uniform block per volume index (0x60)
    GpuBlock table;                           // +0x30: the volume table (ShaderStorageBlock, 0x60 x 0x10)
    uint8_t plain_listed = 0;                 // +0xc0: a plain item was listed (reader U)
    uint8_t model_listed = 0;                 // +0xc1: a model-backed item was listed (reader U)
};

/// x0: the water-volume object ([scene+0xc60]; game logic)
struct WaterVolumeObject {
    uint32_t view_count = 0;                  // +0x08: an index at or past it uses view 0 (csel lo: unsigned)
    ViewVolumeList* view_lists = nullptr;     // +0x10
    int32_t item_count = 0;                   // +0xb8 (ldrsw)
    VolumeItem* const* items = nullptr;       // +0xc0
    uint8_t flags = 0;                        // +0x290 (low byte of the word): see WaterObjectFlag
};

/// x2: the view's frustum F (view record + 0x60): its side planes +0x08, view columns +0x108, near +0x1c8, far
/// +0x1cc. The same object as the cube cull's face camera (I: the sead frustum record every camera record is).
using ViewFrustum = cull::CubeFaceCamera;

/// The 0x70-byte stack frame sp+0x60 the block is copied from (u0.6 of the water_volume program)
struct VolumeBlock {
    float world[3][4] = {};     // sp+0x60: rows 0-2
    float surface[3][4] = {};   // sp+0x90: rows 3-5
    float index[4] = {};        // sp+0xc0: (float(idx), 0, 0, 0)
};
static_assert(sizeof(VolumeBlock) == kVolumeBlockSize);

// ---- the integration (externs) --------------------------------------------------------------------------------------

/// math_sincosf 0x857513e0 (sdk): the exact port in port/math/sincosf.h
using math::math_sincosf;
/// [block]+0x28 called as fn(block): the alignment (w0), when fn is neither kUboAlignmentGet nor kSsbAlignmentGet
/// or where the code calls it without the compare
uint32_t gpu_block_alignment(uint64_t fn, GpuBlock& block);
/// [model]+0x78 called as fn(model, out, x2 = 0): the model's world matrix into out's rows 0-2 (I)
void model_world_matrix_get(uint64_t fn, VolumeModel& model, VolumeBlock& out, const float (*x2)[4]);
/// libc_memcpy(dst, src, n) into guest memory (dst a block copy's CPU address)
void libc_memcpy_to_guest(uint64_t dst, const void* src, uint64_t n);
/// A CPU store of n bytes at a guest address (the table entry's two stp)
void guest_store(uint64_t addr, const void* data, uint32_t n);
/// [g_84cad820] (pool) -> flags (I: nvnMemoryPoolGetFlags)
uint32_t nvn_memory_pool_get_flags(uint64_t pool);
/// [g_84cadbd0] (pool, offset, size) (I: nvnMemoryPoolFlushMappedRange)
void nvn_memory_pool_flush_mapped_range(uint64_t pool, uint64_t offset, uint64_t size);

// ---- the functions --------------------------------------------------------------------------------------------------

/// instance_scaled_matrix_get 0x8034d670 (69 instructions; was f_8034d670): out rows 0-2 = the instance's matrix with
/// column j scaled by scale[j], translations copied; with post != null each row r becomes (0, 0, 0, r.w) +
/// r.x·post[0] + r.y·post[1] + r.z·post[2] (post: 3 rows of 4)
void instance_scaled_matrix_get(const VolumeInstance& inst, float (*out)[4], const float (*post)[4]);

/// water_volume_view_list_build 0x8034cea0 (499 instructions; obj x0, view w1, F x2)
void water_volume_view_list_build(WaterVolumeObject& obj, uint32_t view, const ViewFrustum& f);

}  // namespace hr::port::water
