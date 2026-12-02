// The guest objects the ports read, raw, by guest address (engine block 0x22100, games/oot/patches/model_mirror.c
// snap_obj / snap_record), taken at the compared present. An adapter builds a port's structs from these at the
// engine offsets the port's headers name (hr/port/render/cull_cpu_shapes_types.h, cull/model_views.h,
// shadow/types.h, vfx/types.h ...). Tags mirror the patch's SNAP_* enum; the patch's comment on each names the
// object, its size and the count it is read with.
//
// Records of the hooks' own (a call's arguments) sit at synthetic addresses 0xffff << 48 | tag << 32 | sequence.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <vector>

#include "../hrhost/engine_blocks.h"

namespace hr {

enum class GuestTag : uint16_t {
    kCcsCall = 1,          // {u64 model, u64 views, u64 ctx, u32 flags, u32 view count, u32 arena slot, u32 0}
    kModel = 2,            // 0x300
    kCullParams = 3,       // [model+0x38] 0x40
    kLodBlocks = 4,        // [model+0x40] 0x100 per view index; per view B = [[m+0x40]+0x100 v+0x70] 0x80 and [B+0x20]
                           //   w[B+0x18] bytes; [g_84ca6db8] 0x10 (the frame word +0xc)
    kInstanceSet = 5,      // [model+0x48] 0xa0, and its parameters [X+8] 0x12 (the drawers read h[+0x10])
    kInstancePtrs = 6,     // [X+0x10]
    kInstance = 7,         // 0xa0
    kViewFlags = 8,        // [model+0x50] 0x20
    kSphere = 9,           // [model+0x60] 0x10
    kLodOwner = 10,        // [model+0x88] 0x90; the LOD params [[m+0x78]+0x18] 0x90; S+0xd50 0xf0, S+0x1510 0x18,
                           //   [[S+0xd50]+0x150] 0x60; record {u64 S, its vtable +0x0 / +0x8 as guest code addresses}
    kItemPtrs = 11,        // [model+0x158]
    kItem = 12,            // 0x90
    kEntries = 13,         // [model+0x100] 0x70 each
    kViewCaches = 14,      // [[model+0x38]] 0x78 each
    kView = 15,            // 0x830
    kCamera = 16,          // [V+0x18+8k] 0x378
    kContext = 17,         // K+0x100 0x40, K+0xae0 0x320, K+0x3b00 0x80
    kReadback = 18,        // [K+0x138] + 0x5548 v + 0x54d0, 0x30; with both 0x600 bits in h[R+0x54dc]: [R+0x54e8] +
                           //   0x18 b[R+0x54e1], 0x18
    kMaterials = 19,       // [[model+0x38]+8] 0x14 each
    kVariants = 20,        // [[model+0x38]+0x10] 0xc each
    kItemSlots = 21,       // [SI+0x68] 0x6a8 (the LOD lists +0x638, the LOD count +0x69c, geometry mode / mesh kind +0x69e, task count +0x6a4)
    kItemRuns = 22,        // [SI+0x78] 0x18 per view index
    kLodList = 23,         // [[SI+0x68]+0x638] 0x270 x the LOD count b[[SI+0x68]+0x69c]
    kUniform = 24,         // [I+0x90] 0x90
    kQueue = 25,           // a pass queue 0x100
    kQueueRecords = 26,    // [Q+0x20] 8 x w[Q+0x2c]
    kQueueRecord = 27,     // 0x18
    kEmitterList = 28,     // [em+0x2c8] 16 x w[em+0x2d0]
    kEmitterBuffer = 29,   // a bound buffer range's contents at its GPU address (every storage bind and vfx uniform bind, as at the bind)
    kSunShadow = 30,       // 0x15d0
    kShadowModule = 31,    // L+0xae0 0xf00
    kShadowSettings = 32,  // [A+8] 0x1a40
    kPassSlots = 33,       // [A+0x600] 0x28 each
    kShadowEntries = 34,   // [A+0xef0] 0x68 each
    kCascadeRecords = 35,  // [F+0x390] 0x628 each
    kQueueSets = 36,       // [L+0x3280] 0x830 each
    kViewElement = 37,     // 0x5500
    kRecordedJob = 38,     // 0x70
    kPipeline = 39,        // L+0x140 0x40, +0x3270 0x20, +0x3b00 0x80, +0x3c00 0x40; records {u64 L, u64 V, u32 i, u32 0}
    kKeyRecords = 40,      // [Q+0x38] 0xe0 x w[Q+0x40]
    kJobPtrs = 41,         // [key+0xd0] 8 x w[key+0xc8]
    kEmitter = 42,         // 0xc00
    kEmitterOwner = 43,    // [em+0x88] 0x100, its state 0x90
    kEsetOwner = 44,       // [eset+0x378] 0x100
    kPassJobCall = 45,     // a pass_job_caller call (synthetic address): {u64 V, u32 index, u16 h[V+0x54dc], u16 0, 6 x 0x100 the queues as at the call}
    kFolBind = 46,         // a foliage named bind (synthetic address: model_mirror.c struct fol_bind), and the bound object's 0x90 bytes at its address
    kGatherQuery = 47,     // a gather query seen (synthetic: struct gather_rec {u64 query, u32 where 0 grass-cut pop / 1 draw-list pop / 2 read-back, u32 raw, 0x40 bytes})
    kGatherBlocks = 48,    // a query's ring [q+0x30] 0x90 x w[q+0x28]
    kModelClass = 49,      // per kCcsCall model (record): {u64 model, the vtable slots +0x0, +0x68, +0x190, +0x1e8, +0x1f0,
                           //   +0x2a0, +0x2e8, the defaults [g_84ca3148], [g_84ca3158], [g_84ca3100], [g_84ca3010],
                           //   [g_84cb5d20], [g_84cd98e8], [g_84cd98e0], the event sink's [[m+0x90]] +0x0 / +0x10 (guest
                           //   code addresses), b[g_84ca3058], [g_84ca3050], the vtable slot +0x258 (region E1's cube cull)}
    kParamChain = 50,      // the view parameter's chain f_80d12740 reads per material: [m+0x110] 8 x n, M 0x80, [M] 0x90,
                           //   [[M]+0x88] 0x10, [[M]+0x10] 8, the table 0x28, the record 0x18, the value 0x30;
                           //   and the animation controller [m+0x168] 0x48
    kTeraKeep = 51,        // a drawn Ground record with a null rebind node (synthetic: model_mirror.c struct tera_keep: record,
                           //   entry; per k 0/2/3/6/7/8 {slot, sampler, node, frame node, frame texture, texture id})
    kImageBase = 52,       // record, per present: {u64 hos_img_addr(hos_image_base), u64 hos_image_base}; image ranges
                           //   are recorded at their relocated (host) address
    kItemClass = 53,       // record, per distinct shape item vtable: {u64 [SI] raw, its slots +0x30, +0x38, +0x40, +0x50,
                           //   +0x60, +0x58 (the drawer) as guest code addresses}
    kShapeDefaults = 54,   // record, per present: [g_84ca3100], [g_84cb5d60], [g_84cb5d80], [g_84cb5d88], [g_84cb5d90],
                           //   [g_84cb5928], [g_84cb5dc0] as guest code addresses
    kShapeIndices = 55,    // [model+0x30] 2 x h[model+0x24]
    kFshp = 56,            // an fshp 0x60, its LOD meshes [F+0x18] 0x38 x b[F+0x5b] and their submeshes [mesh+0] 8 x h[mesh+0x34];
                           //   a shape entry's world sphere [E+0x38] 0x14 and world boxes [E+0x40] 0x20 per LOD submesh
    kBlocksClass = 57,     // record, per model (region G): {u64 model, its vtable slots +0xc8, +0x1e8, +0x2a8, +0x2b0, +0x320
                           //   as guest code addresses}
    kBlocksDefaults = 58,  // record, per present (region G): [g_84ca3150], [g_84ca3160], [g_84ca30f8], [g_84ca30c8] as guest
                           //   code addresses; and (object) the member table [[[g_84cb5a08]]+0xa0] 0xc0
    kShapeSlots = 59,      // region G, per shape entry E: its slot records [E+0x20] 0x48 x n, each slot's NVNbuffer [slot+8]
                           //   0x18, its pool [NB+8] 0x28 and the block at the pool's CPU mapping + [NB+0x10] 0x100, the
                           //   staging [E+0x50] (<= 0x100); the model's shape records [m+0x160] 0x10 x h[m+0xf4]
    kSkeleton = 60,        // region G: the skeleton [m+0xf8] 0x48, its resource 0x40, index table, inverse binds, world
                           //   [S+0x20] 0x40 x bones, bones 0x58 x, records 0x60 x, buffer records [S+0x38] 0x48 x copies
    kDrawerTable = 61,     // record, per present: the instanced drawer table 0x84c304a0, 512 x {u64 function (a guest code
                           //   address), i64 adjust} (render/occlusion_gated_draw_types.h DrawerEntry)
    kVfxCall = 62,         // record: a draw_method_dispatch call (model_mirror.c struct vfx_call; hr/vfx_port.cpp CallRec)
    kVfxMethod = 63,       // record: its vfx_draw_method call: the view parameters 0x210 and the sorted list (struct vfx_method)
    kVfxOut = 64,          // record: an engine output of the effects' hooks (struct vfx_out)
    kVfxObj = 65,          // the effects' draw path objects (model_mirror.c mirror_vfx_walk: the sizes there)
    kVfxCode = 66,         // record: {u64 field address, u64 its vtable / function as a guest address}
    kVfxSort = 67,         // record: a vfx_particle_sort_runs result (struct vfx_sort, then count x 8 bytes)
    kQueueBuild = 68,      // record: draw_queues_build's {u64 manager M, u64 the tls slot word} (model_mirror.c mirror_queue_build)
    kQueueObj = 69,        // its inputs: M, the layers' ranges, views, record lists and records, model view words, groups
    kViewPasses = 70,      // a view's pass setup f_80553cd0 in order: {L, E, a0}, the key frame (0xc0), g_83e400e0 (0x100)
    kViewPassesObj = 71,   // its inputs: the pipeline L's ranges and objects, the view element E's
    kVfxEmitterQuery = 72, // f_83613830 (E, 0x13)'s result in pass_tone_target_gate: {E, result}
    kItemEntries = 73,     // a shape item's program entries [SI+0x60] b[SI+0x5f] x (1 + its largest slot entry)
    kViewBlockList = 74,   // a model's per-view block list [[m+0x40] + 0x100 v + 0x68] 0x58
    kKeyMaskFn = 75,       // record, per pass key K of a view pass setup: {u64 K, u64 [[K+0x50]+0x10] (a guest code address)}
    kLoopDefaults = 77,    // record: [g_84ca3468], [g_84cb5d50] (guest code addresses): the 0x80 record loop's inlined defaults
    kMaterialCopy = 78,    // region G, ubo_material_copy_write's inputs per material: M 0x80, its shading 0xa8, the table, block
                           // offsets, masks, buffer records and their blocks (dev 3), the value store
    kDrawShape = 87,       // record: draw_shape 0x8008f8e0's inputs (model_mirror.c snap_draw_shape: kind 0 per delegate-drawn item,
                           // kind 1 the globals; segments {u64 address, u32 size, u32 0, bytes padded to 8} after a 24-byte header)
    kQueryFrame = 88,      // the occlusion query pool's part the cull reads, at every present (model_mirror.c SNAP_QUERY_FRAME):
                           // the pool slot, P 0x140, its flags, the allocation's block and the blocks the view records name
    kCubeFaceSet = 86,     // region E1's inputs, once a present at the first cull call: [ctx+0x2f08] and its +0x540, [ctx+0x30f0] =
                           // the cube manager M 0x12b8, its face cameras [M+0xf20 + 8k] 0x268 each (k below w[M+0xf18])
    kEnvCube = 84,         // record: the env cube capture's memory (model_mirror.c mirror_env_cube_gate, kind 0: {u32 kind,
                           // u32 segments, u64 S, u64 V}, then segments {u64 address, u32 size, u32 0, bytes padded to 8}) and
                           // the gate's query result (mirror_env_cube_query, kind 1: a = the result, its +0x40..+0x4f)
    kCameraAlpha = 83,     // record: f_80291fc0's (the camera alpha renderer's) game-logic inputs (model_mirror.c struct
                           // camalpha_rec, the item records, then the blocks' current copies)
    kOcclusion = 82,       // record: pass_occlusion_depth's game-logic inputs and the query set (model_mirror.c struct
                           // occlusion_rec, the query records, then the blocks' current copies)
    kCluster = 81,         // record: view_frustum_cluster_dispatch's game-logic inputs (model_mirror.c struct cluster_rec, then
                           // the index list, the bounding records, the eod records, the occlusion depth's bytes)
    kVfxTexDesc = 80,      // record per descriptor id the effects bind: {u32 kind (1 texture, 2 sampler), u32 id, u32 words[10]
                           // (texture: GPU lo / hi, w, h, NVN format, target, depth, levels, view bits | format << 8, swizzle),
                           // 0x30 bytes nvn_samp_par (sampler), char name[128] (the texture store record)} (mirror_vfx_texture_handle)
    kMaterialRecords = 79, // record per parameter table X: {u64 [X+0x20], u64 count}, then the records 0x18 each (+0 a guest
                           // code address)
    kPassObserver = 76,    // record, per view element E: {E, its observer's notify, enabled and member functions, the
                           // defaults [g_84cb5d98] [g_84caa400] [g_84caa3f8] [g_84caa3d8]} (guest code addresses)
};

struct GuestObjects {
    struct Range {
        GuestTag tag{};
        bool ok = false;   // false: unreadable in the game (the bytes zero)
        std::vector<uint8_t> bytes;
    };
    long long present = -1;
    std::multimap<uint64_t, Range> ranges;   // by start address (the same address may hold several sizes / tags)
    size_t largest = 0;                      // the largest range (bounds the containing-range search)

    static constexpr uint64_t kRecordBase = 0xffffull << 48;
    static constexpr uint64_t record_address(GuestTag t, uint32_t seq) { return kRecordBase | (uint64_t)t << 32 | seq; }

    /// The bytes [a, a + n) when one readable range holds them (null: not captured)
    const uint8_t* find(uint64_t a, size_t n) const {
        if (!a || !n) return nullptr;
        for (auto it = ranges.upper_bound(a); it != ranges.begin();) {
            --it;
            if (a - it->first > largest) break;
            const Range& r = it->second;
            if (r.ok && a + n <= it->first + r.bytes.size()) return r.bytes.data() + (a - it->first);
        }
        return nullptr;
    }
    /// find, from the ranges of one tag only (the objects as that hook took them, not another's of other times)
    const uint8_t* find(uint64_t a, size_t n, GuestTag tag) const {
        if (!a || !n) return nullptr;
        for (auto it = ranges.upper_bound(a); it != ranges.begin();) {
            --it;
            if (a - it->first > largest) break;
            const Range& r = it->second;
            if (r.tag == tag && r.ok && a + n <= it->first + r.bytes.size()) return r.bytes.data() + (a - it->first);
        }
        return nullptr;
    }
    bool read(uint64_t a, void* out, size_t n, GuestTag tag) const {
        const uint8_t* p = find(a, n, tag);
        if (p) std::memcpy(out, p, n);
        return p != nullptr;
    }
    bool read(uint64_t a, void* out, size_t n) const {
        const uint8_t* p = find(a, n);
        if (p) std::memcpy(out, p, n);
        return p != nullptr;
    }
    template <typename T> T get(uint64_t a, T fallback = T{}) const {
        T v = fallback;
        read(a, &v, sizeof v);
        return v;
    }
    /// The hooks' records of one tag, in their order
    std::vector<const Range*> records(GuestTag t) const {
        std::vector<const Range*> out;
        const uint64_t lo = record_address(t, 0), hi = record_address(t, 0xffffffffu);
        for (auto it = ranges.lower_bound(lo); it != ranges.end() && it->first <= hi; ++it) out.push_back(&it->second);
        return out;
    }
    size_t count(GuestTag t) const {
        size_t c = 0;
        for (const auto& [a, r] : ranges) c += r.tag == t && a < kRecordBase;
        return c;
    }

    /// The range of exactly (a, size, tag) (null: none)
    Range* exact(uint64_t a, size_t size, GuestTag tag) {
        for (auto [it, end] = ranges.equal_range(a); it != end; ++it)
            if (it->second.tag == tag && it->second.bytes.size() == size) return &it->second;
        return nullptr;
    }
    const Range* exact(uint64_t a, size_t size, GuestTag tag) const { return const_cast<GuestObjects*>(this)->exact(a, size, tag); }

    /// Applies a present's EB_GUEST_DELTA (hrhost/engine_blocks.h guest_delta_head; model_mirror.c fs_flush) to this
    /// copy: the changed objects replace theirs, the gone ones leave, the records replace the last present's. false when
    /// malformed (what was applied is kept)
    bool apply_delta(const uint8_t* b, size_t size, guest_delta_head& head) {
        if (size < sizeof head) return false;
        std::memcpy(&head, b, sizeof head);
        if (head.first) ranges.clear(), largest = 0;
        ranges.erase(ranges.lower_bound(kRecordBase), ranges.end());
        present = head.present;
        size_t o = sizeof head;
        while (o + 16 <= size) {
            uint64_t a;
            uint32_t n;
            uint16_t tag, ok;
            std::memcpy(&a, b + o, 8), std::memcpy(&n, b + o + 8, 4), std::memcpy(&tag, b + o + 12, 2), std::memcpy(&ok, b + o + 14, 2);
            if (ok == kGuestGone) {
                for (auto [it, end] = ranges.equal_range(a); it != end; ++it)
                    if (it->second.tag == GuestTag(tag) && it->second.bytes.size() == n) {
                        ranges.erase(it);
                        break;
                    }
                o += 16;
                continue;
            }
            const size_t need = 16 + ((size_t(n) + 7) & ~size_t(7));
            if (o + need > size) return false;
            Range* r = a < kRecordBase ? exact(a, n, GuestTag(tag)) : nullptr;
            if (!r) r = &ranges.emplace(a, Range{})->second, r->tag = GuestTag(tag);
            r->ok = ok != 0, r->bytes.assign(b + o + 16, b + o + 16 + n);
            if (a < kRecordBase && n > largest) largest = n;
            o += need;
        }
        return o == size;
    }

    /// Parses the block (entries {u64 address, u32 size, u16 tag, u16 ok} then the bytes padded to 8); false when
    /// malformed (what was parsed is kept)
    bool parse(const uint8_t* b, size_t size) {
        size_t o = 0;
        while (o + 16 <= size) {
            uint64_t a;
            uint32_t n;
            uint16_t tag, ok;
            std::memcpy(&a, b + o, 8), std::memcpy(&n, b + o + 8, 4), std::memcpy(&tag, b + o + 12, 2), std::memcpy(&ok, b + o + 14, 2);
            const size_t need = 16 + ((size_t(n) + 7) & ~size_t(7));
            if (o + need > size) return false;
            Range r;
            r.tag = GuestTag(tag), r.ok = ok != 0, r.bytes.assign(b + o + 16, b + o + 16 + n);
            if (a < kRecordBase && n > largest) largest = n;
            ranges.emplace(a, std::move(r));
            o += need;
        }
        return o == size;
    }
};

/// The tags model_mirror.c takes at every present (fs_tag; EB_GUEST_DELTA): the registration objects (the model and
/// item graph, the shadow module and its settings, the shape, slot and material objects), kept by Mirror::frame_objects;
/// and what the cull reads every present (N5): the model and item class records, the view parameter chains, the image
/// base, region E2's defaults, the instanced drawer table, region E1's face set, the query pool's part (kQueryFrame) and
/// region G's skeletons and material records; and the queues' and render jobs' (N8): the queue build, the view pass
/// setups, the vfx emitter query, the keys' mask functions, the passes' observers, the record loop's defaults and
/// draw_shape's inputs
inline bool registration_tag(GuestTag t) {
    const uint16_t v = uint16_t(t);
    return (v >= 1 && v <= 24) || v == 31 || v == 32 || (v >= 49 && v <= 50) || (v >= 52 && v <= 59) || v == 61 || v == 73 || v == 74 ||
           v == 60 || v == 78 || v == 79 || v == 86 || v == 88 || (v >= 68 && v <= 72) || (v >= 75 && v <= 77) || v == 87;
}

/// A present's EB_GUEST_DELTA as applied: its head, and the copy's ranges and bytes after it
struct GuestDeltaStats {
    guest_delta_head head{};
    bool ok = false;
    size_t held = 0;
    uint64_t held_bytes = 0;
};

/// cull_grid_occluder's inputs for one view (engine block 0x22000 | view, model_mirror.c mirror_grid_depth_inputs, at
/// the compared present): hr/port/cull/occluder_build.h GridDepthBuffer's fields, the two arguments
/// frustum_from_projection reads, the current camera's frustum, O's state before the build, its level table and the
/// grid samples. Block 0x818 (O after the build) is the check value.
struct GridDepthInputs {
    uint64_t dbx = 0, occluder = 0;   // (guest)
    uint32_t view = 0;
    uint16_t state = 0;               // +0x10
    float near_z = 0, far_z = 0, aspect = 0, fovy = 0;   // +0x2ce0, +0x2ce4, +0x2ce8, +0x2d18
    float view_rows[3][4] = {};       // +0x2d20
    int32_t grid_width = 0, grid_height = 0;   // +0x37bc, +0x37c0
    uint8_t offset_arg[8] = {};       // DBX+0x2cf0
    uint8_t projection_arg[0x40] = {};   // DBX+0x2d80
    uint8_t camera_frustum[0x270] = {};  // DBX+0x2f50 (grid::Frustum, layout exact)
    uint8_t occluder_state[0x738] = {};  // O before the build (grid::GridOccluder, layout exact; its pointers guest)
    std::vector<uint8_t> levels;      // 6 bytes per level entry ([O+0x6c8])
    std::vector<uint8_t> samples;     // 8 bytes per grid sample ([DBX+0x2cd8], GW x GH)

    bool parse(const uint8_t* b, size_t size) {
        constexpr size_t kFixed = 32 + 76 + 8 + 0x40 + 0x270 + 0x738;
        if (size < kFixed) return false;
        uint32_t h[4];
        std::memcpy(&dbx, b, 8), std::memcpy(&occluder, b + 8, 8), std::memcpy(h, b + 16, 16);
        view = h[0];
        const uint8_t* p = b + 32;
        std::memcpy(&state, p, 2), p += 4;
        std::memcpy(&near_z, p, 4), std::memcpy(&far_z, p + 4, 4), std::memcpy(&aspect, p + 8, 4), p += 12;
        std::memcpy(&fovy, p, 4), p += 4;
        std::memcpy(view_rows, p, 48), p += 48;
        std::memcpy(&grid_width, p, 4), std::memcpy(&grid_height, p + 4, 4), p += 8;
        std::memcpy(offset_arg, p, 8), p += 8;
        std::memcpy(projection_arg, p, 0x40), p += 0x40;
        std::memcpy(camera_frustum, p, 0x270), p += 0x270;
        std::memcpy(occluder_state, p, 0x738), p += 0x738;
        const size_t nl = size_t(h[2]) * 6, ns = size_t(h[1]) * 8;
        if (size != kFixed + nl + ns) return false;
        levels.assign(p, p + nl), p += nl;
        samples.assign(p, p + ns);
        return true;
    }
};

/// O after cull_grid_occluder for one view (engine block EB_GRID_DEPTH_OUT 0x22f00 | view, model_mirror.c
/// mirror_grid_depth_out, read at the same call's return as the 0x22000 inputs): O's guest address and block 0x818's
/// layout (O's first 0x6e0 bytes, the depth cells, the pyramid cells, the levels); hr/cull_port.h's check value
struct GridDepthOut {
    uint64_t occluder = 0;
    std::vector<uint8_t> o_after;
};

}  // namespace hr
