// Foliage: the game's GPU vegetation pipeline run on the game's files. The placement files
// (Foliage/Placement/Scene/<folder>/<banc>.<scene>.<Kind>.flnt.zs) are uploaded unchanged; their 64-byte headers, the
// draw lists and the UboBindless pointer table hold their guest addresses (the window table maps them). Per frame the
// renderer resets the indirect heads, runs foliage_draw_list_unified (VFC_TYPE 0: no occlusion culling), then the mesh
// compute groups in the game's order, then draws each kind with its Foliage carrier's programs in the depth prepass, the
// cascades (the kinds that cast) and the colour pass.
//
// One generic chain, driven by tables in foliage.cpp that mirror the game's:
//   - the placement kinds: cull_scene_blocks_init's six foliage_placement_file_load (0x80388c00) calls (types 4..8 of
//     UboBindless's gUnitGridPlacements);
//   - the dispatch groups: vegetation_mesh_placement (0x808833e0), each a program bind, named ubo / ssbo / texture
//     bindings and a DispatchComputeIndirect on a list head (Foliage::Dispatch);
//   - the draws: the carriers' programs by gsys_assign_type (0 colour, 1 cascades, 2 prepass), each indirect on a head
//     (Foliage::Kind).
// Per-kind code only where the game's CPU code is per kind (the parameter blocks a kind's Res* records pack).
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "assets.h"
#include "gpu.h"
#include "model.h"
#include "pool.h"
#include "translate.h"

namespace hr {

struct FoliageOptions {
    bool moss = true;
    bool turf = true;           // (Turf: foliage_mesh_turf STEP 0 / STEP 1, then the turf4 / turf1 draws)
    bool undergrowth4 = true;   // (Undergrowth4: foliage_mesh_leaf STEP 0 / STEP 1 FOLIAGE_TYPE 0, then leaf / leaf_near / stalk / flower)
    bool stone = true;          // (Stone: task + mesh on the Stone draw list, like Moss; it casts (three cascades))
    bool forest = true;         // (Forest (type 9): task + mesh on the Forest draw list; no cascade, no zonly draw)
    bool units = true;          // (LowTree / Ornament (types 2 / 3): their unit blocks (cull_task_block_fill) into the draw list, the
                                //  impostor dispatches (cull_dispatch_lists 0x80583e70), the leaf groups of types 2 / 3, the three
                                //  impostor draws)
    /// STOPGAP(foliage-ctx), STOPGAP(foliage-blocks): the blocks not yet derived from files, from a capture of the same map (zoo/captured.h
    /// load_captured_foliage): UboCtx (0x700), the draw list's u2 (0x4880, UboShootLeafParam) and u3 (0x1800,
    /// UboShootBranchParam), the moss parameters (gsys_user2, 0x4800); for Undergrowth4 the SsboNodeTree pool (0x8bfc0),
    /// the leaf draws' 0xa280 / 0x4000 blocks and the flower draws' 0x6000 block. Empty: zeros (a kind that needs one is
    /// left out), UboCtx from the camera alone
    std::vector<uint8_t> ctx, shoot_leaf, shoot_branch, moss_params, node_pool, leaf_a280, leaf_4000, flower_6000;
    /// STOPGAP(forest-params): the forest draws' 0x5400 block (mgr+0x4f8, the forest drawer's name 0xb), captured
    std::vector<uint8_t> forest_params;
};

/// The per-frame inputs foliage_draw_list_unified and the draws read, and what the renderer binds
struct Foliage {
    static constexpr int kTypes = 10;          // (cSubgroupsPerType's kinds: 0/1 banc LowTree / Ornament, 2/3 their .flnt
                                               // files, 4 Undergrowth4, 5 Undergrowth8, 6 Moss, 7 Turf, 8 Stone, 9 Forest)
    static constexpr uint32_t kListBytes = 0xa040;   // (a draw list: the 0x40-byte indirect head, then entries)
    static constexpr uint32_t kHeaderBytes = 0x40;
    static constexpr uint32_t kMaxTasks = 2048;   // (a task step's most workgroups: a list's most entries)

    /// A source a dispatch or a draw binds by name (the game binds by name: f_80583170 / cull_header_bind_named /
    /// cull_list_bind_named / f_802a67c0 in vegetation_mesh_placement)
    enum class Src : uint8_t {
        None,
        // (uniform blocks)
        Ctx, Env, TurfParam, MossParam, StoneParam, ForestParam, ShootLeaf, ShootBranch, LeafA280, Leaf4000, Flower6000,
        // (storage: a placement type's header / draw list (Bind::type), a named buffer in `fixed` (Bind::buf), zeros, the probe table,
        // a unit type's behaviour buffer (the draw list's s1 / s2: type 3 Ornament, 2 LowTree), the draw list's gather (s3))
        Header, List, Buf, User3, User5, Behaviour, Gather,
        // (the unified draw list's UboBindless and SsboGrassCut; AglOcclusionDepthData (the handed-over occlusion block,
        // SceneInputs::FoliageStateInputs occlusion_bytes))
        Bindless, GrassCut, Occlusion,
        // (textures)
        FluidVelocity, HeightMap, Projection0, Projection1,
    };
    struct Bind {
        uint32_t slot = 0;   // (a compute binding's slot (the program's reflection); for a draw unused)
        std::string name;    // (the program's name for it)
        Src src = Src::None;
        int type = -1;       // (Src::Header / List: the placement type)
        int buf = -1;        // (Src::Buf: Foliage::bufs index)
        uint32_t off = 0;    // (an indirect binding: the record's byte offset in its list / buffer)
    };
    /// A buffer of the chain in `fixed` (the game's list objects of vegetation_mesh_placement, [sp+0x58]+off), sized as the
    /// game's (the Kokiri drawlog) which the programs' clamps keep to; `head`: its 0x40-byte indirect head is reset to
    /// {0, 1, 1, 0} records each frame)
    struct Buf {
        std::string name;
        uint32_t off = 0, bytes = 0;
        bool head = true;
        uint32_t set_word = 0, set_value = 0;   // (a list's set member: reset to the list's value each frame (0: none))
        uint32_t records = 3;        // (`head`: the {0, 1, 1, 0} records the reset writes (the impostor lists: 4))
        std::vector<uint8_t> init;   // (load-time contents (the node pool, the impostor transition states), else zeros)
    };
    std::vector<Buf> bufs;

    /// One dispatch group of vegetation_mesh_placement: the program (by name, its option values, the code key checked),
    /// its named bindings, the indirect head it runs on
    struct Dispatch {
        std::string what;   // ("foliage_mesh_turf STEP 0")
        std::string program;            // (the sharcb program; with `type` and `step` / `shadow` its place in the port's plan)
        uint32_t step = 0, shadow = 0;  // (the options STEP / IS_DEPTH_SHADOW of hr's own variation)
        int type = -1;
        uint32_t variation = 0;         // (hr's own variation of `prog`)
        ComputeProgram prog;
        std::vector<Bind> ubo, ssbo, tex;
        Bind indirect;      // (Src::List of a type, or Src::Buf)
    };
    std::vector<std::unique_ptr<Dispatch>> dispatches;   // (in the game's order: one compute list, kind 5, lr 0x80665580)

    struct Kind {
        std::string name;   // ("Moss")
        int type = -1;
        GpuModel carrier;   // (Model/Foliage.Foliage<Kind>.bfres: material block, samplers, programs (GpuModel::mesh_programs))
        const Draw* material = nullptr;   // (program 0: the colour pass)
        const Draw* prepass = nullptr;    // (program 2: the depth prepass)
        const Draw* shadow = nullptr;     // (program 1: the cascades; null: the kind does not cast)
        std::vector<Bind> blocks;         // (the draws' blocks by name (gsys_user0 UboCtx, ...))
        std::vector<Bind> storage;        // (the draws' storage by name)
        // (a task kind (Moss, Stone): the task step's 64-byte header (emit_spirv.h TASK_HEADER_*) and pool in `fixed`, from
        // the type's draw list, one per pass the kind draws in: [0] the prepass and colour pass (UboCtx copy 0), [1 + c]
        // cascade c (copy c + 1: the task stage reads the copy's +0x5c and skips the main view's frustum test when it is
        // non-zero). A mesh-only kind: its draws are indirect on `indirect` (a named buffer's head record)
        bool task = false;
        uint32_t task_header[4] = {}, task_pool[4] = {}, task_pool_bytes = 0;
        int indirect_buf = -1;
        uint32_t indirect_off = 0;   // (the prepass's and colour pass's record: its offset in that buffer)
        int cascade_off[3] = {-1, -1, -1};   // (per sun cascade its record's offset; -1: no draw in that cascade)
        int cascade_buf = -1;        // (the cascades' own instance list (the impostors: culling object a + 0x210): their records'
                                     //  buffer and, in place of the main list, their storage; -1: the main one)
    };
    std::vector<std::unique_ptr<Kind>> kinds;

    /// A placement kind's file (types 4..9): uploaded as is; a unit kind's (types 2, 3) block built from its file
    struct File {
        Buffer buf;   // (padded to 64 KB granules with zeros)
        uint64_t guest = 0;
        uint32_t bytes = 0, cells = 0, records = 0;
    };
    File files[kTypes];

    /// One host-visible buffer (readback: the heads are read after the frame) holding, by offset: per type its header
    /// and draw list, the zeroed interaction buffers, the draws' zeroed storage, the task headers and pools, `bufs`
    Buffer fixed;
    uint64_t fixed_guest = 0;
    uint32_t header_at[kTypes] = {}, list_at[kTypes] = {};
    uint32_t behaviour_ornament = 0, behaviour_lowtree = 0, gather = 0, grass_cut = 0;   // (foliage_draw_list's ssbo 0..3)
    uint32_t user3 = 0, user5 = 0;   // (STOPGAP(moss-user3): zeros for the moss and forest mesh stages' gsys_user3 (0x1840) and gsys_user5 (0x40, a pointer table))
    static constexpr uint32_t kBehaviourOrnament = 0x480, kBehaviourLowTree = 0x200, kGather = 0x1d840, kGrassCut = 0x1040;
    static constexpr uint32_t kUser3 = 0x1840, kUser5 = 0x40;

    /// The UboCtx copies (C, vegetation_ctx_update 0x80587c80): the ubo object holds [obj+0x480] copies (0x88 bytes each at
    /// [obj+0x488]); the function fills each the same and stores the copy's index at this word (0x80589d48: str of
    /// [sp+0x14c], the loop index, at the member offset [[copy+0x10]]+0x28). The foliage draws bind copy cascade + 1 in a
    /// cascade (the drawers' f_801a4dd0 name 9 calls; Kokiri blockdump: 0x147820000 / 0x147820e00 / 0x147830000 differ
    /// from the main 0x147810a00 only at this word, 1 / 2 / 3), copy 0 elsewhere
    static constexpr uint32_t kCtxCopyWord = 0x5c;
    std::vector<uint8_t> bindless;     // (UboBindless, 0x180: guest addresses)
    std::vector<uint8_t> ctx_base;     // (UboCtx, 0x700: captured (STOPGAP(foliage-ctx), the untraced words only) or zeros; uboctx() builds the rest per frame)
    bool ctx_captured = false;
    /// The frame's inputs game logic hands over (the in-game mirror: cull_frame_begin 0x805879e0's reads): the wind
    /// object's 8 words (+0x70..+0x8c) and the step rate (+0x68). Unset: the ctx_base words
    struct Given {
        bool have = false;
        float wind[8] = {};
        float step = 0;
        std::vector<uint8_t> ctx;   // (UboCtx copy 0 as the game built it (STOPGAP(foliage-ctx), engine-computed); empty: hr builds it)
    } given;
    /// The scene's ResFoliageScene (P = [[arg0+0x2a90]+0x150] in vegetation_ctx_update): the fields UboCtx
    /// reads, with the constructor's defaults (f_80e53c90 0x80e53ce0..0x80e53d20) where the file has none
    struct SceneParam {
        float frost = 0, grid = 4, imp = 0.5f, imp_noshdw = 0.1f, margin = 0, margin_ex = 0, turf_density = 50, turf_far_pow = 1;
        int32_t turf_min_blades = 1;
        float turf_roughness = 0.8f;
        std::string file;   // (the romfs file read; empty: none, the defaults)
    } scene_param;
    /// ZOO-ONLY (the user's decision of 2026-11-25: exact checks): a list a draw reads whose
    /// order the appends' atomics decide, sorted between the appends and the draws (renderer.cpp foliage_sort, the program
    /// shaders/list_sort.comp) by a key that does not depend on the append order. The game has no such pass; the order it
    /// leaves is one of the orders the appends can give. Offsets are bytes in `fixed`; counts are read on the GPU and never
    /// written. The layouts are the drawing mesh stages' reads (foliage.cpp sort_specs)
    struct Sort {
        std::string what;
        enum class Key : uint8_t {
            Value,     // (u32 entries by value: a draw list's cells, a task map's task << 8 | index)
            Index,     // (u32 indices by the record each indexes, word by word)
            Records,   // (the records themselves, by their words: sorted through a permutation, moved, the indices into them remapped)
        } key = Key::Value;
        uint32_t list = 0;                 // (the list object's offset)
        uint32_t count_word = 0;           // (the count, a word of the list (of the task header for a map))
        int32_t limit_word = -1;           // (a second count word the readers clamp to)
        uint32_t arr = 0, cap = 0;         // (Value / Index: the entries' offset in the list and their capacity)
        uint32_t recs = 0, stride = 0, rcap = 0;   // (Index / Records: the records' offset in the list, words, capacity)
        int32_t self_word = -1;            // (Records: a word that holds an index into the same records, left out of the key, remapped)
        std::vector<int> remap;            // (Records: the Index sorts (indices into `sorts`) of arrays into these records, remapped first)
        bool task_map = false;             // (Value: `list` is a task header; the map's address is its words 4-5)
    };
    std::vector<Sort> sorts;           // (before the task steps: the lists; then the task maps, task_map set)
    Buffer sort_scratch;               // (device-local: the moved records, the permutation, its inverse)
    uint32_t scratch_perm = 0, scratch_inv = 0;   // (offsets in sort_scratch; the records from 0)

    uint32_t subgroups_end[kTypes + 1] = {};   // (cSubgroupsPerType: per type the cumulative end (the last is the total), then the total again)
    uint32_t groups = 0;               // (the dispatch's workgroups: 4 subgroups of 32 a group)
    ComputeProgram draw_list;          // (foliage_draw_list_unified variation 0)

    /// The uniform blocks by source (load time; Ctx and Env are the frame's)
    std::vector<uint8_t> turf_params;   // (cTurfParam[64], 0x50 bytes a ResTurfList entry: u2 of turf STEP 1, gsys_user2 of the turf draws)
    std::vector<uint8_t> stone_params;   // (cStoneParam (0x1000, gsys_user2 of the stone draws): from ResStoneList (stone_params_build))
    std::vector<uint8_t> moss_params, shoot_leaf, shoot_branch, leaf_a280, leaf_4000, flower_6000;   // (STOPGAP(foliage-blocks), captured)
    std::vector<uint8_t> forest_params;   // (STOPGAP(forest-params), captured: the forest draws' 0x5400 block)
    const std::vector<uint8_t>* block(Src s) const;

    Image height_image;                 // (cHeightMap: the store texture GameBancParam HeightMapParam.FtxbName names)
    int height_id = -1;
    float height_map[8] = {};           // (env 0x390 / 0x3a0, cHeightMapParam0 / 1: f_8048ea60)
    bool height_map_on = false;

    /// The frame's UboCtx (vegetation_ctx_update 0x80587c80) from the traced sources: the camera block (c3:
    /// gsys_context) view_proj rows, the eye, the ResFoliageScene words, the step-rate powers, the shadow margin scale,
    /// the ones, the subgroups; the untraced words from ctx_base; without a capture the main frustum's planes
    void uboctx(const std::vector<uint8_t>& c3, const float eye[3], std::vector<uint8_t>& out) const;

    bool load(Device& dev, Pool& pool, ProgramCache& programs, Assets& assets, const std::string& banc_main, const FoliageOptions& o,
              std::vector<std::string>& notes, std::string& error);
    void unload();
    ~Foliage() { unload(); }
    bool empty() const { return kinds.empty(); }

    /// After a frame: the heads of the draw lists and the named buffers (records {x, 1, 1, count} at +0x00, +0x10, +0x20
    /// and words at +0x30..) as the GPU left them
    void heads(std::vector<std::pair<std::string, std::vector<uint32_t>>>& out) const;

    /// A FoliageShader.sharcb program variation by index (loaded once, kept until unload; the port's plan picks it,
    /// foliage_port.h). null: error says why
    const ComputeProgram* variation(const std::string& program, uint32_t v, std::string& error);
    /// A uniform or storage block's slot in a variation by name (Sharcb::block_slot)
    bool block_slot(const std::string& program, uint32_t v, const std::string& name, uint32_t& slot) const;
    const Sharcb* sharcb() const { return sharcb_; }
    std::string plan_said;   // (the last plan summary logged: a plan is logged when it changes)

private:
    Device* dev_ = nullptr;
    Pool* pool_ = nullptr;
    const Sharcb* sharcb_ = nullptr;
    std::vector<std::pair<std::pair<std::string, uint32_t>, std::unique_ptr<ComputeProgram>>> variations_;
};

/// The volume fog's height map words (SceneContext +0x1d0 / +0x1e0, scene_env_procedural_update 0x80495d68 /
/// 0x80495d74): GameBancParam HeightMapParam for the
/// height map's layer (layer: the run's; 0 without MultiLayeredMapHeight); zeros (true, why says) without a height map
bool volume_fog_height_map(const Romfs& romfs, const std::string& banc, int layer, float out[8], std::string& why);

/// The scene height map's texture name: GameBancParam HeightMapParam FtxbName (f_8048f3f0), which
/// scene_height_map_load 0x80843bd0 requests by name, and view_system_slots_env_write 0x803503c0 binds as system
/// slot 26 (gsys_user2) at 0x8035054c. Empty (true, why says) without one
bool height_map_name(const Romfs& romfs, const std::string& banc, std::string& ftxb, std::string& why);

}  // namespace hr
