Verified by line against the listings on 2026-11-27 (the per-file first lines give the deviations fixed: draw_list 0,
cull_dispatch 0, mesh_placement_variation 2, task_block_fill 1, unit_placement_file 1, types 0).

# hr/port/foliage

The foliage culling's GPU work as the engine decides it: which compute program variation each dispatch binds, every
binding with its address, the group counts and the gates. Also the placement file load and the unit block fill.

| File | Engine function | Range |
|---|---|---|
| draw_list.cpp | vegetation_draw_list_dispatch (foliage_draw_list, per kind) | 0x82c222a0..0x82c22814 |
| draw_list.cpp | vegetation_grid_draw_list_dispatch (foliage_draw_list, grid records) | 0x82c22820..0x82c22ae0 |
| cull_dispatch.cpp | cull_grass_cut_dispatch (foliage_draw_list_unified) | 0x80582be0..0x80583164 |
| cull_dispatch.cpp | cull_dispatch_lists (foliage_mesh_impostor) | 0x80583e70..0x805848c8 |
| mesh_placement_variation.cpp | vegetation_mesh_placement: gates and variations only (foliage_mesh_turf / _leaf) | 0x808833e0..0x80883c28, B142..B148, B165..B167 |
| unit_placement_file.cpp | foliage_unit_placement_file_load | 0x80c63b80..0x80c63e6c |
| task_block_fill.cpp | cull_task_block_fill, f_80cb30c0 | 0x80cb2a40..0x80cb3144 |
| ctx_update.cpp (unverified) | vegetation_ctx_update (the UboCtx copies, UboBindless), f_82c24cc0, f_82c24d30, f_82c1f8c0 | 0x80587c80..0x8058c690 (whole) |
| tex_params.cpp (unverified) | vegetation_tex_param_block_pack, vegetation_tex_record_pack, f_80caf250 (flower) | 0x80cb3c40.., 0x80cae3f0.., 0x80caf250..0x80cb0220 (whole) |
| shoot_params.cpp (unverified) | vegetation_shoot_param_register, vegetation_undergrowth_leaf_params | 0x80cb5d30.., 0x80cb56e0.. (whole) |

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
| Gather query queue | C+0x2ad0 (pop), C+0x2af8 (done) | G | draw-list dispatches |
| AglOcclusionDepthData | DBX + [DBX+0x1d3]·0x90 + 0x2d70, DBX = [[[[g_84eb50a8]+0x58]]+0x1b70]+0x10 | G (the CPU occluder output, see below) | every VFC / VFOC bind |
| Projection-shadow textures | [Z0+0x19c0] + 0x1c0, + (([Z0+0x19b8] > 1) ? 0x5d8 : 0); Z0 = [[g_84eb50a8]+0x58] | G | draw-list dispatches |
| Impostor texture 0 | X = [[[g_84c9e740]+0x1e8]+0xb68]: X+0x30 bit 0 ? [X+0x80] + 0xe70 : [[g_84ca2d50]+0x18] | G | cull_dispatch_lists |
| Impostor texture 1, Env | [pipeline+0xf0], [pipeline+0x598] (and its +0xc0 written-this-frame word) | G | cull_dispatch_lists |
| Placement files | "Foliage/Placement/<folder>/<banc>.<LowTree / Ornament>.flnt" | F | task_block_fill |
| Parameter ids by name | vegetation_shootbranch_id_lookup (mgr+0x820), vegetation_shootleaf_id_lookup (mgr+0x880) | E (pure functions of the loaded ResShoot* sets) | task_block_fill |
| Element stride table | 0x83f49260 (0x50 bytes) | C | task_block_fill |
| Grid FOLIAGE_TYPE table | g_83f0ffc0 = {2, 2, 3, 4, 5, 6} | C | grid dispatch |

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

## Where hr/foliage.cpp differs

- Draw list: hr runs foliage_draw_list_unified variation 0 (key 0x53caac5f38279735). With the default flags the
  engine's index is VFC_TYPE·s0 + GRASS_CUT·s1 + PROJ·s2 + GATHER·s3, so the capture gives 8 (VFC 1), with the
  occlusion depth bound.
- Meshes and impostors: hr uses ENABLE_VFOC 0 and VFC_TYPE 0 throughout (hr/foliage.cpp dispatch_specs). The engine
  takes these options from C+0x138, 1 by default, and binds AglOcclusionDepthData with the labels above. This gives
  the game's leaf variations 4, 12, 28 and 52 and the LowTree impostor 44511d69.
- Unit block (hr unit_block_build):
  - hr rejects version < 2. The engine fills such a file with m1 = 0, data at +0x10, and no m7 / m8 / m9.
  - hr always writes m1 = 1.
  - hr computes the member layout itself. The engine takes it from cull_task_block_create's member table.
  - hr matches kind names by work-relative path against its set. The engine looks up name+1 in the manager's id
    maps.
- hr does not port the gather query or the grass-cut / grid counts of the unified dispatch.
