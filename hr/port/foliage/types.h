// Verified against the field reads / writes and hook call sites of the ported functions (0x82c222a0.., 0x82c22820..,
// 0x80582be0.., 0x80583e70.., 0x808833e0.., 0x80cb2a40.., 0x80c63b80..), the block defaults 0x834bc040 / 0x834bc090 /
// 0x80365940 and their pointers g_84cb4f98..g_84cb4fa8, by line on 2026-11-27: 0 deviations fixed
// The foliage culling types shared by the draw-list, impostor, mesh-placement and placement-file ports: the foliage
// system's program table and flags, the culling context's foliage fields, the scene culling object's unit / grid /
// draw-list records, the GPU block objects (agl ShaderStorageBlock-like, 0x90 bytes) the code devirtualizes, the
// program variation choice the code inlines at every dispatch, and the hooks for the engine calls that emit GPU work
// or read state the port does not own.
//
// Guest objects are named by meaning; each field's guest offset is in its trailing comment. A GuestAddr is a guest
// address: the ports compute every bind argument as the engine does (object address + offset) and pass it to the
// hooks, so the integration maps the same addresses the engine would bind. Structures here are not memory overlays;
// the integration fills them from the handed-over state (hr/port/foliage/README.md lists each input and its source).
#pragma once

#include <cstdint>
#include <vector>

namespace hr::port::foliage {

using GuestAddr = uint64_t;

// ---- program variations (inlined at every dispatch; the README's "Program variation choice") ----

/// One option of a program's variation table (0x28 bytes apart from [set+0x30])
struct ProgramOption {
    uint16_t stride = 0;                        // +0x20: the option's weight in the variation index
};

struct ShaderProgram;

/// The variation set a program points to ([prog+8])
struct ProgramVariationSet {
    const ShaderProgram* default_program = nullptr;   // +0x10: index 0
    uint32_t variation_count = 0;                     // +0x18
    const ShaderProgram* variations = nullptr;        // +0x20: index k + 1 is variations[k] (0x170 bytes apart)
    uint32_t option_count = 0;                        // +0x28
    const ProgramOption* options = nullptr;           // +0x30
};

/// A compute program (one 0x170-byte variation object)
struct ShaderProgram {
    GuestAddr address = 0;                            // the object's own address (shader_program_bind's x0)
    const ProgramVariationSet* set = nullptr;         // +0x08
};

/// The option's stride as the code inlines it: options[d] when d < option_count, else options[0] (C: every dispatch's
/// "cmp count, #d; b.ls" ladder, e.g. 0x82c2241c..0x82c22490)
inline uint32_t option_stride(const ProgramVariationSet& set, uint32_t d) {
    return d < set.option_count ? set.options[d].stride : set.options[0].stride;
}

/// How the code extends the variation index before scaling it by 0x170 (umaddl or smaddl, per site)
enum class IndexExtend : uint8_t { kUnsigned, kSigned };

/// The variation for index `idx` (C: 0x82c22494..0x82c224c4 and the same block at each site): 0 the set's default
/// program; else variation idx - 1 when idx - 1 < variation_count, else the first variation.
inline const ShaderProgram* variation_select(const ProgramVariationSet& set, uint32_t idx, IndexExtend extend) {
    if (idx == 0) return set.default_program;                       // ldr x, [set, #0x10]
    const uint32_t k = idx - 1;                                     // sub w, w, #1
    if (k >= set.variation_count) return set.variations;            // cmp; b.hs (x = [set+0x20])
    const int64_t i = extend == IndexExtend::kSigned ? (int64_t)(int32_t)k : (int64_t)(uint64_t)k;
    return set.variations + i;                                      // umaddl / smaddl k, #0x170, [set+0x20]
}

/// FoliageShader.sharcb's programs, in the table's order ([F+0xf8]+0x18; the code takes entry i only when the table's
/// count > i, else entry 0)
enum class FoliageProgram : uint32_t {
    kDrawList = 0,          // foliage_draw_list: FOLIAGE_TYPE VFC_TYPE ENABLE_GRASS_CUT UPDATE_PROJ_SHADOW_CULLING IS_DYNAMIC IS_OUTPUT_GATHER_QUERY
    kDrawListUnified = 1,   // foliage_draw_list_unified: VFC_TYPE ENABLE_GRASS_CUT UPDATE_PROJ_SHADOW_CULLING IS_OUTPUT_GATHER_QUERY
    kMeshTurf = 2,          // foliage_mesh_turf: STEP MOTION_OUTPUT_ENABLED ENABLE_VFOC SPECIAL_MODE
    kMeshLeaf = 3,          // foliage_mesh_leaf: STEP FOLIAGE_TYPE ENABLE_VFOC MOTION SPECIAL
    kMeshImpostor = 4,      // foliage_mesh_impostor: FOLIAGE_TYPE VFC_TYPE IS_DEPTH_SHADOW MOTION SPECIAL
};

/// The program table ([F+0xf8])
struct FoliageProgramTable {
    uint32_t count = 0;                               // +0x10
    std::vector<const ShaderProgram*> programs;       // +0x18: FoliageProgram order
};

// ---- the foliage system (F = [[g_84c9f2c8]] = [g_84e42540]) ----

/// F+0x2b0 (the code reads it as a byte, a halfword or a doubleword; only bits 0..13 are tested)
namespace SystemFlag {
constexpr uint16_t kDrawListsOff = 1u << 2;            // every dispatch here returns at once
constexpr uint16_t kProjShadowCulling = 1u << 3;       // ORed into UPDATE_PROJ_SHADOW_CULLING
constexpr uint16_t kLowTreeImpostorOff = 1u << 4;      // cull_dispatch_lists skips LowTree
constexpr uint16_t kOrnamentOff = 1u << 5;             // cull_dispatch_lists skips Ornament; no Ornament leaf mesh
constexpr uint16_t kUndergrowth4LeafOff = 1u << 6;     // mesh placement group 0
constexpr uint16_t kUndergrowth8LeafOff = 1u << 7;     // mesh placement group 1
constexpr uint16_t kTurfOff = 1u << 8;                 // byte F+0x2b1 bit 0
constexpr uint16_t kGridLeafOff = 1u << 12;            // groups 0 and 1
constexpr uint16_t kOrnamentLeafOff = 1u << 13;        // group 2 (with kOrnamentOff)
constexpr uint16_t kLowTreeLeafOffMask = 0x2010;       // group 3 off when any is set (ldrh; tst #0x2010)
}  // namespace SystemFlag

struct FoliageSystem {
    uint8_t flags_30 = 0;                             // +0x30: bit 0 no program table (the draw-list dispatches bind null)
    const FoliageProgramTable* programs = nullptr;    // +0xf8
    GuestAddr manager = 0;                            // +0x120: the vegetation manager (VegetationManagerOffset)
    uint8_t flags_141 = 0;                            // +0x141: bit 0 every dispatch here returns at once
    uint16_t flags = 0;                               // +0x2b0: SystemFlag
};

/// The vegetation manager's blocks the binds name (offsets from FoliageSystem::manager)
namespace ManagerOffset {
constexpr uint64_t kNodeTree = 0x18;                  // SsboNodeTree
constexpr uint64_t kShootBranchParam = 0xa8;          // UboShootBranchParam
constexpr uint64_t kShootLeafParam = 0x130;           // UboShootLeafParam
constexpr uint64_t kTurfParam = 0x470;                // cTurfParam (bound as UboShootLeafParam by the turf pass)
constexpr uint64_t kBehaviourOrnament = 0x580;        // SsboVegeBehaviour(_Ornament), 0x480 words
constexpr uint64_t kBehaviourLowTree = 0x610;         // SsboVegeBehaviour(_LowTree), 0x200 words
constexpr uint64_t kShootBranchIds = 0x820;           // vegetation_shootbranch_id_lookup's map
constexpr uint64_t kShootLeafIds = 0x880;             // vegetation_shootleaf_id_lookup's map
}  // namespace ManagerOffset

// ---- GPU block objects (0x90 bytes; vtable slots compared with the image's defaults) ----

/// The vtable slots the code compares (guest code addresses)
struct GpuBlockVtable {
    GuestAddr flush_for_read = 0;   // +0x10: default 0x834bc090 (g_84cb4fa0): calls +0x58 with {0, 2}
    GuestAddr alignment = 0;        // +0x28: default ssb_alignment_get 0x80365940 (g_84cb4fa8): returns +0x88
    GuestAddr barrier = 0;          // +0x58: default 0x834bc040 (g_84cb4f98): Barrier(0x28) when +0x30 is set
};

constexpr GuestAddr kBlockFlushForReadDefault = 0x834bc090;
constexpr GuestAddr kSsbAlignmentGet = 0x80365940;
constexpr GuestAddr kBlockBarrierDefault = 0x834bc040;

struct GpuBlock {
    GuestAddr address = 0;                   // the object's own address
    const GpuBlockVtable* vtable = nullptr;  // +0x00
    GuestAddr pool = 0;                      // +0x30: the memory pool (null: none)
    uint32_t size = 0;                       // +0x40: one member's size
    uint16_t element_count = 0;              // +0x48: members per copy
    uint8_t copies = 0;                      // +0x4a: high nibble the current copy
    GuestAddr gpu_address = 0;               // +0x80
    uint32_t storage_alignment = 0;          // +0x88
};

/// A ring of objects: element (index < count ? index : 0), `stride` bytes apart from `base` (smaddl: the index is
/// sign-extended)
struct ObjectRing {
    uint32_t index = 0;                       // the ring's current index
    uint32_t count = 0;
    GuestAddr base = 0;
    const GpuBlock* blocks = nullptr;         // the elements' contents where a port reads them (else null)
};

inline uint32_t ring_slot(const ObjectRing& r) { return r.index < r.count ? r.index : 0; }   // cmp; csel lo
inline GuestAddr ring_element(const ObjectRing& r, uint32_t stride) {
    return r.base + (uint64_t)((int64_t)(int32_t)ring_slot(r) * (int64_t)stride);           // smaddl
}

// ---- the scene culling object (scn = [C+0x338]) ----

/// The scene's state word +8 (read with ldapr)
namespace SceneState {
constexpr uint32_t kReady = 1u << 1;
}

/// A unit placement record: 0x48 bytes at scn+0x598 + set * 0x90 + kind * 0x48 (set 0 dynamic / banc, 1 the .flnt
/// files; kind 0 LowTree, 1 Ornament)
struct UnitRecord {
    uint8_t flags = 0;              // +0x08: bit 0 filled (cull_task_block_fill 0x80cb2ef4; the writers update the word, readers ldrb)
    uint32_t kind = 0;              // +0x0c
    uint32_t enabled = 0;           // +0x10
    uint32_t count = 0;             // +0x20: units
    ObjectRing headers;             // +0x1c index, +0x28 count, +0x30 base: 0x90 blocks (SsboUnitPlacement)
    ObjectRing lists;               // +0x1c index, +0x38 count, +0x40 base: 0x28 lists (SsboUnitPlacementForWrite)
};

/// A draw list: 0x40 bytes at scn+0x6d0 + kind * 0x40
struct DrawListRecord {
    GuestAddr address = 0;          // scn + 0x6d0 + kind * 0x40 (SsboUnitPlacement_DrawList)
    ObjectRing ring;                // +0x10 index, +0x18 count, +0x20 base: 0x90 blocks (the indirect arguments)
};

/// A grid placement record: 0x130 bytes at scn+0x878 + u * 0x130, u = placement type - 4 (u >= 6: the first)
struct GridRecord {
    GuestAddr address = 0;
    uint8_t loaded = 0;             // +0x08: 1 when filled (foliage_placement_file_load / f_80c63e70 0x80c64090)
    uint32_t cell_count = 0;        // +0x14: the file's word 1 (0x80c63f0c)
    GpuBlock header;                // +0x38: SsboUnitPlacement (embedded)
    // +0x108: SsboUnitPlacement_DrawList (address + 0x108)
    ObjectRing draw_list;           // +0x118 index, +0x120 count, +0x128 base: the draw list's 0x90 blocks (the
                                    // mesh placement's indirect arguments; vegetation_mesh_placement reads records
                                    // 0, 1 and 3 (scn+0x990.., +0xac0.., +0xd20..), blocks needed for those)
};

struct FoliageScene {
    GuestAddr address = 0;
    uint32_t state = 0;                     // +0x08: SceneState (ldapr)
    uint32_t grass_cut_off = 0;             // +0x10: ENABLE_GRASS_CUT is (this == 0)
    UnitRecord units[2][2];                 // +0x598: [set][kind]
    DrawListRecord draw_lists[2];           // +0x6d0: [kind]
    GridRecord grids[6];                    // +0x878
};

namespace SceneOffset {
constexpr uint64_t kGrassCut = 0x58;        // SsboGrassCut (a List)
constexpr uint64_t kGather = 0x88;          // SsboGather
constexpr uint64_t kTransState = 0x788;     // SsboImpostorTransState_* lists (0x28 apart)
constexpr uint64_t kDrawLists = 0x6d0;
constexpr uint64_t kGrids = 0x878;
constexpr uint64_t kGridRecord = 0x130;
constexpr uint64_t kGridDrawList = 0x108;
constexpr uint64_t kGridHeader = 0x38;
constexpr uint64_t kGridGather = 0x1b0;     // FoliageSsboGather of the grid leaf groups (vegetation_mesh_placement)
constexpr uint64_t kLieStateOrnament = 0x738;   // SsboLieState (a List), Ornament leaf mesh
constexpr uint64_t kLieStateLowTree = 0x760;    // SsboLieState (a List), LowTree leaf mesh
}  // namespace SceneOffset

// ---- the culling context (C, vtable 0x84b44a70) ----

/// C+0x138 (the culling context's flags; f_80ded650 sets 0x17c: bits 2..6 and 8)
namespace CullFlag {
constexpr uint32_t kOcclusion = 1u << 2;              // occlusion master
constexpr uint32_t kDrawListVfc = 1u << 3;            // VFC_TYPE: (flags & 0x180c) == 0xc
constexpr uint32_t kLeafVfoc = 1u << 4;               // leaf ENABLE_VFOC: (flags & 0x1814) == 0x14
constexpr uint32_t kImpostorVfc = 1u << 5;            // impostor VFC_TYPE: (flags & 0x24) == 0x24, ...
constexpr uint32_t kTurfVfoc = 1u << 6;               // turf ENABLE_VFOC: (flags & 0x1844) == 0x44
constexpr uint32_t kPassMark = 1u << 7;               // f_834bb770(cmd, 1 / 0) around cull_pass_calls_a
constexpr uint32_t kUnifiedDrawList = 1u << 8;        // cull_pass_calls_a runs cull_grass_cut_dispatch
constexpr uint32_t kOcclusionOffMask = 0x1800;        // bits 11 / 12: no occlusion anywhere
constexpr uint32_t kGridInVegetationPass = 1u << 13;  // the grid dispatch moves to cull_pass_vegetation
constexpr uint32_t kDrawListVfcMask = 0x180c, kDrawListVfcOn = 0xc;
constexpr uint32_t kLeafVfocMask = 0x1814, kLeafVfocOn = 0x14;
constexpr uint32_t kTurfVfocMask = 0x1844, kTurfVfocOn = 0x44;
constexpr uint32_t kImpostorVfcBits = 0x24;
}  // namespace CullFlag

/// SPECIAL_MODE's source C+0x2aa0: the option is set when the word is not the NaN 0x7fc00000 the ctor stores
constexpr uint32_t kSpecialModeOff = 0x7fc00000;

/// The view object ([C+0x2a0])
struct CullView {
    GuestAddr ubo_ctx = 0;              // +0x488: UboCtx
    uint8_t proj_shadow = 0;            // +0x3e9: ORed into UPDATE_PROJ_SHADOW_CULLING
};

/// A parameter node of the stage's foliage parameters ([[C+0x2a90]+0x150]; the weak-link walk as in
/// libs agl_Parameter.h, cast type g_84ca3288)
struct FoliageParamLink {
    GuestAddr object = 0;               // +0x00 (null: dead)
    uint32_t generation = 0;            // +0x0c
};
struct FoliageParamNode {
    GuestAddr address = 0;
    uint64_t has_parent = 0;            // +0x10
    const FoliageParamLink* link = nullptr;   // +0x18
    uint32_t link_generation = 0;       // +0x20
    uint8_t disable_vfoc_impostor = 0;  // +0x87: DisableVfocImpostor (the code XORs the byte with 1)
    uint8_t own_flags = 0;              // +0xaa: bit 0 the value is this node's own
};

struct CullCtx {
    GuestAddr address = 0;
    uint32_t flags = 0x17c;                         // +0x138: CullFlag
    const CullView* view = nullptr;                 // +0x2a0
    // +0x2a8: UboBindless (embedded; address + 0x2a8)
    const FoliageScene* scene = nullptr;            // +0x338
    GuestAddr mesh_objects = 0;                     // +0x340: object a (MeshObjectOffset)
    bool has_stage = false;                         // +0x2a90 != 0
    const FoliageParamNode* stage_params = nullptr; // [[C+0x2a90]+0x150]
    uint32_t special_mode = kSpecialModeOff;        // +0x2aa0
    // +0x2ad0: the gather query queue (FoliageHooks::gather_queue_pop); +0x2af8: the done list
};

namespace CtxOffset {
constexpr uint64_t kBindless = 0x2a8;
constexpr uint64_t kGatherQueue = 0x2ad0;
constexpr uint64_t kGatherDone = 0x2af8;
}  // namespace CtxOffset

/// Object a ([C+0x340]): its lists / headers by offset
namespace MeshObjectOffset {
constexpr uint64_t kStalk = 0x148;                  // SsboMeshPlacement_Stalk
constexpr uint64_t kPlacements = 0x1f0;             // the per-shadow mesh placement sets (0x210 apart)
constexpr uint64_t kShootLeaf = 0xb8;               // LowTree SsboMeshPlacement_ShootLeaf within a set
constexpr uint64_t kShootBranch = 0x168;            // LowTree SsboMeshPlacement_ShootBranch within a set
constexpr uint64_t kPlacementSet = 0x210;
// the mesh placement's lists (vegetation_mesh_placement; Lists of 0x28 bytes: +0x10 index, +0x18 count, +0x20 blocks)
constexpr uint64_t kFlower = 0x8;                   // FoliageSsboFlower
constexpr uint64_t kLeaf = 0x38;                    // SsboMeshPlacement_Leaf
constexpr uint64_t kMeshTemp = 0x70;                // SsboMeshTemp of leaf group g at +0x70 + g * 0x28 (LowTree: +0xe8)
constexpr uint64_t kMeshTempStride = 0x28;
constexpr uint64_t kBlade = 0x110;                  // SsboMeshPlacement_Blade
constexpr uint64_t kMeshPlacement1 = 0x188;         // SsboMeshPlacement1 (turf)
constexpr uint64_t kMeshPlacement4 = 0x1c0;         // SsboMeshPlacement4 (turf)
constexpr uint64_t kTurfTemp = 0x610;               // SsboMeshTemp of the turf
}  // namespace MeshObjectOffset

/// The depth-grid source (DBX = [[[[g_84c9e880 = &g_84eb50a8]+0x58]]+0x1b70]+0x10, Z0 = [[g_84eb50a8]+0x58])
struct DepthGridInputs {
    GuestAddr dbx = 0;                  // the DBX array base
    uint8_t slot = 0;                   // [DBX+0x1d3]
    GuestAddr shadow_textures = 0;      // [Z0+0x19c0]: the projection-shadow textures (0x5d8 apart)
    uint32_t shadow_texture_count = 0;  // [Z0+0x19b8]
};

/// AglOcclusionDepthData: DBX + slot * 0x90 + 0x2d70 (umaddl)
inline GuestAddr occlusion_depth_block(const DepthGridInputs& d) {
    return d.dbx + (uint64_t)d.slot * 0x90u + 0x2d70u;
}
/// The projection-shadow texture binds 0 / 1 (C: 0x82c226b4..0x82c226e8)
inline GuestAddr proj_shadow_texture0(const DepthGridInputs& d) { return d.shadow_textures + 0x1c0; }
inline GuestAddr proj_shadow_texture1(const DepthGridInputs& d) {
    return d.shadow_textures + (d.shadow_texture_count > 1 ? 0x5d8u : 0u) + 0x1c0;
}

/// The gather query the queue hands out (f_80587b30): the fields the bind copies into a stack List
struct GatherQueryItem {
    GuestAddr address = 0;
    uint64_t unk_18 = 0;                // +0x18
    uint32_t unk_20 = 0;                // +0x20
    uint32_t unk_28 = 0;                // +0x28
    uint64_t unk_30 = 0;                // +0x30
};

/// The stack List the dispatches build for SsboGatherQuery (0x28 bytes)
struct GatherQueryList {
    GuestAddr vtable = 0;               // +0x00: g_84b44770 + 0x10
    uint64_t unk_08 = 0;                // +0x08: item +0x18
    uint32_t unk_10 = 0;                // +0x10: item +0x20
    uint32_t unk_18 = 0;                // +0x18: item +0x28
    uint64_t unk_20 = 0;                // +0x20: item +0x30
};
constexpr GuestAddr kGatherQueryListVtable = 0x84b44770 + 0x10;

inline GatherQueryList gather_query_list(const GatherQueryItem& it) {
    return {kGatherQueryListVtable, it.unk_18, it.unk_20, it.unk_28, it.unk_30};
}

/// Everything the dispatches read besides their arguments
struct DispatchInputs {
    const FoliageSystem* system = nullptr;
    const CullCtx* ctx = nullptr;
    DepthGridInputs depth;
};

// ---- hooks: the engine calls the ports leave to the integration ----

struct FoliageHooks {
    virtual ~FoliageHooks() = default;

    /// shader_program_bind 0x802a1760(prog, cmd)
    virtual void program_bind(const ShaderProgram* prog, GuestAddr cmd) = 0;
    /// f_80583170(cmd, prog, name, slot, ubo, 0): a uniform block by name (slot: the engine's hint)
    virtual void ubo_bind_named(GuestAddr cmd, const ShaderProgram* prog, const char* name, int32_t slot, GuestAddr ubo) = 0;
    /// cull_header_bind_named 0x805848d0(cmd, prog, name, object, label): a block object's current copy by name
    virtual void header_bind_named(GuestAddr cmd, const ShaderProgram* prog, const char* name, GuestAddr object,
                                   const char* label) = 0;
    /// cull_list_bind_named 0x80585c40(cmd, prog, name, list, 0)
    virtual void list_bind_named(GuestAddr cmd, const ShaderProgram* prog, const char* name, GuestAddr list) = 0;
    /// cull_list_bind_named 0x80585c40(cmd, prog, "SsboGatherQuery", &stack list, 0)
    virtual void gather_query_bind(GuestAddr cmd, const ShaderProgram* prog, const GatherQueryList& list) = 0;
    /// f_802a67c0(prog, cmd, index, texture): a texture by the program's sampler index
    virtual void texture_bind(const ShaderProgram* prog, GuestAddr cmd, uint32_t index, GuestAddr texture) = 0;
    /// nvnCommandBufferDispatchCompute([g_84cad910]) on [cmd+0xd8]
    virtual void dispatch(GuestAddr cmd, uint32_t x, uint32_t y, uint32_t z) = 0;
    /// nvnCommandBufferDispatchComputeIndirect([g_84cad928]) on [cmd+0xd8]
    virtual void dispatch_indirect(GuestAddr cmd, uint64_t address) = 0;
    /// nvnCommandBufferBarrier([g_84cadaa8]) on [cmd+0xd8]
    virtual void barrier(GuestAddr cmd, uint32_t bits) = 0;
    /// A block's vfunc +0x10 when not kBlockFlushForReadDefault: (block, cmd, 0)
    virtual void block_flush_for_read(const GpuBlock& block, GuestAddr cmd, uint32_t arg) = 0;
    /// A block's vfunc +0x58 when not kBlockBarrierDefault: (block, cmd, &{first, second})
    virtual void block_barrier(const GpuBlock& block, GuestAddr cmd, uint32_t first, uint32_t second) = 0;
    /// A block's vfunc +0x28 when not kSsbAlignmentGet
    virtual uint32_t block_alignment(const GpuBlock& block) = 0;
    /// f_80587b30(C+0x2ad0): the next gather query (null: none)
    virtual const GatherQueryItem* gather_queue_pop(GuestAddr queue) = 0;
    /// f_82c235c0(C+0x2af8, item)
    virtual void gather_done_push(GuestAddr list, const GatherQueryItem& item) = 0;
    /// ldset w1 = 1 on [env+0xc0]: the old word (0: this caller writes the block first)
    virtual uint32_t env_block_claim(GuestAddr env) = 0;
    /// ubo_env_block_write 0x808a3050(pipeline, 0)
    virtual void env_block_write(GuestAddr pipeline, uint32_t arg) = 0;
    /// The parent object's vfunc 0 (object, &g_84ca3288): the object as a foliage parameter node, or null
    virtual const FoliageParamNode* param_cast(GuestAddr object) = 0;
};

/// The block's vfunc +0x58 (block, cmd, &{first, second}); its default 0x834bc040 does nothing without a pool, else
/// Barrier((second & 2) ? 0x28 | (second & 1) : ((second & 1) ? 0x21 : 0)) (C: 0x834bc040..0x834bc07c, sbfx / bfxil /
/// csel). The engine calls the slot unconditionally in vegetation_grid_draw_list_dispatch (0x82c229c4) and inlines the
/// default elsewhere; the port inlines the default at both.
inline void block_barrier(const GpuBlock& b, GuestAddr cmd, uint32_t first, uint32_t second, FoliageHooks& h) {
    if (b.vtable->barrier != kBlockBarrierDefault) return h.block_barrier(b, cmd, first, second);
    if (b.pool == 0) return;                                                   // cbz x8 (+0x30)
    const uint32_t low = (uint32_t)(0u - (second & 1u)) & 0x21u;              // sbfx #0, #1; and #0x21
    const uint32_t high = 0x28u | (second & 1u);                              // bfxil w10 (0x28), w8, #0, #1
    h.barrier(cmd, (second & 2u) ? high : low);                                // tst #2; csel eq
}

/// The block's flush-for-read as cull_dispatch_lists / vegetation_mesh_placement inline it (C: 0x80583f84..0x80583fd8):
/// vfunc +0x10 (block, cmd, 0), whose default 0x834bc090 calls +0x58 with {0, 2} (Barrier 0x28)
inline void block_flush_for_read(const GpuBlock& b, GuestAddr cmd, FoliageHooks& h) {
    if (b.vtable->flush_for_read != kBlockFlushForReadDefault) return h.block_flush_for_read(b, cmd, 0);
    block_barrier(b, cmd, 0, 2, h);                                            // mov x8, #0x200000000
}

/// The current copy's GPU address (C: 0x8058460c..0x80584694): [+0x80] + (copies >> 4) * element_count *
/// ((size + a - 1) & -b), a and b the alignment slot's two results (umull of the 16-bit count and the nibble, then umaddl
/// of its low word)
inline uint64_t block_copy_address(const GpuBlock& b, FoliageHooks& h) {
    uint32_t a, al;
    if (b.vtable->alignment == kSsbAlignmentGet) {
        a = b.storage_alignment, al = b.storage_alignment;                 // ldr w27, [x26, #0x88]; mov w0, w27
    } else {
        a = h.block_alignment(b);                                          // blr (B87)
        al = h.block_alignment(b);                                         // re-compared slot, blr again (B97)
    }
    const uint32_t aligned = (b.size + a - 1u) & (0u - al);
    const uint32_t per_copy = (uint32_t)((uint64_t)b.element_count * (uint64_t)(b.copies >> 4));   // umull, low word
    return b.gpu_address + (uint64_t)per_copy * (uint64_t)aligned;           // umaddl
}

}  // namespace hr::port::foliage
