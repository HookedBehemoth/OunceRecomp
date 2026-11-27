// UNVERIFIED. The env cube manager, its capture requests (entries) and the capture units, at the engine's offsets: the
// fields env_cube_frame_setup 0x8035d6a0 (env/cube_frame_setup.h), env_cube_unit_position 0x8034d860 and f_8034d790
// (env/cube_unit_position.h) read and write. Exact layouts (the structs are the guest objects' first bytes; every
// field at its engine offset, static_asserts below). Pointers are addresses in the process that runs the port.
//
// Owner of every field: the engine's cube manager (agl CubeMapMgr-like, I), game state taken from captures except
// where a port here writes it (each field says which port writes it).
#pragma once

#include <cstddef>
#include <cstdint>

namespace hr::port::env {

/// A capture unit (the cube capture object: the units of EnvCubeUnitPool's lists and the entries' +0x160). Fields read
/// or written by the ports.
struct EnvCubeUnit {
    uint8_t unk_000[0x10];
    const uint8_t* texture = nullptr;   // +0x010: h[+0x40] its mip count (I) into the entry's +0x138 / +0x13c
    uint8_t unk_018[0x180 - 0x18];
    uint64_t unk_180 = 0;          // +0x180: env_cube_request_link only when +0x180 | +0x188 != 0 (meaning U)
    uint64_t unk_188 = 0;          // +0x188
    uint64_t unk_190 = 0;          // +0x190: both ports skip unless +0x190 | +0x198 == 0 (meaning U)
    uint64_t unk_198 = 0;          // +0x198
    uint8_t unk_1a0[0x278 - 0x1a0];
    float eye[3] = {};             // +0x278: the capture's eye (env_cube_unit_position writes it from the probe cube
                                   //   copy's +0x20, env_cube_unit_request from the pool's +0x450 when flags bit 2)
    uint8_t unk_284[0x2a0 - 0x284];
    float near_z = 0;              // +0x2a0: the face projection's near (P1; P2's when the manager's cull near <= 0)
    uint8_t unk_2a4[0x2c0 - 0x2a4];
    float far_z = 0;               // +0x2c0: the face projection's far
    uint8_t unk_2c4[0x29c0 - 0x2c4];
    uint32_t unk_29c0 = 0;         // +0x29c0: == +0x29c8: the entry takes the eye, near and far (meaning U)
    uint32_t unk_29c4 = 0;
    uint32_t unk_29c8 = 0;         // +0x29c8: = +0x29c0 when 0 at the request
    uint32_t unk_29cc = 0;
    uint32_t unk_29d0 = 0;         // +0x29d0: the pool's +0x444 at the request
    float unk_29d4 = 0;            // +0x29d4: +0x448
    float unk_29d8 = 0;            // +0x29d8: +0x44c
    uint8_t unk_29dc[0x2d70 - 0x29dc];
    uint64_t entry = 0;            // +0x2d70: the entry that holds it (env_cube_request_link only when 0)
    uint32_t flags = 0;            // +0x2d78: see EnvCubeUnitFlag
    uint32_t unk_2d7c = 0;
};
static_assert(offsetof(EnvCubeUnit, unk_180) == 0x180 && offsetof(EnvCubeUnit, eye) == 0x278 &&
              offsetof(EnvCubeUnit, near_z) == 0x2a0 && offsetof(EnvCubeUnit, far_z) == 0x2c0 &&
              offsetof(EnvCubeUnit, unk_29c0) == 0x29c0 && offsetof(EnvCubeUnit, unk_29d0) == 0x29d0 &&
              offsetof(EnvCubeUnit, entry) == 0x2d70 && offsetof(EnvCubeUnit, flags) == 0x2d78);

/// Bits of EnvCubeUnit::flags (w[+0x2d78])
namespace EnvCubeUnitFlag {
constexpr uint32_t kEnabled = 1u << 0;   // env_cube_unit_position needs it; cleared when an entry takes the eye
constexpr uint32_t kUnk1 = 1u << 1;      // cleared when the eye is set (meaning U)
constexpr uint32_t kPoolEye = 1u << 2;   // the request gives the unit the pool's default eye (+0x450)
}  // namespace EnvCubeUnitFlag

/// An intrusive list node (prev +0, next +8); a list is a sentinel node (sead-like: empty = both at itself)
struct EnvCubeListNode {
    EnvCubeListNode* prev = nullptr;   // +0x0
    EnvCubeListNode* next = nullptr;   // +0x8
};

/// The unit pool at manager+0x848 (f_8035e600's x0; I: [O+8] of the probe cube copy, the same offsets).
struct EnvCubeUnitPool {
    uint8_t unk_000[0x228];
    EnvCubeListNode units;          // +0x228: the raw cube list's sentinel (walked from either end)
    uint32_t unit_count = 0;        // +0x238
    int32_t unit_node_offset = 0;   // +0x23c: a unit's node is at unit + this
    EnvCubeListNode requests;       // +0x240: the request list's sentinel (link: in front of it; request: its next)
    int32_t request_count = 0;      // +0x250 [mgr+0xa98]
    int32_t request_node_offset = 0;   // +0x254: a unit's request node is at unit + this
    uint32_t target_count = 0;      // +0x258
    uint32_t unk_25c = 0;
    uint8_t* targets = nullptr;     // +0x260: 0x420 bytes each (the entry's +0x150)
    uint32_t target2_count = 0;     // +0x268
    uint32_t unk_26c = 0;
    uint8_t* targets2 = nullptr;    // +0x270: 0x420 bytes each (the entry's +0x158)
    uint8_t unk_278[0x440 - 0x278];
    uint32_t unk_440 = 0;           // +0x440: into the entry's +0x168
    uint32_t unk_444 = 0;           // +0x444: into the unit's +0x29d0
    float unk_448 = 0, unk_44c = 0; // +0x448, +0x44c: the unit's +0x29d4 / +0x29d8
    float default_eye[3] = {};      // +0x450
    uint8_t unk_45c[0x470 - 0x45c];
    uint32_t mode = 0;              // +0x470 [mgr+0xcb8]: bit 0 doubles the target's x1 / y1, bit 17 the depth swap
    uint8_t unk_474[0x660 - 0x474];
    uint8_t mutex[0x20];            // +0x660: the nn::os mutex of the lists
};
static_assert(offsetof(EnvCubeUnitPool, units) == 0x228 && offsetof(EnvCubeUnitPool, unit_count) == 0x238 &&
              offsetof(EnvCubeUnitPool, requests) == 0x240 && offsetof(EnvCubeUnitPool, request_count) == 0x250 &&
              offsetof(EnvCubeUnitPool, request_node_offset) == 0x254 && offsetof(EnvCubeUnitPool, targets) == 0x260 &&
              offsetof(EnvCubeUnitPool, targets2) == 0x270 && offsetof(EnvCubeUnitPool, unk_440) == 0x440 &&
              offsetof(EnvCubeUnitPool, default_eye) == 0x450 && offsetof(EnvCubeUnitPool, mode) == 0x470 &&
              offsetof(EnvCubeUnitPool, mutex) == 0x660 && sizeof(EnvCubeUnitPool) == 0x680);

/// The probe cube copy object [R+0xbf0] (0x50 bytes, probe_cube_copy_ctor 0x80ddc310; docs/graphics/ambient-probe.md)
struct EnvCubeProbeCopy {
    uint64_t vtable = 0;            // +0x00
    EnvCubeUnitPool* owner = nullptr;   // +0x08: the unit pool (I)
    uint64_t unk_10 = 0;            // +0x10: the probe cube texture
    float weight = 0;               // +0x18: W, the blend weight
    float weight_floor = 0;         // +0x1c
    float position[3] = {};         // +0x20: the next capture's eye (its writer: U)
    uint8_t unk_2c[0x3b - 0x2c];
    uint8_t source_index = 0;       // +0x3b: the source's index in the owner's unit list (toggled 0 / 1)
    uint8_t unk_3c = 0;
    int8_t delay = 0;               // +0x3d: frames to wait before the next request
    uint8_t unk_3e[2];
    uint32_t flags = 0;             // +0x40: bit 0 enables, bit 7 disables (EnvCubeCopyFlag)
    uint8_t unk_44[0xc];
};
static_assert(offsetof(EnvCubeProbeCopy, weight) == 0x18 && offsetof(EnvCubeProbeCopy, position) == 0x20 &&
              offsetof(EnvCubeProbeCopy, source_index) == 0x3b && offsetof(EnvCubeProbeCopy, delay) == 0x3d &&
              offsetof(EnvCubeProbeCopy, flags) == 0x40 && sizeof(EnvCubeProbeCopy) == 0x50);

namespace EnvCubeCopyFlag {
constexpr uint32_t kEnabled = 1u << 0;
constexpr uint32_t kDisabled = 1u << 7;
}  // namespace EnvCubeCopyFlag

/// A surface of the capture target (texture-like; the byte at +0xc0 goes into the face record, meaning U)
struct EnvCubeSurface {
    uint8_t unk_00[0xc0];
    uint8_t unk_c0 = 0;             // +0xc0
};

/// The capture target [[entry+0x150]+0x10]: its rectangle and eight surfaces
struct EnvCubeTarget {
    uint8_t unk_000[0x3c8];
    float rect[4] = {};             // +0x3c8: x0, y0, x1, y1 (x1 / y1 doubled when the manager's mode bit 0 is set)
    const EnvCubeSurface* surfaces[8] = {};   // +0x3d8..+0x410
};
static_assert(offsetof(EnvCubeTarget, rect) == 0x3c8 && offsetof(EnvCubeTarget, surfaces) == 0x3d8);

/// [entry+0x150]
struct EnvCubeTargetRef {
    uint8_t unk_00[0x10];
    const EnvCubeTarget* target = nullptr;   // +0x10
};

/// A capture request (0x1c0 bytes; the manager's array +0xef0, count +0xee8). +0x00..+0xbc is the face projection and
/// +0xc0..+0x127 the face camera of pass_env_cube_camera (not read here).
struct EnvCubeEntry {
    uint8_t unk_000[0x130];
    uint64_t unk_130 = 0;           // +0x130: = 0 at the request
    float mip_count[2] = {};        // +0x138, +0x13c: the unit texture's h[+0x40] (at least 1) as floats
    uint8_t unk_140[0x10];
    const EnvCubeTargetRef* target = nullptr;   // +0x150: the pool's targets + 0x420 i (0 past the count)
    const uint8_t* target2 = nullptr;           // +0x158: the pool's targets2 + 0x420 i (0 past the count)
    EnvCubeUnit* unit = nullptr;    // +0x160: 0 = no request
    uint32_t unk_168 = 0;           // +0x168: the pool's +0x440
    uint8_t unk_16c[0x178 - 0x16c];
    float eye[3] = {};              // +0x178: pass_env_cube_camera's eye (the unit's +0x278 at the request)
    float near_z = 0;               // +0x184: pass_env_cube_camera's near (the unit's +0x2a0)
    float far_z = 0;                // +0x188: its far (the unit's +0x2c0)
    int32_t face = 0;               // +0x18c: the face pass_env_cube_camera draws (w3 of the request, -1: kept)
    int32_t unk_190 = 0;            // +0x190: = -1 (pass_env_cube_camera rebuilds the camera when != +0x18c)
    uint8_t unk_194[4];
    uint8_t unk_198 = 0;            // +0x198: = 0 when a request is made here
    uint8_t unk_199[3];
    int32_t sh_pending = 0;         // +0x19c: > 0: f_8353fd00 (the SH update, I) each frame; = 0 at the request
    uint8_t unk_1a0 = 0;            // +0x1a0: = 0 at the request
    uint8_t unk_1a1[7];
    EnvCubeUnitPool* pool = nullptr;   // +0x1a8
    uint64_t unk_1b0 = 0;           // +0x1b0: = manager +0xef8 when a request is made here
    int8_t face_begin = 0;          // +0x1b8: the first face to draw this frame
    int8_t face_end = 0;            // +0x1b9: the end (7: the filter step instead of faces)
    uint8_t unk_1ba[6];
};
static_assert(offsetof(EnvCubeEntry, unk_130) == 0x130 && offsetof(EnvCubeEntry, target) == 0x150 &&
              offsetof(EnvCubeEntry, unit) == 0x160 && offsetof(EnvCubeEntry, eye) == 0x178 &&
              offsetof(EnvCubeEntry, near_z) == 0x184 && offsetof(EnvCubeEntry, face) == 0x18c &&
              offsetof(EnvCubeEntry, unk_198) == 0x198 && offsetof(EnvCubeEntry, sh_pending) == 0x19c &&
              offsetof(EnvCubeEntry, pool) == 0x1a8 && offsetof(EnvCubeEntry, unk_1b0) == 0x1b0 &&
              offsetof(EnvCubeEntry, face_begin) == 0x1b8 && sizeof(EnvCubeEntry) == 0x1c0);

/// A face record (0xc0 bytes; the manager's array +0x250, count +0x248; two a face)
struct EnvCubeFaceRecord {
    uint8_t unk_00[0x78];
    float rect[4] = {};             // +0x78: the target rectangle
    uint8_t unk_88[8];
    float rect_copy[4] = {};        // +0x90: copied as words
    uint32_t rotation = 0;          // +0xa0: w[[g_84cb4c38]]
    uint32_t unk_a4 = 0;            // +0xa4: = 0
    float unk_a8 = 0;               // +0xa8: = 1.0
    uint8_t unk_ac[4];
    uint8_t surface_bytes[8] = {};  // +0xb0: each target surface's +0xc0 (0 for none)
    uint8_t unk_b8 = 0;             // +0xb8: = 0x5c
    uint8_t unk_b9[7];
};
static_assert(offsetof(EnvCubeFaceRecord, rect) == 0x78 && offsetof(EnvCubeFaceRecord, rect_copy) == 0x90 &&
              offsetof(EnvCubeFaceRecord, surface_bytes) == 0xb0 && sizeof(EnvCubeFaceRecord) == 0xc0);

/// A uniform block's member table entry (12 bytes; view/types.h MemberEntry's layout)
struct EnvCubeMemberEntry {
    uint32_t count = 0;
    uint32_t offset = 0;            // +4
    uint16_t element_words = 0;
    uint16_t unk_a = 0;
};

/// The c3 block of a view at view+0x3e0 (exact: +0 the vtable, +0x10 the member table, +0x18 the current copy)
struct EnvCubeViewBlock {
    const uint64_t* vtable = nullptr;           // +0x00: slot 5 (+0x28) the alignment getter
    uint8_t unk_08[8];
    const EnvCubeMemberEntry* const* layout = nullptr;   // +0x10: [layout] the entries
    uint64_t current_cpu = 0;                   // +0x18: the current copy's CPU address
};

/// A model-scene view (0x480 bytes, the manager's view array +0x270)
struct EnvCubeView {
    uint8_t unk_000[0x3e0];
    EnvCubeViewBlock block;         // +0x3e0
    uint8_t unk_400[0x480 - 0x400];
};
static_assert(offsetof(EnvCubeView, block) == 0x3e0 && sizeof(EnvCubeView) == 0x480);

/// The manager's view array object at +0x258 (the x0 of ubo_model_scene_view_write, system_texture_table_write,
/// view_camera_set and ubo_view_pool_write)
struct EnvCubeViewArray {
    uint8_t unk_000[0xa];
    uint8_t flags = 0;              // +0x0a [mgr+0x262]: bit 1 skips the system texture refresh
    uint8_t unk_00b[5];
    uint32_t view_count = 0;        // +0x10 [mgr+0x268]
    uint32_t unk_14 = 0;
    EnvCubeView* views = nullptr;   // +0x18 [mgr+0x270]
    uint64_t system_textures[44] = {};   // +0x20 [mgr+0x278]
    uint8_t unk_180[8];
    struct Slot {
        uint8_t flags = 0;          // bit 0 cleared when the texture is refreshed
        uint8_t unk_01[15];
    } slots[44];                    // +0x188 [mgr+0x3e0]
};
static_assert(offsetof(EnvCubeViewArray, view_count) == 0x10 && offsetof(EnvCubeViewArray, views) == 0x18 &&
              offsetof(EnvCubeViewArray, system_textures) == 0x20 && offsetof(EnvCubeViewArray, slots) == 0x188);

/// One of the two key jobs (+0x48 and +0x148): the fields reset each frame
struct EnvCubeKeyJob {
    uint8_t unk_00[0x10];
    uint64_t unk_10 = 0;            // = 0xffffffff
    uint64_t unk_18 = 0;            // = 0
    uint8_t unk_20[0xc];
    uint32_t unk_2c = 0;            // = 0
    uint8_t unk_30[0x10];
    uint32_t unk_40 = 0;            // = 0
    uint8_t unk_44[0x100 - 0x44];
};
static_assert(sizeof(EnvCubeKeyJob) == 0x100);

/// The cube manager (= [scene+0x30f0]; x0 of env_cube_frame_setup)
struct EnvCubeManager {
    uint8_t unk_000[8];
    uint16_t flags = 0;             // +0x008: bit 2 = some entry has a request (EnvCubeManagerFlag)
    uint8_t lod = 0;                // +0x00a: into +0xf1c
    uint8_t faces_per_frame = 0;    // +0x00b
    int8_t face_count = 0;          // +0x00c: the faces given this frame
    uint8_t unk_00d[3];
    float cull_near = 0;            // +0x010: P2's near when > 0 (0.1)
    float cull_far = 0;             // +0x014: P2's far when > 0 (env_cube_cull_far_set: 45 or 100)
    uint32_t unk_018 = 0;           // +0x018: = 0 (&+0x18 into +0x1120)
    uint8_t unk_01c[0x48 - 0x1c];
    EnvCubeKeyJob key_job;          // +0x048
    EnvCubeKeyJob key_job2;         // +0x148
    uint32_t record_count = 0;      // +0x248
    uint32_t unk_24c = 0;
    EnvCubeFaceRecord* records = nullptr;   // +0x250
    EnvCubeViewArray views;         // +0x258
    uint8_t unk_6a0[0x848 - 0x6a0];
    EnvCubeUnitPool pool;           // +0x848: (+0xa98 its request count, +0xcb8 its mode)
    uint8_t unk_ec8[0xee8 - 0xec8];
    int32_t entry_count = 0;        // +0xee8
    uint32_t unk_eec = 0;
    EnvCubeEntry* entries = nullptr;   // +0xef0
    uint64_t unk_ef8 = 0;           // +0xef8
    uint8_t unk_f00[0xf18 - 0xf00];
    int32_t camera_count = 0;       // +0xf18: = face_count
    uint32_t camera_lod = 0;        // +0xf1c: = lod
    uint64_t camera_frustums[64] = {};   // +0xf20: view k's frustum (views + 0x480 k + 0x60)
    uint64_t unk_1120 = 0;          // +0x1120: &+0x18
    uint64_t unk_1128 = 0;          // +0x1128: &+0x30
    uint64_t unk_1130 = 0;          // +0x1130: &+0x48 (the key job)
    uint64_t unk_1138 = 0;          // +0x1138: &+0x148
    uint8_t unk_1140[8];
    uint64_t system_texture_sources[44] = {};   // +0x1148: non-null ones replace views.system_textures
    uint32_t gpu_record_count = 0;  // +0x12a8
    uint32_t unk_12ac = 0;
    uint8_t* gpu_records = nullptr; // +0x12b0: 0x600 bytes each (f_80365cf0's x0)
};
static_assert(offsetof(EnvCubeManager, cull_near) == 0x10 && offsetof(EnvCubeManager, key_job) == 0x48 &&
              offsetof(EnvCubeManager, key_job2) == 0x148 && offsetof(EnvCubeManager, record_count) == 0x248 &&
              offsetof(EnvCubeManager, views) == 0x258 && offsetof(EnvCubeManager, pool) == 0x848 &&
              offsetof(EnvCubeManager, entry_count) == 0xee8 && offsetof(EnvCubeManager, entries) == 0xef0 &&
              offsetof(EnvCubeManager, camera_count) == 0xf18 && offsetof(EnvCubeManager, camera_frustums) == 0xf20 &&
              offsetof(EnvCubeManager, unk_1120) == 0x1120 && offsetof(EnvCubeManager, system_texture_sources) == 0x1148 &&
              offsetof(EnvCubeManager, gpu_record_count) == 0x12a8 && offsetof(EnvCubeManager, gpu_records) == 0x12b0);

/// Hooks: nn::os::LockMutex 0x83c62460 / UnlockMutex 0x83c62470 on the pool's +0x660
void env_cube_pool_lock(EnvCubeUnitPool& pool);
void env_cube_pool_unlock(EnvCubeUnitPool& pool);

namespace EnvCubeManagerFlag {
constexpr uint16_t kActive = 1u << 2;
}  // namespace EnvCubeManagerFlag

namespace EnvCubeMode {
constexpr uint32_t kDoubleSize = 1u << 0;
constexpr int kDepthSwapBit = 17;
}  // namespace EnvCubeMode

}  // namespace hr::port::env
