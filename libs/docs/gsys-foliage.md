# gsys: foliage

Grass, flowers, leaves, stones and moss. The GPU does most of it: compute programs read files of positions, choose what
is visible, and write lists that mesh shaders draw. CPU code fills blocks and starts the dispatches. The game module
that owns it is in [foliage and terrain at the seam](../../docs/graphics/seam/foliage-and-terrain.md); hr's own
stand-ins are in [foliage](../../docs/graphics/foliage.md).

Marks are explained in the [index](README.md#marks-and-addresses).

## Types and entry points

[gsys_Foliage.h](../include/gsys/gsys_Foliage.h):

- `FoliageSystem`: the manager (the game calls it F). `VegetationManager`: the parameter blocks and shape lists (the
  docs say mgr).
- `FoliageCullContext`: the culling (C). It has the dispatch functions: `DispatchUnifiedDrawList`, `DispatchDrawLists`,
  `DispatchGridDrawLists`, `DispatchImpostorMeshes`, `DispatchMeshPlacement`, and `UpdateCtxBlocks` (the frame's context
  block).
- `FoliageScene`: grids, unit records, lists of one scene. `FoliageUnitRecord`: one unit kind; its task blocks.
- `FoliageGatherList`, `FoliageGatherQuery`: results that go back to the CPU.

[gsys_FoliageDraws.h](../include/gsys/gsys_FoliageDraws.h): `FoliageDrawer`, `FoliageTurfDrawer`, the drawers (one class a
kind, `FoliageDrawerKind`): the delegate's gate (`DrawShape`) and each kind's draw (the class's virtual +0x58), and the
binds they share by a block's name.

[gsys_FoliageParam.h](../include/gsys/gsys_FoliageParam.h): the parameter objects of the files and their packed records. [gsys_FoliageParam.cpp](../src/gsys/gsys_FoliageParam.cpp): the
packing the load calls (`PackShootParams`, the game's `vegetation_shoot_param_pack`): the shoot branches', the shoot
leaves', the default four- and eight-leaf lists', the flowers' and the texture sets' packers (`UpdateShootBranchParams`,
`UpdateShootLeafParams`, `UpdateDefault4LeafParams`, `UpdateDefault8LeafParams`, `UpdateFlowerParams`,
`UpdateTexSetParams`), then the cut plants' kinds (`FoliageUnitKind` a shoot leaf, `FoliageShootKind` a flower). A texture's
record is `PackFoliageTexRecord`. A leaf's two records are the game's `vegetation_shoot_param_register`; the stones',
moss's and turf's packers are the game's. The parameter classes' type
objects are the game's statics (`TypeId`, image aliases).

[gsys_FoliageTaskBlock.cpp](../src/gsys/gsys_FoliageTaskBlock.cpp): the scene's load (`FoliageScene::Load`: the eight
placement files asked for, the records filled, the lie and impostor state lists made) and the blocks it makes: the unit records' task blocks
(`FoliageUnitRecord::CreateTaskBlocks`, `Fill` from a placement file), the grids' (`FoliageGridRecord::Fill`,
`CreateBlocks`), the draw lists' indirect arguments (`FoliageCounterList::InitArguments`), the mesh placements'
results (`FoliageMeshPlacement::Create`) and the gather lists' counters (`InitGatherCounters`).

## What runs in a frame

1. `cull_frame_begin` (game) steps the state and calls `UpdateCtxBlocks` for each view.
2. Unless the unified mode is off, `DispatchUnifiedDrawList` finds the visible groups. Otherwise the per-kind and grid
   functions run.
3. `DispatchImpostorMeshes` (far trees), `DispatchMeshPlacement` (turf, leaves, flowers, stones) make the lists to draw.
4. The drawers draw them. Read-back results (cut grass, hits) come later through the gather lists and queries.

## Facts the code does not show

- The default flags C+0x138 = 0x17c give: unified lists, occlusion on, impostor culling on. Then the game's draw list
  program is variation 8; the leaf programs are 4, 12, 28, 52 and the LowTree impostor `44511d69`.
- `cull_pass_calls_c` runs the impostor dispatch for shadows (argument 1), and `cull_pass_vegetation` 0x808832f0 runs
  the grid list and `DispatchMeshPlacement` when bit 13 is set.
- The special-mode value is NaN by default. The game's value of it has no other writer.
- Two grid kinds run: Undergrowth4 (index 0) and Undergrowth8 (index 1). They differ only in header, draw list and temp
  list. In Hyrule Field Undergrowth8 has 47 groups and 3 leaves.
- A gather query is an object with a list. It is queued (state 1), bound as `SsboGatherQuery` by the next dispatch, and
  read back on a later frame (state 2). The only submitter is `f_8324a1b0`, a virtual function of an unknown game
  object.
- `SsboVegeBehaviour` is a word per parameter: bit 0 EnableGrassCut, bit 1 DisableDepthShadow (names I).
- The occlusion data the dispatches read is the same 32 × 18 grid that the CPU uses ([agl](agl.md#depth-grid)). It is
  copied into the block of the view when the CPU occluder is on (w & 0x21 = 1). Otherwise the block says 1 × 1 and the
  far distance.
- The turf's fluid texture is the fluid's velocity when the fluid is on, else a default
  ([fluid](../../docs/graphics/fluid.md)).
- All ids are limited to 0x11f. Shoot leaf ids are 0..202 (undergrowth), 203..263 (default 4 leaf), 264..276 (default 8
  leaf).
- The six grid types are enabled by the stage's foliage parameters (`FoliageStageParam`, game::foliage::ResSceneParam,
  the stage object's +0x150; not the stage's `GameBancParam`): bytes +0x8a..+0x90, each its own byte, else its
  `$parent`'s (`GetGridFlag0`..`5`, `GetParentOf`, which casts with the game's type static
  `engine::pFoliageStageType`). foliage_scene_setup keeps them, and +0x8b (`GetFlag8b`), as the foliage system's flag bits 5..11 (F+0x30).
- Placement files: one per stage, loaded once: `Foliage/Placement/<folder>/<banc>.<LowTree or Ornament>.flnt`.
- The parameter lists (`VegetationManager::LoadResLists`) are the foliage pack's files of a folder and an ending; each
  is read from `Work/<name up to its extension>.gyml`, and its id is its place among the files whose resource is of the
  list's class, found by the murmur3 hash of the name's stem. The impostors' info files are
  `Foliage/ImpostorInfo/<OrnamentShootLeaf, LowTreeShootLeaf or LowTreeShootBranch>.flnt`; one read sets its bit of
  `drawnMeshes`.
- The node tree block has words the game never writes (the impostor info records' fourth words): they hold what the
  pool's memory held before, so two runs of the same build differ there.
- What comes in from the game: wind, contacts and the player. What goes out: the grass cut. Tests: `hyrule_field`
  (turning, walking), `hyrule_field_grass_cut`, `hyrule_field_reenter` (leaving and entering).

## Still engine code

| Function | Job |
|---|---|
| `vegetation_shoot_param_register` 0x80cb5d30, `vegetation_stone_params` 0x80cb0340, `vegetation_turf_params` 0x80cb0c40, `vegetation_moss_params` 0x80cadc10 | one shoot leaf's records, the packers of the other parameter lists |
| `vegetation_ctx_update`'s callers, `cull_frame_begin` 0x805879e0, `cull_pass_calls_a` 0x80290f20 | the frame's order |
| `foliage_placement_file_load` 0x80388c00, `foliage_unit_placement_file_load` 0x80c63b80 | the placement files' loads |

## Open questions

- Writer of each kind's flag and count words (scene +0x880 and +0x88c + i·0x130 for kinds 4..9).
- What `foliage_forest_draw` (0x82c01af0) needs: see `STOPGAP(forest-params)` in
  [foliage](../../docs/graphics/foliage.md).
- `cull_dispatch_lists`' shadow rule drops Ornament groups (42 in the game against 389 in the old renderer); it is not read.
