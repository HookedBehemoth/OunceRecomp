Verified by line against the listings on 2026-11-27 (the per-file first lines give the deviations fixed: draw_list 0,
cull_dispatch 0, mesh_placement_variation 2, task_block_fill 1, unit_placement_file 1, types 0, task_block_create 1,
param_id_lookup 2, bind_named 1).

# hr/port/foliage

The foliage culling's GPU work as the engine decides it: which compute program variation each dispatch binds, every
binding with its address, the group counts and the gates. Also the placement file load and the unit block fill.

| File | Engine function | Range |
|---|---|---|
| (retired 2026-12-02) draw_list.cpp | vegetation_draw_list_dispatch (foliage_draw_list, per kind): libs gsys::FoliageCullContext::DispatchDrawLists | 0x82c222a0..0x82c22814 |
| (retired 2026-12-02) draw_list.cpp | vegetation_grid_draw_list_dispatch (foliage_draw_list, grid records): libs DispatchGridDrawLists | 0x82c22820..0x82c22ae0 |
| (retired 2026-12-02) cull_dispatch.cpp | cull_grass_cut_dispatch (foliage_draw_list_unified): libs gsys::FoliageCullContext::DispatchUnifiedDrawList | 0x80582be0..0x80583164 |
| (retired 2026-12-02) cull_dispatch.cpp | cull_dispatch_lists (foliage_mesh_impostor): libs gsys::FoliageCullContext::DispatchImpostorMeshes | 0x80583e70..0x805848c8 |
| (retired 2026-12-02) mesh_placement_variation.cpp, mesh_placement.cpp | vegetation_mesh_placement (foliage_mesh_turf / _leaf): libs gsys::FoliageCullContext::DispatchMeshPlacement | 0x808833e0..0x80884a04 |
| (retired 2026-12-02) unit_placement_file.cpp | foliage_unit_placement_file_load: libs gsys::LoadFoliageUnitPlacementFile | 0x80c63b80..0x80c63e6c |
| (retired 2026-12-02, libs gsys_Foliage.cpp) task_block_fill.cpp | cull_task_block_fill, f_80cb30c0 | 0x80cb2a40..0x80cb3144 |
| ctx_update.cpp | vegetation_ctx_update (the UboCtx copies, UboBindless), f_82c24cc0, f_82c24d30, f_82c1f8c0 | 0x80587c80..0x8058c690 (whole) |
| (retired 2026-12-02, libs gsys_FoliageParam.cpp) tex_params.cpp | vegetation_tex_param_block_pack, vegetation_tex_record_pack, f_80caf250 (flower) | 0x80cb3c40.., 0x80cae3f0.., 0x80caf250..0x80cb0220 (whole) |
| (retired 2026-12-02, libs gsys_FoliageParam.cpp) shoot_params.cpp | vegetation_shoot_param_register, vegetation_undergrowth_leaf_params | 0x80cb5d30.., 0x80cb56e0.. (whole) |
| (retired 2026-12-02, libs gsys_Foliage.cpp) param_id_lookup.cpp | vegetation_shootbranch_id_lookup, vegetation_shootleaf_id_lookup, f_80cb2320 (the stem), murmur3_32, the id maps' insert / value steps (vegetation_res_lists_load) | 0x80cb2560.., 0x80cb20c0.., 0x80cb2320.., 0x801939e0.. |
| (retired 2026-12-02: libs gsys_FoliageTaskBlock.cpp, test foliage_task_block) task_block_create.cpp | cull_task_block_create, f_803616d0, ubo_object_init's table head | 0x80c5da90..0x80c5e620 (whole), 0x803616d0..0x803619f0 |
| (retired 2026-12-02: libs gsys_FoliageBind.cpp and agl_ShaderProgram.cpp, test foliage_bind) bind_named.cpp | cull_ubo_bind_named, cull_header_bind_named, cull_list_bind_named: the binds; the name lookup a hook | 0x80583170.., 0x805848d0.., 0x80585c40.. |
| (retired 2026-12-02: libs gsys::FoliageGatherDrawer) gather_draw.cpp | foliage_gather_gate, mesh_drawer_gather_a | 0x82c03980.., 0x82c039c0.. |
| (retired 2026-12-02, libs gsys_FoliageParam.cpp) shootbranch_params.cpp | vegetation_shootbranch_params (UboShootBranchParam mgr+0xa8, the SsboVegeBehaviour_LowTree word) | 0x80cabe50..0x80cad9c8 (whole) |
| (retired 2026-12-02: libs gsys::FoliageGatherList::SwapBuffer / ClearCounters) gather_list_reset.cpp | actor_records_read_a's flip and count reset of a gather list: the CPU writer of the moss / forest mesh stages' gsys_user3 (b+0x1b0, the list b+0x1a8) | 0x82c1d794..0x82c1d7c0, 0x82c1dc7c..0x82c1dedc |

## The caller's choice (cull_pass_calls_a 0x80290f20, not ported)

C+0x138 bit 8 is set by default (0x17c, cull_ctx_init 0x80ded650). With it set, the pass runs
cull_grass_cut_dispatch(C, cmd, _, (C+0x138 & 0x2000) == 0), the unified program. With it clear, the pass runs
vegetation_draw_list_dispatch, then vegetation_grid_draw_list_dispatch unless bit 13 is set. After either path it
runs cull_dispatch_lists(C, cmd, pipeline, 0). cull_pass_calls_c runs cull_dispatch_lists(..., 1).
cull_pass_vegetation 0x808832f0 runs, per item, the grid dispatch when bit 13 is set, then vegetation_mesh_placement.

With the default flags, VFC_TYPE (draw lists), ENABLE_VFOC (leaf: 0x1814 → 0x14; turf: 0x1844 → 0x44) and the
LowTree impostor VFC_TYPE (bits 0x24) are all 1. SPECIAL is 0 (C+0x2aa0 holds NaN 0x7fc00000; no other writer found).
The game capture's unified variation 8 is VFC_TYPE 1.

## Hand-over list

Kinds: **G** game-logic state (from the capture), **C** config / constant, **F** file, **E** engine pure-function
output.

| Input | Address / offset | Kind | Read by |
|---|---|---|---|
| Foliage system F | [[g_84c9f2c8]] = [g_84e42540] | G | all |
| F flags: bit 0 off | F+0x141 | G | all dispatches |
| F program table | [F+0xf8]: +0x10 count, +0x18 programs (FoliageShader.sharcb order) | E (the program objects; their variation sets: F) | all dispatches |
| F no-table bit | F+0x30 bit 0 | G | the two per-kind / grid dispatches |
| F feature flags (SystemFlag) | F+0x2b0 (bits 2..13) | G / C | all |
| Vegetation manager | [F+0x120]: +0x18, +0xa8, +0x130, +0x470, +0x580, +0x610, +0x820, +0x880 | G (addresses only, bound) | all |
| Culling context C flags | C+0x138 (default 0x17c) | C | all |
| UboCtx | [[C+0x2a0]+0x488] | G | all |
| Projection-shadow update byte | [C+0x2a0]+0x3e9 | G | draw-list dispatches |
| UboBindless | C+0x2a8 | G (address) | unified |
| Scene culling object scn | [C+0x338]: state +8 (ldapr bit 1), grass-cut off +0x10, GrassCut +0x58, Gather +0x88 | G | all |
| Unit records | scn+0x598 + set·0x90 + kind·0x48: +8 bit 0, +0xc kind, +0x10 enabled, +0x1c index, +0x20 count, +0x28 / +0x30 header ring, +0x38 / +0x40 list ring | G | all |
| Draw lists | scn+0x6d0 + kind·0x40: +0x10 index, +0x18 count, +0x20 ring of 0x90 blocks (vtable, +0x30, +0x40, +0x48, +0x4a, +0x80, +0x88) | G | cull_dispatch_lists, mesh placement |
| Grid records | scn+0x878 + u·0x130: +8 loaded, +0x14 cell count, +0x38 header block, +0x108 draw list | G (filled by foliage_placement_file_load / foliage_grid_block_fill 0x80c63e70 from F files) | grid, unified, mesh placement |
| Impostor TransState lists | scn+0x788 + 0x28 / 0x50 / 0xa0 / 0xc8, + shadow·0x78 | G (addresses) | cull_dispatch_lists |
| Object a | [C+0x340]: +0x148 Stalk, +0x1f0 + shadow·0x210 (+0xb8, +0x168), +0x1f0 + 8 / +0x218 | G (addresses) | cull_dispatch_lists |
| Stage foliage parameters | [[C+0x2a90]+0x150]: +0x10, +0x18, +0x20, +0x87 DisableVfocImpostor, +0xaa own bit; parent cast with g_84ca3288 | G (from the stage's .bgyml params: F) | cull_dispatch_lists |
| SPECIAL source | C+0x2aa0 | G (NaN by default) | cull_dispatch_lists, mesh placement |
| Gather query queue | C+0x2ad0 (pop), C+0x2af8 (done); see "The gather queries" | G | draw-list dispatches |
| AglOcclusionDepthData | DBX + [DBX+0x1d3]·0x90 + 0x2d70, DBX = [[[[g_84eb50a8]+0x58]]+0x1b70]+0x10 | G (the CPU occluder output, see below) | every VFC / VFOC bind |
| Projection-shadow textures | [Z0+0x19c0] + 0x1c0, + (([Z0+0x19b8] > 1) ? 0x5d8 : 0); Z0 = [[g_84eb50a8]+0x58] (the ModelScene: +0x19b8 / +0x19c0 are its shadow module's (+0xae0) +0xed8 count / +0xee0 items, 0x5d8 each; the count is the module's parameter "projection_shadow_num" ([mod+8]+0x1f38, ctor default 1, 0x80729280), stored by shadow_module_init 0x809ccdf4 when >= 1; below 1 the module's own value stays) | C (the count: per scene config) | draw-list dispatches |
| Impostor texture 0 | X = [[[g_84c9e740]+0x1e8]+0xb68]: X+0x30 bit 0 ? [X+0x80] + 0xe70 : [[g_84ca2d50]+0x18] | G | cull_dispatch_lists |
| Impostor texture 1, Env | [pipeline+0xf0], [pipeline+0x598] (and its +0xc0 written-this-frame word) | G | cull_dispatch_lists |
| Placement files | "Foliage/Placement/<folder>/<banc>.<LowTree / Ornament>.flnt" | F | task_block_fill |
| Parameter ids by name | vegetation_shootbranch_id_lookup (mgr+0x820), vegetation_shootleaf_id_lookup (mgr+0x880) | E (pure functions of the loaded ResShoot* sets) | task_block_fill |
| Element stride table | 0x83f49260 (0x50 bytes) | C | task_block_fill |
| Grid FOLIAGE_TYPE table | g_83f0ffc0 = {2, 2, 3, 4, 5, 6} | C | grid dispatch |
| Grid draw-list rings | scn+0x878 + u·0x130 + 0x108: +0x10 index, +0x18 count, +0x20 0x90 blocks (u 0, 1, 3) | G | mesh placement (flush, indirect arguments) |
| Mesh placement lists of object a | [C+0x340]: +8 Flower, +0x38 Leaf, +0x70 + g·0x28 MeshTemp (g 0, 1, 3; ring +0x10 / +0x18 / +0x20 read), +0x110 Blade, +0x148 Stalk, +0x188 / +0x1c0 MeshPlacement1 / 4, +0x610 turf MeshTemp (ring read) | G (addresses; the MeshTemp rings' blocks for the dispatch) | mesh placement |
| Scene lists | scn+0x88 Gather, +0x1b0 the grid groups' Gather, +0x738 / +0x760 LieState (Ornament / LowTree) | G (addresses) | mesh placement |
| Turf parameters | mgr+0x470 (bound as UboShootLeafParam) | G (address) | mesh placement |

### AglOcclusionDepthData

The record is the uniform object at DBX' + 0x2bb0, where DBX' = DBX + slot·0x90 and the DBX array stride is 0x53d8.
Its writer is depth_grid_camera_write 0x80365b70 (DBX, pipe+0xd40), called from job_calc_runner at 0x8009a0fc. That
function memcpys 0x2420 bytes from pipe+0xd40 into the block's current copy at member 0 + 0x1550 (0x80365be0), then
flushes. The block is 0x3970 bytes.

The data is filled each frame at 0x80099e58..0x8009a0ec from the CPU occluder O = pipe+0x608, which
cull_grid_occluder builds from the DBX readback:

- When (w[O] & 0x21) == 1:
  - +0 is W = w[O+0x5c0] and +4 is H = w[O+0x5c4].
  - +8 is 1/W and +0xc is 1/H.
  - +0x20 + 4·(y·W + x) is the cell's f0 (8-byte cells at [O+0x668]) when (cell byte +7 & 3) == 0, else the far
    value f[O+0x44c].
- Otherwise the header is (1, 1), (1.0, 1.0) and +0x20 is f[O+0x44c].

ubo_view_camera_write copies the same bytes ([view+0x2e0] = pipe+0xd40) into c3+0xc10. So block+0x1550+k corresponds
to c3+0xc10+k, and the two depth sources are one hand-over item: the CPU occluder output.

Open (U): GPU grid programs may overwrite +0x20..+0x920 of the slot data.

### SsboVegeBehaviour

| Buffer | Writer |
|---|---|
| LowTree, mgr+0x610 | vegetation_shootbranch_params 0x80cabe50 (from vegetation_shoot_param_pack), 0x80cad558..0x80cad584 |
| Ornament, mgr+0x580 | vegetation_undergrowth_leaf_params 0x80cb56e0, 0x80cb5900..0x80cb592c |

Per parameter id, each writes one word of member 0 at the member's stride (str w, [data + m0.offset + id * stride * 4]),
bit 0 | bit 1 << 1 (C: orr ..., lsl #1 at 0x80cad564 / 0x80cb5908). Each byte comes from the first node in the
ResShoot* parameter's parent walk that owns it (C). The bits:

| Buffer | Bit 0 | Bit 1 |
|---|---|---|
| ShootBranch (LowTree) | byte +0xaf, owned via +0xb7 bit 0 (C, 0x80cad408..0x80cad4a4) | byte +0xac, owned via +0xb8 bit 0 (C, 0x80cad4b4..0x80cad558) |
| ShootLeaf (Ornament) | byte +0x10c, owned via +0x126 bit 0 (C, 0x80cb58d0..0x80cb58e4) | byte +0x10a, owned via +0x132 bit 0 (C, 0x80cb58ec..0x80cb5900) |

The fields' names, EnableGrassCut (bit 0) and DisableDepthShadow (bit 1), are inferred (I) from the registrations at
0x82c10fc4..0x82c11058 and 0x82c14794 / 0x82c14c18.

## The gather queries

The queue C+0x2ad0 holds gather-query objects, not list entries. A query (state +8: 0 idle, 1 queued, 2 read back;
+0x10 a list record: current +0x20, count +0x28, 0x90 blocks +0x30; +0x38 the count read back) is submitted by
cull_gather_query_submit 0x82c1ef30 (state 0 to 1) through cull_gather_query_post 0x82c213e0: C is the first context
of [g_84c9f2c8]'s +0xb8 list ([+0xc0] - [+0xcc]), and cull_gather_query_enqueue 0x82c22af0 pushes onto C+0x2ad0 (the
generic push is the one labelled cull_gather_done_push). The only submitter is f_8324a1b0 (the query at its object's
+0x2f2c8; no direct callers, a vfunc: which game object is U). vegetation_draw_list_dispatch and
cull_grass_cut_dispatch pop one, bind its +0x10 list as "SsboGatherQuery" (cull_list_bind_named), dispatch, and push
it onto C+0x2af8; cull_frame_begin pops one from C+0x2af8 and cull_gather_query_readback 0x82c1efd0 stores
min(member 0 of the list's current block, 0x400) into +0x38 (state 1 to 2). f_82c1f020 resets the block (0, 0x400)
for the next submit.

## Where hr/foliage.cpp differs

- Draw list: without the dispatch state (FoliageStateInputs::dispatch_given) hr runs foliage_draw_list_unified
  variation 0 (key 0x53caac5f38279735) and its own tables. With it, hr runs the port's plan (hr/renderer.cpp); at
  HF child present 1500 that is variation 10 with 292 groups, the same group count as hr's (compare.md, "foliage
  dispatch state handed over").
- Meshes and impostors without the dispatch state: hr uses ENABLE_VFOC 0 and VFC_TYPE 0 (hr/foliage.cpp
  dispatch_specs). The engine takes these options from C+0x138, 1 by default, and binds AglOcclusionDepthData; this
  gives the game's leaf variations 4, 12, 28 and 52 and the LowTree impostor 44511d69.
- Unit block (hr unit_block_build) runs the ported cull_task_block_fill with task_block_layout's member table. Its id
  maps are built from hr's set: one map for both the ShootBranch and the ShootLeaf lookups, keyed by the murmur3 of
  each path's stem with the value its index in the set. The engine's maps (vegetation_res_lists_load) hold the
  ResShoot* sets' running ids, or -1.
- hr's binds are by the program's reflection, not the named-bind lookup (bind_named.cpp's hook). The header / list
  binds' inline lookups search each stage table's second list ([t+0x24], count [t+0x20]), cull_ubo_bind_named's
  f_80655ea0 the first ([t+0x18], count [t+0x14]) (bind_named.h).
- hr does not read back the gather queries (above) and does not port the grass-cut / grid counts of the unified
  dispatch.
