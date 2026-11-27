# Foliage and terrain at the seam

Foliage and terrain are game modules, not engine classes: their code is in the game's address range, and their
drawers record draws themselves. There is no engine interface to stand behind, so hr replaces them as whole modules
at their entries, terrain first. hr follows the game's loads as they come (streaming), on the loader's timing; it does
not load the whole map up front. The cut event is the one value hr feeds back to game logic
([What hr must answer](answers.md#the-grass-cut)). Per-system detail is in [foliage](../foliage.md) and
[terrain](../terrain.md); marks are in the [seam overview](README.md#conventions).

Both modules derive from the same 35-slot module base as the game's other modules (GameToolModule 0x84bfbec0 has 34).
The module base is framework and stays; a replacement module keeps its slots.

## Foliage classes

C for the classes (their vtables and strings).

| Class | Vtable | Role |
|---|---|---|
| FoliageModule | 0x84b44800 (35 slots; "Foliage Model Heap", "Foliage Scene Heap") | the module: owns everything below |
| 16 drawers | 0x84b41da8..0x84b424b0, 13 slots each, the draw method at slot +0x58 | Blade, Flower, Forest, Frost, Leaf, LeafNear, LowTree(Impostor), LowTree(ImpostorShootLeaf), Moss, Ornament(Impostor), Stalk, Stone, SystemWait, SystemWait2, Turf, Turf1. Their draw methods are the labelled `foliage_*_draw` and `mesh_drawer_*` functions |
| 16 model loaders | 0x84b426c8..0x84b43038, 15 slots each | "ResModel<Kind>": load `Model/Foliage.Foliage<Kind>.bfres` |
| The foliage ModelUnit | 0x84b44a90 (98 slots) on the stub base 0x84c29358 | carries the drawers' materials and programs through the engine's model path; reaches `cull_group_node_add` through `cull_gpu_objects_create` and `job_list_build_b` (C) |
| Parameter classes | 0x84b430c8..0x84b446b8 | `game__foliage__Res*` (scene, turf, moss, stone, forest, shoot-leaf lists) |
| The manager and culling objects | `[[g_84e42540]+0x120]`, objects a and b | placement blocks, GPU lists, the grass-cut ring, the gather lists |

- **Where its recording begins.** The compute side is `pass_vegetation_compute` 0x802910a0, a listener of the
  pipeline's hook +0x50. The draw side is each drawer's slot +0x58, called from the engine's render jobs as a
  drawable. The frame step is `cull_frame_begin` 0x805879e0 (`vegetation_ctx_update`, `cull_object_b_frame`). These
  three entries are the smallest replacement point, with `cull_object_b_frame`'s reader side kept or fed.
- **The game-logic state it owns:** which placement units are loaded, the cut requests queued by game code (queue
  b+0x20), the cut and gather results it hands back to actors, and the per-frame context: wind, player position,
  interaction records.

## Foliage inputs

**Take** means game logic owns the value and hr reads it at the seam. **Ours** means hr computes it (from the files,
the camera or its own settings). The facts on the UboCtx words are in [foliage](../foliage.md),
`STOPGAP(foliage-ctx)`.

Names: the foliage manager F = `[g_84c9f2c8]`; the culling context C = `[F+0xf0]` (the `arg0` of
`vegetation_ctx_update`); C's objects a = `[C+0x330]` and b = `[C+0x338]`. Each `g_` here is a literal-pool slot that
holds the variable's address, so the code loads once more: F = `[[g_84c9f2c8]]`, the step object `[[g_84eb4b20]]`,
the world manager `[[g_84c9e898]]` (C, `cull_frame_begin` and `vegetation_ctx_update`'s loads).

### The per-frame entry

`cull_frame_begin` 0x805879e0(C, a1 view keys, a2 key count) is tail-called by `f_805879d0`, slot 0x84b44d38 of a
vtable. Its caller is U statically; the label calls it the main thread's culling preparation (I). Per frame it:

1. copies 0x32 bytes of `[F+0x140]` to C+0x2a98 (the flags passed as arg2 of `vegetation_ctx_update`);
2. sets C+0x2a3c = `[g_84eb4b20+0x10]` (the step rate) and increments the frame counter C+0x2a40;
3. steps b (`cull_object_b_frame`) and resets the GPU lists (`cull_gpu_lists_reset`(`[C+0x340]`));
4. calls `vegetation_ctx_update`(C, view, C+0x2a98) for each view of C+0x2a0 (count C+0x298, stride 0x498) whose id
   (view+4) matches a key in a1 (stride 0x830).

hr takes the frame's inputs after `cull_frame_begin` returns. By then the game has written every **take** input below.

### The inputs

| Input | Where the game writes it (C unless marked) | Whose |
|---|---|---|
| Wind (UboCtx +0x70..+0x8c) | W = `[[[g_84c9e898]]+0x578]`: when W's vfunc +0x148 is the default `[g_84cad020]`, the 8 words at W+0x12bc..+0x12d8 (0x80588a48..0x80588a64), else that vfunc (x1 = 0, then 1); the WorldMgr's env object ([Environment and lights](environment-and-lights.md#time-of-day-weather-and-the-palette-blend)) | Take |
| Step rate, frame count (+0x64, +0x68) | `[g_84eb4b20+0x10]`; the counter is the foliage's own | Take the rate; the count is ours |
| Flags (arg2, +0x60 bits) | `[F+0x140]` (0x32 bytes); the writer of F+0x140 is U | Take (I) |
| Contact points (+0x2b0..+0x4bf) | `f_8058f340`(C, record): see [The contact lists](#the-contact-lists) | Take |
| Contact segments | `f_8058c800`: see [The contact lists](#the-contact-lists) | Take |
| The player point and boxes (+0xc0..+0x12c, +0x1a0..+0x1bc) | C+0x348..+0x3a0. No writer found in the foliage code (0x80570000..0x805a0000, 0x82bf0000..0x82c45000, 0x80c40000..0x80cc0000): U | Take (I: the point is the centre the contact lists sort by) |
| +0xa0 | `f_803a8c20` returns +0x87c of a parameter object (the inherit-chain getter pattern: own value when flag +0x8e7 bit 0 is set, else the parent's), picked by an id match at 0x80588344 | Take (I: a data parameter) |
| +0xa4 | a byte of the `[g_84c9e180]` table: U | U |
| The view (+0x90..+0xbc, +0x160..+0x168, +0x1e0..+0x1e8, +0x230..+0x2af, `cFrustums`) | the view entry: +0x28 direction, +0x34 / +0x38, +0x230 planes, +0x2bc cascades, +0x3dc sun, +0x3ec matrices | Ours: from the camera ([Camera](camera.md)) and the sun vector (W+0xb2c) |
| Turf and Stone parameters (+0x138..+0x14c, +0x1d0..+0x22c) | `[b+0xc20..]`, copied from the Turf and Stone files | Ours: from the files |
| The LOD object (+0x178..+0x1fc, +0x200..+0x214) | defaults stored at 0x80587ed4..; docked against handheld | Ours: hr's setting |
| The parameter blocks (`STOPGAP(foliage-blocks)`) | packed once at load: `vegetation_res_lists_load` and `vegetation_shoot_param_pack`, both from `f_82c20a40` (slot 0x84b44810 of F's vtable) | Ours: from the files; no per-frame game input |

### The contact lists

Two double-buffered lists of things that bend the grass. The game writes the back buffer (1 − slot) under the list's
mutex; `vegetation_ctx_update` reads the front buffer under the same mutex.

- **Points.** `f_8058f340`(C, record). The record: position +0..+8, word +0xc, halfword +0x10, byte +0x12. The list:
  C+0x3d0 + 0x800·buffer, slot `[C+0x3c8]`, mutex C+0x3a8, capacity `[list+0x28]`. The node stores the record and its
  squared distance d² to the point C+0x348. When the list is full, the record replaces the farthest node if it is
  nearer. When no node takes it, d < 15 and `[[C+0x2a90]+0x150]` is set, `f_8058cac0` runs (I: a debug path).
- **Segments.** `f_8058c800`(id, F, p0, p1, flag a, flag b). The node: p0 +0..+8, p1 +0xc..+0x14, id +0x18, d² (from
  p0) +0x1c, flag bytes +0x20 and +0x21. The list: C+0x13f8 + 0xb20·buffer, slot `[C+0x13f0]`, mutex C+0x13d0.
  Callers: `f_803a13e0` and `f_803a1860`, which build p0 and p1 from two bones (the skeleton's vfunc +0x78 by bone
  index), and two inlined copies in `f_8058cb20` (0x8058d450, 0x8058d740).
- **The writer.** `f_8058cb20`(actor component) pushes both kinds. Its one caller is `player_movement` 0x82c415e0
  (+0xb80); I: every actor with a foliage contact setting runs it, not only the player.
- **The buffer swap.** No store to C+0x3c8 or C+0x13f0 was found in the foliage code: U.

hr keeps the game's C and reads the front buffers under the two mutexes after `cull_frame_begin`, the way
`vegetation_ctx_update` does (0x80589390..0x8058975c, 0x80589764..). The push calls need no hook.

### The placement files

The call chain (C):

1. `f_832f3760` (slot 0x84bd2398 of a task vtable) matches the stage resource by the key "Main" and calls
   `gpu_scratch_blocks_create`(resource+0x28, …). Besides the scratch blocks its label names, the function builds the
   foliage scene arguments.
2. `gpu_scratch_blocks_create` takes the stage's Banc path ("Work/Banc/…", "….bcett.json"), splits it, and calls
   `f_80c61e40`(F, args). args+0x20, +0x130 and +0x240 are three name strings (I: the field and section names);
   args+0x18 is a reference-counted stage object (+0x164).
3. `f_80c61e40` copies the names (args+0x240 to F+0x1a0) and the per-kind enable bits into F+0x30 bits 5..11 from the
   stage object's getters (`f_80c62140`, `f_80c61b80`, `f_80c620e0`, `f_80c61be0`, `f_80c63810`, `f_80c621a0`,
   `f_80c61d50`), then calls `f_80c62200`(C, args) when C exists.
4. `f_80c62200` stores the stage object at C+0x2a90, calls `f_80c64d60`(a, args) and tail-calls
   `cull_scene_blocks_init`(b, args).
5. `cull_scene_blocks_init` requests the files: `foliage_unit_placement_file_load` 0x80c63b80 twice (b+0x628, b+0x670:
   LowTree, Ornament; arguments: slot, out, args+0x20, args+0x130) and `foliage_placement_file_load` 0x80388c00 six
   times (b+0x878, +0x9a8, +0xad8, +0xc08, +0xd38, +0xe68; arguments: slot, out, args+0x20, args+0x130, args+0x240,
   the kind's enable bit). Then `cull_task_block_fill` and `f_80c63e70` repack each file.

**Streaming and unload.** The loads run once per stage load. No other caller exists, so there is no per-tile streaming
of placement files (C for the call graph). The per-stage unload is U; the manager's destructor `f_82c22030` frees
C+0x2ad8 and C+0x2b00 and drops C+0x2a90.

hr takes the stage at the entry of `f_80c61e40` (x0 = F, x1 = args): the three names and the enable bits. It loads and
packs the files itself (Ours).

## Terrain classes

| Class | Vtable | Role |
|---|---|---|
| TerrainModule | 0x84bfba18 (35 slots; "GameTerrainModule::TerrainModule", "GameTerrain-Library") | the module |
| The deformable drawable | 0x84bfbd20 (9 slots; draw at slot +0x30, `draw_deformable_model` 0x80435bc0) | draws Terrain.TeraTerrain through a ModelUnit |
| The stage set | 0x84bfbd90 (20 slots; "Ground", "OpaqueFar", "OpaqueMiddle", the Deformable variants) | the terrain's draw stages |
| The tera library | `[g_84c9f1e8]`: `tera_scene_*`, `tera_view_*`, `tera_ground_select` | tiles, LOD selection, resources |
| An event data class | 0x84b411e8 ("game__event__TerrainCalcCenterInfo": CalcCenter, ElapsedFrame) | events can move the terrain's LOD centre (I, from the names) |

- **The game-logic state it owns:** the height data that game code reads on the CPU (`tera_ground_node_test`, a
  direct call from game code), the LOD centre (the camera, or an event's), and the map's scene category.
- **What hr needs from the live game:** the scenes loaded, the LOD centre and view, the map and its category
  (`terrain-bake-category`), and any event override of the centre. The tiles, heights and materials come from files.
- Keep the tera library's CPU height data loaded: game code queries it. `tera_ground_node_test` reads heights from a
  cached pool (0x807fba2c; I: file data).

## Terrain inputs

C unless marked.

- **The scene load.** `tera_scene_load_tscb` 0x80a34fa0, at entry: x0 is the tera scene and x4 points to its name.
  The name is the load's file path with the extension cut, for example `TerrainArc/HyruleField_02`. Its only caller
  is `f_80a38110`, which is called only from `f_80b0c4e0` +0x694 (the module's scene load).
- **The view update.** `tera_scene_view_update` 0x80a3ba20, at entry: s0 is the LOD scale, x0 the scene, and w1 the
  view index. `f_8079d830` calls it per frame and view.
- **The LOD centre.** A view entry (the scene's 0xf8-byte entries at `[scene+0x1e30]`) holds a pending centre at
  +0x1c..+0x24 with a priority at +0x14. Two setters store it when their priority is not below the entry's:
  `f_80b0df00` (scene, view, &centre, priority, flag) at 0x80b0e004..0x80b0e018, called by the scene load `f_80b0ce10`
  and by `f_80b0de10`; and `f_802320b0`, an actor's terrain component called from `actor_model_calc`, inlined at
  0x80232580..0x80232598 with priority 1. Its centre is `[[g_84c9ea58]+0x2b8]+0x38` when the module's scene is this
  one. `tera_scene_view_update` takes the pending centre into +0x28..+0x30 at 0x80a3bb38, resets the priority, and
  passes it to `tera_view_update`. In play `f_802320b0` is the only writer after the load (C-run), and the centre
  view 0 takes equals the game's gsys_user0 eye bit for bit (C-run).
- **The unload.** `f_80a2ee50` (scene) destroys a scene. Its callers are the module's unload `f_80a2ea40`, which first
  removes the scene from the module's list `[M+0x2d0]`, and `f_8093ad10`.
- **The tiles loaded.** `terrain_tile_load` 0x80c17040: the tiles the game loaded, a cross-check of hr's tile choice,
  not an input.

## Terrain visibility not yet in hr

The terrain module's node walk `f_8043d720` builds a 2-bit mask per record; a record is tested only when its parent
passed (0x8043db84..0x8043db98). Two parts are not done by hr (C for the code):

- **The occluder.** O = `[entry0]+0xd0` (kind 0), tested with the box form of the occluder-sphere test.
  `STOPGAP(terrain-occluder)`.
- **The deformers.** The record's box y range (+0x14 / +0x18) is widened by the scene's deformer list
  (scene+0x2d58). `STOPGAP(terrain-deformer-y)`.

## Open questions

- The caller of slot 0x84b44d38 (`cull_frame_begin`'s caller), the writer of the player point C+0x348, the contact
  buffer swap, and the writer of F+0x140.
- The source of the foliage interaction records (`foliage-ctx`).
- How the placing actor's translate reaches `tera_scene_load_tscb` (the terrain offset).
- A call that carries the bake category: it is the map's GameBancParam value, which the game reads from files as hr
  does.
