// Verified against the phase-2 edits' readers (VfxSystem +0x950 / +0x958 at 0x812ae1b0 / 0x812ae1c0, +0xcd0 at
//   0x812ad9e0, ModuleSlot::k358 = list +0x110 at 0x81252c80) by line on 2026-11-27: 0 deviations fixed
// Verified against the offsets of the structs the vfx/ ports read (static_asserts; both vfx verifiers, each for its own files) by line on 2026-11-27: 2 deviations fixed
//   (VfxCallbackList::count and VfxModuleList::count are int32_t: the walkers load them with ldrsw)
// The NintendoWare Vfx3 draw path's objects as the phase-1 ports read them: the manager [g_84ea2ea8], the Vfx3 system
// ([mgr+0x1030]), emitter sets, emitters, renderer instances, the system's callback lists, and the info blocks the
// draw path builds on its stack (camera block, view parameters, method / eset / emitter / render infos). Only the
// fields the ported functions read or write are named; offsets are byte offsets in the guest objects (C: the listings
// of the functions in hr/port/vfx/*.cpp). Pointers are host pointers to the handed-over copies (hr/port/vfx/README.md).
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace hr::port::vfx {

// ---- the guest addresses the ports compare with (vtables, functions; C) ----

/// Renderer instance vtables (the factory-made renderer modules; every one shares slots +0x2d0..+0x3b0 and +0x500..
/// +0x538 with the base 0x84880738, only +0x2b8 (the draw) and the sub-slots +0x340..+0x378 / +0x540 differ)
enum class RendererVtable : uint64_t {
    kBase = 0x84880738,          // +0x2b8 f_81252340: ret
    kParticle = 0x84895c20,      // Vfx2ParticleRenderer: +0x2b8 vfx_particle_renderer_inst_draw 0x81291e00
    kStripeA = 0x84896548,       // +0x2b8 f_8129a130 (83 insns: vfx_renderer_draw_setup, then its own draws)
    kStripeB = 0x84896e70,       // +0x2b8 f_812a4420 (98 insns: draw_setup, gfx_draw_arrays_instanced)
    kStripeC = 0x84897798,       // +0x2b8 f_812a8dc0 (98 insns: draw_setup, gfx_draw_arrays_instanced)
    kGsysA = 0x84b3c820,         // +0x2b8 f_82be9960: ret
    kLight = 0x84b3d148,         // LightRenderer (+0x340 f_80836fd0 reads LightType, LightSourceRadius): +0x2b8 ret
    kGsysMesh = 0x84b3de50,      // +0x2b8 f_805e5bd0 (340 insns: draw_setup, desc_register_view, draw arrays)
    kGsysB = 0x84b3e778,         // +0x2b8 f_82becf50: ret
    kVolume = 0x84b3f0a0,        // VolumeRenderer (fluid_area_ctor): +0x2b8 f_805e5a20 = vfx_renderer_draw_setup
};

/// The gsys VfxSystemCallback object's vtable (the game's one callback object on the system's lists)
constexpr uint64_t kGsysSystemCallbackVtable = 0x84b3ffb8;
/// The static mesh primitive's vtable (slot +0x80 vfx_mesh_draw_instanced 0x812aaad0)
constexpr uint64_t kMeshPrimitiveVtable = 0x848989f8;
/// [mgr+0x1380] value that means "call sysbind_system" (f_80664580)
constexpr uint64_t kSysbindSystemFunction = 0x80664580;

// ---- small guest helpers ----

template <class T>
inline T load(const void* base, size_t off) {
    T v;
    std::memcpy(&v, static_cast<const uint8_t*>(base) + off, sizeof v);
    return v;
}

// ---- the gfx context (the dispatch's x1 / CB+0xb0) ----

/// The engine's graphics context; the vfx path below the dispatch gets its address + 8 (VfxCmd8)
struct VfxGfxContext {
    uint8_t unk_000[0xd8];
    void* nvn_command_buffer;            // +0x0d8 (the draws read it as [cmd8+0xd0])
    uint8_t unk_0e0[0x182 - 0xe0];
    uint8_t geometry_mode_locked;        // +0x182 (== 1: the dispatch leaves the geometry mode alone)
};
static_assert(offsetof(VfxGfxContext, nvn_command_buffer) == 0xd8);
static_assert(offsetof(VfxGfxContext, geometry_mode_locked) == 0x182);

/// The context address + 8 as the draw path passes it (vfx_draw_method x1 = dispatch x1 + 8)
using VfxCmd8 = uintptr_t;

// ---- the draw view, the view set and the pass context (engine records; read through offsets) ----

/// The pass context L (scene_method a6, CB+0xe8; render_job_record's sp+0x108 for the vfx item)
struct VfxPassContext {
    uint8_t unk_00[0x18];
    const uint8_t* targets;              // +0x18: +0x20 + 8k texture objects; +0x189 / +0x2a9 bytes
    uint8_t unk_20[0x8];
    VfxGfxContext* gfx;                  // +0x28 (the dispatch's geometry mode reset)
    uint8_t unk_30[0x3b - 0x30];
    uint8_t geometry_mode_dirty;         // +0x3b
    uint8_t unk_3c[0x5c - 0x3c];
    uint32_t flags;                      // +0x5c (bit 7: own targets; bit 14: cleared with the geometry mode)
    uint8_t unk_60[0x3];
    uint8_t camera_index;                // +0x63 (the camera record of [view+0x18], stride 0x480)
    uint8_t unk_64[0x9c - 0x64];
    int32_t pass_key;                    // +0x9c (pass_water_caller: 1 depth, 2 / 3 water)
    uint8_t unk_a0[0xb8 - 0xa0];
    uint64_t texture;                    // +0xb8
};
static_assert(offsetof(VfxPassContext, targets) == 0x18);
static_assert(offsetof(VfxPassContext, gfx) == 0x28);
static_assert(offsetof(VfxPassContext, geometry_mode_dirty) == 0x3b);
static_assert(offsetof(VfxPassContext, flags) == 0x5c);
static_assert(offsetof(VfxPassContext, camera_index) == 0x63);
static_assert(offsetof(VfxPassContext, pass_key) == 0x9c);
static_assert(offsetof(VfxPassContext, texture) == 0xb8);

/// The view's vfx group set ([view+0x5f8])
struct VfxGroupSet {
    const void* cull_scene;              // +0x00 (the gsys eset cull's M: gsys_cull.h VfxCullScene)
    const void* cull_view;               // +0x08 (its V: VfxCullView; null: no cull)
    uint8_t unk_10[0x68];
    int32_t groups[32];                  // +0x78 (the dispatch reads the low byte of each, has_emitters the word)
    int32_t count;                       // +0xf8
};
static_assert(offsetof(VfxGroupSet, count) == 0xf8);

/// One entry of the view's texture table ([view+0x450], stride 0x18)
struct VfxTextureTable {
    uint32_t count;                      // +0x00
    uint8_t unk_04[4];
    const uint64_t* textures;            // +0x08
    uint8_t current;                     // +0x10 (used when < count, else 0)
    uint8_t unk_11[7];
};
static_assert(sizeof(VfxTextureTable) == 0x18);

/// The draw view (by_method a4, scene_method a0). Its camera data [view+0x18] is a record of 0x480-byte cameras
/// (scene) or one large record V (by_method: +0x480.. view, +0x628.. projection, +0x6a8.. scalars)
struct VfxDrawView {
    uint8_t unk_0000[0x8];
    uint8_t index;                       // +0x0008 (the view set record index, scene_method)
    uint8_t unk_0009[0x18 - 0x9];
    const uint8_t* camera;               // +0x0018
    uint8_t unk_0020[0x448 - 0x20];
    uint32_t texture_table_count;        // +0x0448
    uint8_t unk_044c[4];
    const VfxTextureTable* texture_tables;   // +0x0450
    uint8_t unk_0458[0x5f8 - 0x458];
    const VfxGroupSet* groups;           // +0x05f8
    uint8_t unk_0600[0x54de - 0x600];
    uint8_t flags;                       // +0x54de (ViewFlag)
};
static_assert(offsetof(VfxDrawView, index) == 0x8);
static_assert(offsetof(VfxDrawView, camera) == 0x18);
static_assert(offsetof(VfxDrawView, texture_table_count) == 0x448);
static_assert(offsetof(VfxDrawView, texture_tables) == 0x450);
static_assert(offsetof(VfxDrawView, flags) == 0x54de);
static_assert(offsetof(VfxDrawView, groups) == 0x5f8);

/// view +0x54de
enum ViewFlag : uint8_t {
    kViewVfxA = 0x01,                    // bits 0 and 1 both set: the view draws vfx at all
    kViewVfxB = 0x02,
    kViewLastGroup = 0x04,               // scene_method: the dispatch also draws the system's last group
    kViewAltTarget = 0x08,               // the target set index (1) when the method / kind do not decide it
};

/// The view set (by_method a5, scene_method a2): records of 0x53d8 bytes
struct VfxViewSet {
    uint8_t unk_00[0x8];
    uint32_t count;                      // +0x08 (an index >= count reads record 0)
    uint8_t unk_0c[4];
    const uint8_t* records;              // +0x10
};
constexpr size_t kViewSetRecordSize = 0x53d8;

/// The fog record set (by_method a0): +0x1a must be 1; records of 0xb90 bytes at +0x10, count +8
struct VfxFogSet {
    uint8_t unk_00[0x8];
    uint32_t count;                      // +0x08
    uint8_t unk_0c[4];
    const uint8_t* records;              // +0x10 (record +0x18: the target object, its +0x68 the texture slot)
    uint8_t unk_18[2];
    uint8_t active;                      // +0x1a
};
static_assert(offsetof(VfxFogSet, active) == 0x1a);
constexpr size_t kFogRecordSize = 0xb90;

// ---- the camera block (CB, 0xf8 bytes, built by by_method / scene_method on the stack) ----

struct VfxCameraBlock {
    float view[3][4];                    // +0x00 (rows)
    float projection[4][4];              // +0x30 (rows)
    float eye[3];                        // +0x70 (-R^T t, fused as the method writes it)
    float width;                         // +0x7c
    float height;                        // +0x80
    float near_84;                       // +0x84 (to vfx_view_param_build on the stack)
    float far_88;                        // +0x88 (same)
    float value_8c;                      // +0x8c
    float value_90;                      // +0x90 (vfx_view_param_finish s1)
    float value_94;                      // +0x94
    float value_98;                      // +0x98
    float value_9c;                      // +0x9c
    const void* camera_extra;            // +0xa0 (V+0x4e0 / R+0x60)
    int32_t unk_a8;                      // +0xa8 (-1)
    uint32_t unk_ac;                     // +0xac (not written)
    VfxGfxContext* gfx;                  // +0xb0
    uint32_t view_index;                 // +0xb8 (to the view parameters' +0x0c)
    uint32_t method;                     // +0xbc
    uint32_t variation;                  // +0xc0 (the renderers' variation selector: ri+0xac)
    uint32_t unk_c4;                     // +0xc4
    uint64_t texture;                    // +0xc8
    int32_t target_d0;                   // +0xd0
    int32_t target_d4;                   // +0xd4
    uint64_t unk_d8;                     // +0xd8
    const VfxGroupSet* groups;           // +0xe0
    VfxPassContext* pass_ctx;            // +0xe8
    uint64_t unk_f0;                     // +0xf0
};
static_assert(offsetof(VfxCameraBlock, eye) == 0x70);
static_assert(offsetof(VfxCameraBlock, camera_extra) == 0xa0);
static_assert(offsetof(VfxCameraBlock, gfx) == 0xb0);
static_assert(offsetof(VfxCameraBlock, variation) == 0xc0);
static_assert(offsetof(VfxCameraBlock, pass_ctx) == 0xe8);
static_assert(sizeof(VfxCameraBlock) == 0xf8);

/// The view parameters (0x208 bytes, the dispatch's sp+0x20): defaults, then vfx_view_param_build / _finish
struct VfxViewParam {
    uint8_t unk_000[0xc];
    uint32_t view_index;                 // +0x00c (CB+0xb8)
    uint8_t unk_010[0xc];
    uint32_t unk_01c;                    // +0x01c (0)
    float near_default;                  // +0x020 (0.1)
    float far_default;                   // +0x024 (1000)
    uint8_t unk_028[0x8];
    float fov_default[2];                // +0x030 (pi/2, pi/2)
    float unk_038;                       // +0x038 (0)
    float epsilon_default;               // +0x03c (0.001)
    uint8_t unk_040[0x20];
    float sort_axis[3];                  // +0x060 (the list key's dot product)
    float sort_offset;                   // +0x06c
    uint8_t unk_070[0x208 - 0x70];
};
static_assert(offsetof(VfxViewParam, sort_axis) == 0x60);
static_assert(sizeof(VfxViewParam) == 0x208);

/// The dispatch's draw context (x29-0x20): what vfx_draw_list_build and vfx_draw_method get
struct VfxDrawContext {
    VfxViewParam* view;                  // +0x00
    VfxCameraBlock* camera;              // +0x08
    uint32_t variation;                  // +0x10 (CB+0xc0)
};

// ---- the draw list ----

struct VfxEmitterSet;

/// One draw list entry (16 bytes)
struct VfxDrawEntry {
    VfxEmitterSet* eset;                 // +0x0
    float key;                           // +0x8
    uint32_t zero;                       // +0xc
};
static_assert(sizeof(VfxDrawEntry) == 0x10);

/// The per-core entry vector ([[sys+0x50] + core*0x18])
struct VfxDrawEntryVector {
    VfxDrawEntry* begin;
    VfxDrawEntry* end;
    VfxDrawEntry* capacity;
};

struct VfxCoreDrawList {
    VfxDrawEntryVector* entries;         // +0x00
    uint8_t unk_08[0x10];
};
static_assert(sizeof(VfxCoreDrawList) == 0x18);

/// The system's group range ([sys+0x38] + group*0xc)
struct VfxGroupRange {
    int32_t begin;                       // +0x0
    int32_t end;                         // +0x4 (re-read each step)
    uint32_t unk_8;
};
static_assert(sizeof(VfxGroupRange) == 0xc);

/// The system's group's eset array ([sys+0x20] + group*0x18)
struct VfxGroupEsets {
    VfxEmitterSet** esets;               // +0x00
    uint8_t unk_08[0x10];
};
static_assert(sizeof(VfxGroupEsets) == 0x18);

/// The has-emitters table ([sys+0x68], stride 0x80)
struct VfxGroupMaskEntry {
    uint8_t unk_00[0x38];
    const uint64_t* group_masks;         // +0x38 (indexed by the group, sxtw)
    uint8_t unk_40[0x40];
};
static_assert(sizeof(VfxGroupMaskEntry) == 0x80);

// ---- the callback objects ----

/// A callback object on one of the system's lists (only its vtable is read here)
struct VfxCallbackObject {
    uint64_t vtable;                     // guest address; kGsysSystemCallbackVtable for the game's object
};

/// One callback list of the system (stride 0x18)
struct VfxCallbackList {
    VfxCallbackObject* const* items;     // +0x00
    int32_t count;                       // +0x08 (the walkers: ldrsw, cbz w; the presence getters: ldr w, cset ne)
    uint8_t unk_0c[0xc];
};
static_assert(sizeof(VfxCallbackList) == 0x18);

/// One entry of the per-DrawPass draw callbacks (sys+0x80, 0x40 entries)
struct VfxPassDrawCallback {
    uint64_t function;                   // +0x0 (guest address; 0: none)
    uint64_t pass_mask;                  // +0x8 (bit DrawPass; word DrawPass/64 from here)
};
static_assert(sizeof(VfxPassDrawCallback) == 0x10);

// ---- the system ----

struct VfxSystem {
    uint8_t unk_0000[0x20];
    VfxGroupEsets* group_esets;          // +0x0020
    int32_t group_count;                 // +0x0028 (f_8007f690: the last group is count - 1)
    uint8_t unk_002c[0x38 - 0x2c];
    VfxGroupRange* group_ranges;         // +0x0038
    uint8_t unk_0040[0x50 - 0x40];
    VfxCoreDrawList* draw_lists;         // +0x0050 (per core)
    uint8_t unk_0058[0x68 - 0x58];
    const VfxGroupMaskEntry* mask_entries;   // +0x0068
    int32_t mask_entry_count;            // +0x0070 (ldrsw)
    uint8_t unk_0074[0x80 - 0x74];
    VfxPassDrawCallback pass_draw[0x40]; // +0x0080
    uint8_t pass_draw_enabled[0x40];     // +0x0480 (byte per DrawPass, f_812ac560)
    const uint8_t* compute_groups;       // +0x04c0 (stride 0x18: +0 the group's VfxEmitter* array; vfx_compute_pass)
    int32_t compute_group_count;         // +0x04c8 (ldrsw)
    uint8_t unk_04cc[0x4d8 - 0x4cc];
    const int32_t* compute_counts;       // +0x04d8 (per group: the emitter count, re-read per emitter)
    uint8_t unk_04e0[0x708 - 0x4e0];
    int32_t slot_708;                    // +0x0708 (ldrsw)
    uint8_t unk_070c[0x718 - 0x70c];
    uint8_t* core_block_718;             // +0x0718 (per core, stride 0x1d0)
    uint8_t unk_0720[0x748 - 0x720];
    uint64_t* const* core_table_748;     // +0x0748 (per core, stride 0x18: the first pointer)
    uint8_t unk_0750[0x760 - 0x750];
    uint8_t* core_block_760;             // +0x0760 (per core, stride 0x10)
    uint8_t unk_0768[0x8a8 - 0x768];
    uint64_t value_8a8;                  // +0x08a8
    uint64_t value_8b0;                  // +0x08b0
    uint64_t value_8b8;                  // +0x08b8
    uint8_t unk_08c0[0x900 - 0x8c0];
    uint64_t* core_slot_900;             // +0x0900 (per core; f_8027c310 writes)
    uint8_t unk_0908[0x918 - 0x908];
    uint64_t* core_texture_918;          // +0x0918 (per core; vfx_core_texture_set writes)
    uint8_t unk_0920[0x930 - 0x920];
    uint64_t draw_key_function;          // +0x0930 (guest address; 0: the computed key stays)
    uint8_t unk_0938[0x950 - 0x938];
    uint64_t texture_bind_a;             // +0x0950 (guest function or 0: f_812ae1b0; phase 2, renderer_bind.cpp)
    uint64_t texture_bind_b;             // +0x0958 (guest function or 0: f_812ae1c0)
    uint8_t unk_0960[0x9a0 - 0x960];
    VfxCallbackList pass_bind;           // +0x09a0 (slot +0x140)
    uint8_t unk_09b8[0xc58 - 0x9b8];
    VfxCallbackList eset_check;          // +0x0c58 (slot +0xf8)
    VfxCallbackList emitter_check;       // +0x0c70 (slot +0x100)
    VfxCallbackList renderer_prepare;    // +0x0c88 (slot +0x108)
    VfxCallbackList renderer_check;      // +0x0ca0 (slot +0x110)
    VfxCallbackList renderer_check_cmd;  // +0x0cb8 (slot +0x118)
    VfxCallbackList program_bind;        // +0x0cd0 (slots +0x120, +0x128; phase 2, system_callbacks.cpp)
    VfxCallbackList renderer_bind;       // +0x0ce8 (slots +0x130, +0x138)
    VfxCallbackList renderer_post;       // +0x0d00 (slot +0x148)
    VfxCallbackList compute_check;       // +0x0d18 (slot +0x150; vfx_compute_pass)
    VfxCallbackList compute_program;     // +0x0d30 (slot +0x158; f_81269c40; its count gates the +0x160 walk again)
    VfxCallbackList compute_bind;        // +0x0d48 (slot +0x160; vfx_compute_2x1)
    VfxCallbackList compute_post;        // +0x0d60 (slot +0x168; vfx_compute_2x1)
    uint8_t unk_0d78[0xdd8 - 0xd78];
    VfxCallbackList eset_begin;          // +0x0dd8 (slot +0x190)
    VfxCallbackList eset_end;            // +0x0df0 (slot +0x198)
    VfxCallbackList emitter_begin;       // +0x0e08 (slot +0x1a0)
    VfxCallbackList emitter_end;         // +0x0e20 (slot +0x1a8)
    uint8_t unk_0e38[0xe68 - 0xe38];
    VfxCallbackList compute_begin;       // +0x0e68 (slot +0x1c0; vfx_compute_pass)
    VfxCallbackList compute_end;         // +0x0e80 (slot +0x1c8; vfx_compute_pass)
    uint8_t unk_0e98[0x2238 - 0xe98];
    int32_t draw_pass;                   // +0x2238 (vfx_draw's w2)
    uint8_t unk_223c[0x22d0 - 0x223c];
    float view_param_finish_s0;          // +0x22d0
};
static_assert(offsetof(VfxSystem, group_esets) == 0x20);
static_assert(offsetof(VfxSystem, group_count) == 0x28);
static_assert(offsetof(VfxSystem, group_ranges) == 0x38);
static_assert(offsetof(VfxSystem, draw_lists) == 0x50);
static_assert(offsetof(VfxSystem, mask_entries) == 0x68);
static_assert(offsetof(VfxSystem, mask_entry_count) == 0x70);
static_assert(offsetof(VfxSystem, slot_708) == 0x708);
static_assert(offsetof(VfxSystem, core_block_718) == 0x718);
static_assert(offsetof(VfxSystem, core_table_748) == 0x748);
static_assert(offsetof(VfxSystem, core_block_760) == 0x760);
static_assert(offsetof(VfxSystem, value_8a8) == 0x8a8);
static_assert(offsetof(VfxSystem, core_texture_918) == 0x918);
static_assert(offsetof(VfxSystem, renderer_check_cmd) == 0xcb8);
static_assert(offsetof(VfxSystem, pass_draw) == 0x80);
static_assert(offsetof(VfxSystem, pass_draw_enabled) == 0x480);
static_assert(offsetof(VfxSystem, core_slot_900) == 0x900);
static_assert(offsetof(VfxSystem, draw_key_function) == 0x930);
static_assert(offsetof(VfxSystem, pass_bind) == 0x9a0);
static_assert(offsetof(VfxSystem, eset_check) == 0xc58);
static_assert(offsetof(VfxSystem, renderer_bind) == 0xce8);
static_assert(offsetof(VfxSystem, program_bind) == 0xcd0);
static_assert(offsetof(VfxSystem, texture_bind_a) == 0x950);
static_assert(offsetof(VfxSystem, renderer_post) == 0xd00);
static_assert(offsetof(VfxSystem, eset_begin) == 0xdd8);
static_assert(offsetof(VfxSystem, emitter_end) == 0xe20);
static_assert(offsetof(VfxSystem, draw_pass) == 0x2238);
static_assert(offsetof(VfxSystem, compute_counts) == 0x4d8 && offsetof(VfxSystem, compute_post) == 0xd60);
static_assert(offsetof(VfxSystem, compute_begin) == 0xe68 && offsetof(VfxSystem, compute_end) == 0xe80);
static_assert(offsetof(VfxSystem, view_param_finish_s0) == 0x22d0);

// ---- the manager ([g_84ea2ea8]; g_84ca2bc8 is its GOT slot (= 0x84ea2ea8), so [[g_84ca2bc8]] is the same object) ----

struct VfxManager {
    uint8_t unk_0000[0x1030];
    VfxSystem* system;                   // +0x1030
    uint8_t unk_1038[0x1370 - 0x1038];
    uint64_t eset_mask;                  // +0x1370 (vs eset +0x30)
    uint32_t flags;                      // +0x1378 (ManagerFlag)
    uint8_t unk_137c[4];
    uint64_t bind_function;              // +0x1380 (guest address; kSysbindSystemFunction or another)
    uint8_t unk_1388[0x13ec - 0x1388];
    uint32_t method_enable;              // +0x13ec (bit per method)
    uint8_t unk_13f0[0x1410 - 0x13f0];
    float value_1410;                    // +0x1410 (f_83539260's s3; that function is a bare ret)
    uint8_t unk_1414[0x1960 - 0x1414];
    uint64_t profile_ticks[10];          // +0x1960 (indexed by the core's slot)
    uint64_t profile_start[6];           // +0x19b0 (per core)
    int32_t profile_slot[6];             // +0x19e0 (per core; 2 during the vfx draw, -1 after)
    uint8_t profile_off[6];              // +0x19f8 (per core; bit 0: no profiling)
};
static_assert(offsetof(VfxManager, system) == 0x1030);
static_assert(offsetof(VfxManager, flags) == 0x1378);
static_assert(offsetof(VfxManager, eset_mask) == 0x1370);
static_assert(offsetof(VfxManager, bind_function) == 0x1380);
static_assert(offsetof(VfxManager, value_1410) == 0x1410);
static_assert(offsetof(VfxManager, method_enable) == 0x13ec);
static_assert(offsetof(VfxManager, profile_ticks) == 0x1960);
static_assert(offsetof(VfxManager, profile_start) == 0x19b0);
static_assert(offsetof(VfxManager, profile_slot) == 0x19e0);
static_assert(offsetof(VfxManager, profile_off) == 0x19f8);

/// mgr +0x1378
enum ManagerFlag : uint32_t {
    kMgrAltTargets = 1u << 0,            // the per-kind target sets (scene_method)
    kMgrNoDraw = 1u << 1,                // the dispatch returns at once
    kMgrNoTailCall = 1u << 17,           // skips f_83539260 (a bare ret)
    kMgrTailFlag = 1u << 18,             // f_83539260's w5
};

// ---- emitter sets, emitters, renderers ----

struct VfxEmitter;

/// [eset+0x378] (f_81272400: [+0x48] then its +0x60 bit 0)
struct VfxEsetOwnerState {
    uint8_t unk_00[0x60];
    uint8_t ready;                       // +0x60
};
struct VfxEsetOwner {
    uint8_t unk_00[0x48];
    const VfxEsetOwnerState* state;      // +0x48
};

struct VfxEmitterSet {
    uint8_t unk_000[0x18];
    uint8_t alive;                       // +0x018 (== 1)
    uint8_t hidden;                      // +0x019 (bit 0: vfx_draw skips)
    uint8_t stopped;                     // +0x01a (bit 0: no list entry, no draw)
    uint8_t unk_01b[0x20 - 0x1b];
    int32_t emitter_count;               // +0x020 (ldrsw, re-read each step)
    uint8_t unk_024[4];
    float sort_bias;                     // +0x028
    uint8_t unk_02c[4];
    uint64_t group_mask;                 // +0x030 (vs mgr +0x1370)
    uint64_t method_mask;                // +0x038 (vs 1 << method)
    int64_t handle;                      // +0x040 (f_81271130; must be -1)
    uint8_t unk_048[8];
    const float* sort_offset;            // +0x050 (null: 0)
    uint8_t unk_058[0xa0 - 0x58];
    float sort_axis[4];                  // +0x0a0 (lane 3 is multiplied by 0)
    uint8_t occluder_cull;               // +0x0b0 (== 1: the gsys eset cull runs the occluder test)
    uint8_t unk_0b1[3];
    uint8_t view_cull;                   // +0x0b4 (== 1: the gsys eset cull tests the bounding sphere)
    uint8_t owner_gated;                 // +0x0b5 (== 1 / bit 0: the owner checks apply)
    uint8_t unk_0b6[0xf0 - 0xb6];
    VfxEmitter* const* emitters;         // +0x0f0
    uint8_t unk_0f8[0x108 - 0xf8];
    const float* cull_radius;            // +0x108 (null or 0: the gsys default [*g_84eb3030+0x13c])
    const float* cull_centre;            // +0x110 (null: the origin; 3 floats)
    uint8_t unk_118[0x270 - 0x118];
    float world[4][4];                   // +0x270 (columns 0..3; the bounding sphere's transform)
    uint8_t unk_2b0[0x300 - 0x2b0];
    float scale[3];                      // +0x300 (the radius times their maximum)
    uint8_t unk_30c[0x32c - 0x30c];
    float alpha;                         // +0x32c (|alpha| <= 2^-23: no draw)
    uint8_t unk_330[0x360 - 0x330];
    uint64_t value_360;                  // +0x360 (f_8002e3f0)
    uint8_t unk_368[0x378 - 0x368];
    const VfxEsetOwner* owner;           // +0x378
    const uint8_t* cull_state;           // +0x380 (b[+0xb] bit 2: the gsys eset cull passes it)
};
static_assert(offsetof(VfxEmitterSet, emitter_count) == 0x20);
static_assert(offsetof(VfxEmitterSet, method_mask) == 0x38);
static_assert(offsetof(VfxEmitterSet, sort_offset) == 0x50);
static_assert(offsetof(VfxEmitterSet, sort_axis) == 0xa0);
static_assert(offsetof(VfxEmitterSet, owner_gated) == 0xb5);
static_assert(offsetof(VfxEmitterSet, emitters) == 0xf0);
static_assert(offsetof(VfxEmitterSet, alpha) == 0x32c);
static_assert(offsetof(VfxEmitterSet, value_360) == 0x360);
static_assert(offsetof(VfxEmitterSet, owner) == 0x378);
static_assert(offsetof(VfxEmitterSet, cull_radius) == 0x108 && offsetof(VfxEmitterSet, world) == 0x270);
static_assert(offsetof(VfxEmitterSet, scale) == 0x300 && offsetof(VfxEmitterSet, cull_state) == 0x380);

struct VfxRenderer;

/// [em+0x88] (f_8126a0b0: [+0x30] then its +0x88 bit 0)
struct VfxEmitterOwnerState {
    uint8_t unk_00[0x88];
    uint8_t ready;                       // +0x88
};
struct VfxEmitterOwner {
    uint8_t unk_00[0x30];
    const VfxEmitterOwnerState* state;   // +0x30
};

struct VfxEmitter {
    uint8_t unk_000[0x20];
    int32_t kind;                        // +0x020 (1, 2 or 3; else UnexpectedDefaultImpl)
    uint8_t unk_024[4];
    uint64_t method_mask;                // +0x028 (vs 1 << method)
    uint8_t unk_030[0x50 - 0x30];
    VfxRenderer* const* renderers;       // +0x050
    int32_t renderer_count;              // +0x058 (ldrsw, read once)
    uint8_t unk_05c[0x88 - 0x5c];
    const VfxEmitterOwner* owner;        // +0x088
    uint8_t unk_090[0xd0 - 0x90];
    int32_t live_count;                  // +0x0d0 (the live particles)
    // +0x1f8, +0x970, +0x988: addresses handed to the render info (RenderInfo +0x50 / +0x58 / +0x60)
};
static_assert(offsetof(VfxEmitter, kind) == 0x20);
static_assert(offsetof(VfxEmitter, renderers) == 0x50);
static_assert(offsetof(VfxEmitter, owner) == 0x88);
static_assert(offsetof(VfxEmitter, live_count) == 0xd0);

/// A sub-module of a renderer instance ([r+0x30][i])
struct VfxModule {
    uint64_t vtable;
};

/// One of the renderer's per-slot module index lists (r+0x50 + 0x18k serves slot +0x318 + 8k)
struct VfxModuleList {
    const uint8_t* indices;              // +0x00 (indices into r+0x30)
    int32_t count;                       // +0x08 (ldrsw, cbz w: the walk counts the sign-extended value down to 0)
    uint8_t unk_0c[0xc];
};
static_assert(sizeof(VfxModuleList) == 0x18);

/// The module list slots the draw path fans out to (index into VfxRenderer::module_lists)
enum class ModuleSlot : uint8_t {
    k340 = 5,                            // +0x500 -> modules' +0x340 (before the checks)
    k348 = 6,                            // +0x508 -> +0x348 (draw check, AND)
    k350 = 7,                            // +0x510 -> +0x350 (draw check with cmd)
    k358 = 8,                            // +0x518 -> +0x358 (after the program bind; phase 2)
    k360 = 9,                            // +0x520 -> +0x360 (in the draw set-up)
    k368 = 10,                           // +0x528 -> +0x368 (after the draws)
    k370 = 11,                           // +0x530 -> +0x370 (primitive override)
    k378 = 12,                           // +0x538 -> +0x378 (instance count)
};

/// The renderer's resource ([r+0x190], slot +0x2d0 of every renderer vtable)
struct VfxRendererResource {
    uint64_t vtable;
    // +0x08..+0x0f: the variation byte table (vfx_particle_renderer_draw; phase 2)
};

/// A draw primitive (the renderer's +0x1f8 or a +0x370 module's)
struct VfxPrimitive {
    uint64_t vtable;                     // +0x00 (kMeshPrimitiveVtable: vfx_mesh_draw_instanced)
    int32_t sub_count;                   // +0x08 (>= 1: draws)
    uint32_t index_count;                // +0x0c
    // +0x10: the index buffer object (its address is the draw's argument)
};
static_assert(offsetof(VfxPrimitive, index_count) == 0xc);

struct VfxRenderer {
    uint64_t vtable;                     // +0x000 (RendererVtable)
    uint8_t unk_008[0x8];
    int32_t draw_pass;                   // +0x010 (f_80559f60, slot +0x3b0)
    uint8_t unk_014[0x24 - 0x14];
    uint32_t variation_bits[1];          // +0x024 (f_82bea440, slot +0x300; word v/32)
    uint64_t flag_bits[1];               // +0x028 (f_81252430, slot +0x2e0; qword v/64)
    VfxModule* const* modules;           // +0x030
    uint8_t unk_038[0x50 - 0x38];
    VfxModuleList module_lists[13];      // +0x050
    uint8_t unk_188[0x190 - 0x188];
    VfxRendererResource* resource;       // +0x190 (f_808387d0, slot +0x2d0)
    uint8_t unk_198[0x1f0 - 0x198];
    const uint32_t* mesh_ready;          // +0x1f0 ([[+0x1f0]] != 0: draw the primitive)
    VfxPrimitive* primitive;             // +0x1f8
    uint8_t unk_200[0x218 - 0x200];
    const uint32_t* sort_enabled;        // +0x218 (non-null and [[+0x218]] != 0: sorted runs)
};
static_assert(offsetof(VfxRenderer, draw_pass) == 0x10);
static_assert(offsetof(VfxRenderer, variation_bits) == 0x24);
static_assert(offsetof(VfxRenderer, flag_bits) == 0x28);
static_assert(offsetof(VfxRenderer, modules) == 0x30);
static_assert(offsetof(VfxRenderer, module_lists) == 0x50);
static_assert(offsetof(VfxRenderer, resource) == 0x190);
static_assert(offsetof(VfxRenderer, mesh_ready) == 0x1f0);
static_assert(offsetof(VfxRenderer, primitive) == 0x1f8);
static_assert(offsetof(VfxRenderer, sort_enabled) == 0x218);

// ---- the info blocks of the draw path (stack copies; the bind caches at +0x48..+0x77 of the method info flow
//      down and are written back after each emitter set / emitter) ----

/// The bind caches (method info +0x48..+0x77): the engine's last-bound state, written by the binds (phase 2)
struct VfxBindCache {
    uint64_t q0;                         // +0x00 (method info +0x48: 0)
    uint32_t w8, wc;                     // +0x08 / +0x0c (-1)
    uint64_t q10;                        // +0x10 (-1)
    uint32_t w18, w1c;                   // +0x18 / +0x1c (-1)
    uint64_t q20;                        // +0x20 (-1)
    uint32_t w28, w2c;                   // +0x28 / +0x2c (-1)
};
static_assert(sizeof(VfxBindCache) == 0x30);

/// vfx_draw_method's block (0x98, sp+8)
struct VfxMethodInfo {
    uint64_t core_slot;                  // +0x00 ([sys+0x900][core])
    uint64_t core_texture;               // +0x08 ([sys+0x918][core])
    uint64_t value_8a8;                  // +0x10
    uint64_t value_8b0;                  // +0x18
    uint64_t value_8b8;                  // +0x20
    VfxViewParam* view;                  // +0x28
    VfxSystem* system;                   // +0x30
    VfxCameraBlock* camera;              // +0x38
    uint32_t variation;                  // +0x40
    uint32_t unk_44;
    VfxBindCache cache;                  // +0x48
    uint8_t* core_block_718;             // +0x78
    uint64_t* core_entry_748;            // +0x80
    uint32_t slot_708;                   // +0x88
    uint32_t unk_8c;
    uint8_t* core_block_760;             // +0x90
};
static_assert(offsetof(VfxMethodInfo, cache) == 0x48);
static_assert(offsetof(VfxMethodInfo, core_block_718) == 0x78);
static_assert(sizeof(VfxMethodInfo) == 0x98);

/// vfx_draw's eset block (0x80, x29-0x80)
struct VfxEsetInfo {
    uint64_t head[5];                    // +0x00 (method info +0x00..+0x27)
    uint64_t method_mask;                // +0x28
    VfxViewParam* view;                  // +0x30
    VfxSystem* system;                   // +0x38
    VfxCameraBlock* camera;              // +0x40
    uint64_t cache_q0;                   // +0x48 (method info +0x48)
    uint32_t cache_w8, cache_wc;         // +0x50 / +0x54
    int32_t draw_pass;                   // +0x58
    int32_t core;                        // +0x5c
    uint32_t zero;                       // +0x60
    uint32_t unk_64;
    uint8_t* core_block_718;             // +0x68
    uint64_t* core_entry_748;            // +0x70
    uint32_t slot_708;                   // +0x78
    uint32_t unk_7c;
};
static_assert(offsetof(VfxEsetInfo, cache_q0) == 0x48);
static_assert(offsetof(VfxEsetInfo, draw_pass) == 0x58);
static_assert(sizeof(VfxEsetInfo) == 0x80);

/// vfx_draw's emitter block (0xb0, sp)
struct VfxEmitterInfo {
    uint64_t head[5];                    // +0x00 (method info +0x00..+0x27)
    uint64_t method_mask;                // +0x28
    VfxViewParam* view;                  // +0x30
    VfxSystem* system;                   // +0x38
    VfxEmitterSet* eset;                 // +0x40
    VfxCameraBlock* camera;              // +0x48
    VfxBindCache cache;                  // +0x50
    int32_t core;                        // +0x80
    int32_t draw_pass;                   // +0x84
    uint32_t variation;                  // +0x88
    uint32_t unk_8c;
    uint8_t* core_block_718;             // +0x90
    uint64_t* core_entry_748;            // +0x98
    uint32_t slot_708;                   // +0xa0
    uint32_t unk_a4;
    uint8_t* core_block_760;             // +0xa8
};
static_assert(offsetof(VfxEmitterInfo, cache) == 0x50);
static_assert(offsetof(VfxEmitterInfo, core) == 0x80);
static_assert(sizeof(VfxEmitterInfo) == 0xb0);

/// vfx_emitter_draw's render block (0xd0, sp): what every renderer slot gets
struct VfxRenderInfo {
    uint64_t head[5];                    // +0x00
    uint64_t method_mask;                // +0x28 (draw_setup tests bit draw_pass_used of it)
    VfxViewParam* view;                  // +0x30
    VfxSystem* system;                   // +0x38
    VfxEmitterSet* eset;                 // +0x40
    VfxEmitter* emitter;                 // +0x48
    uintptr_t emitter_1f8;               // +0x50 (em + 0x1f8)
    uintptr_t emitter_970;               // +0x58 (em + 0x970)
    uintptr_t emitter_988;               // +0x60 (em + 0x988)
    VfxCameraBlock* camera;              // +0x68
    VfxBindCache cache;                  // +0x70
    int32_t draw_pass;                   // +0xa0 (the system's pass, [sys+0x2238])
    int32_t core;                        // +0xa4
    int32_t renderer_pass;               // +0xa8 (the renderer's DrawPass; the +0x108 callback may rewrite it)
    int32_t variation;                   // +0xac (the selector, 0 when the renderer lacks it)
    uint8_t* core_block_718;             // +0xb0
    uint64_t* core_entry_748;            // +0xb8
    uint32_t slot_708;                   // +0xc0
    uint32_t unk_c4;
    uint8_t* core_block_760;             // +0xc8 (the particle sort's run buffer)
};
static_assert(offsetof(VfxRenderInfo, camera) == 0x68);
static_assert(offsetof(VfxRenderInfo, cache) == 0x70);
static_assert(offsetof(VfxRenderInfo, renderer_pass) == 0xa8);
static_assert(offsetof(VfxRenderInfo, core_block_760) == 0xc8);
static_assert(sizeof(VfxRenderInfo) == 0xd0);

/// The primitive draw's info (inst_draw's sp, 0x2c)
struct VfxMeshInfo {
    VfxCameraBlock* camera;              // +0x00 (ri+0x68)
    int32_t core;                        // +0x08 (ri+0xa4)
    int32_t draw_pass;                   // +0x0c (ri+0xa0)
    int32_t variation;                   // +0x10 (ri+0xac)
    uint32_t unk_14;
    uint8_t* core_block_718;             // +0x18 (ri+0xb0)
    uint64_t* core_entry_748;            // +0x20 (ri+0xb8)
    uint32_t slot_708;                   // +0x28 (ri+0xc0)
};

/// The renderer callbacks' block (f_812adae0 / f_812ae1e0, 0x8c at sp)
struct VfxCallbackDrawArgs {
    uint64_t head[5];                    // +0x00 (ri+0x00..+0x27)
    VfxViewParam* view;                  // +0x28 (ri+0x30)
    VfxSystem* system;                   // +0x30 (ri+0x38)
    VfxEmitterSet* eset;                 // +0x38 (ri+0x40)
    VfxEmitter* emitter;                 // +0x40 (ri+0x48)
    VfxCameraBlock* camera;              // +0x48 (ri+0x68)
    uint64_t cache_q0;                   // +0x50 (ri+0x70)
    uint64_t method_mask;                // +0x58 (ri+0x28)
    int32_t draw_pass;                   // +0x60 (ri+0xa0)
    uint8_t cache_w8_wc[8];              // +0x64 (ri+0x78, unaligned)
    int32_t core;                        // +0x6c (ri+0xa4)
    uint32_t zero;                       // +0x70
    uint32_t unk_74;
    uint8_t* core_block_718;             // +0x78 (ri+0xb0)
    uint64_t* core_entry_748;            // +0x80 (ri+0xb8)
    uint32_t slot_708;                   // +0x88 (ri+0xc0)
};
static_assert(offsetof(VfxCallbackDrawArgs, method_mask) == 0x58);
static_assert(offsetof(VfxCallbackDrawArgs, core) == 0x6c);
static_assert(offsetof(VfxCallbackDrawArgs, slot_708) == 0x88);

/// The per-DrawPass draw callbacks' block (draw_setup sp, 0x30)
struct VfxPassDrawArgs {
    VfxSystem* system;                   // +0x00 (ri+0x38)
    VfxEmitterSet* eset;                 // +0x08 (ri+0x40)
    VfxEmitter* emitter;                 // +0x10 (ri+0x48)
    VfxRenderer* renderer;               // +0x18
    VfxCameraBlock* camera;              // +0x20 (ri+0x68)
    int32_t renderer_pass;               // +0x28 (ri+0xa8)
    int32_t variation;                   // +0x2c (ri+0xac)
};

/// The list key callback's block (list build x29-0x38)
struct VfxDrawKeyArgs {
    VfxSystem* system;
    VfxViewParam* view;
    VfxCameraBlock* camera;
};

/// The particle sort's run descriptor (inst_draw x29-0x18)
struct VfxSortRuns {
    uint8_t* buffer;                     // +0x00 ([[ri+0xc8]]; the sorted entries are written here, 8 bytes each,
                                         //        the particle index at +4)
    int32_t live_count;                  // +0x08
    uint32_t capacity;                   // +0x0c ([[ri+0xc8]+8] >> 3)
    uint16_t one;                        // +0x10 (1)
};

}  // namespace hr::port::vfx
