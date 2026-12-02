# Foliage and terrain at the seam

Both are game modules, not engine classes: their code is in the game's range and their drawers record draws themselves.
hr replaces them as whole modules at their entries, terrain first. hr follows the game's loads as they come. The cut
event is the one value hr gives back ([What hr must answer](answers.md#the-grass-cut)). How they work:
[foliage](../../../libs/docs/gsys-foliage.md), [terrain](../../../libs/docs/tera.md). Marks: [seam
overview](README.md#conventions).

Both derive from the game's 35-slot module base. The base stays; a replacement keeps its slots.

## Foliage classes

| Class | Vtable | Role |
|---|---|---|
| FoliageModule | 0x84b44800 | owns everything below |
| 16 drawers | 0x84b41da8..0x84b424b0 (13 slots, draw at +0x58) | Blade, Flower, Forest, Frost, Leaf, LeafNear, LowTree(Impostor), LowTree(ImpostorShootLeaf), Moss, Ornament(Impostor), Stalk, Stone, SystemWait, SystemWait2, Turf, Turf1 |
| 16 model loaders | 0x84b426c8..0x84b43038 | `ResModel<Kind>`: `Model/Foliage.Foliage<Kind>.bfres` |
| The foliage ModelUnit | 0x84b44a90 on stub base 0x84c29358 | reaches `cull_group_node_add` through `cull_gpu_objects_create` and `job_list_build_b` |
| Parameters | 0x84b430c8..0x84b446b8 | `game__foliage__Res*` |

- **Entries:** compute in `pass_vegetation_compute` 0x802910a0 (pipeline hook +0x50), the drawers' +0x58, and
  `cull_frame_begin` 0x805879e0. These three are the smallest replacement point, with `cull_object_b_frame`'s reader
  side kept or fed.
- **Game state it owns:** which placement units are loaded, the cut queue (b+0x20), cut and gather results, and the
  per-frame context (wind, player, interaction).

## Foliage inputs

**Take**: game logic owns the value. **Ours**: hr computes it. The words are in [foliage](../foliage.md),
`STOPGAP(foliage-ctx)`. F = `[[g_84c9f2c8]]`, C = `[F+0xf0]`, a = `[C+0x330]`, b = `[C+0x338]`.

`cull_frame_begin`(C, view keys, count), tail-called by `f_805879d0` (slot 0x84b44d38, caller U): copies F+0x140 (0x32
bytes) to C+0x2a98, sets the step rate C+0x2a3c = `[g_84eb4b20+0x10]` and the frame count C+0x2a40, steps b, resets the
GPU lists, and calls `vegetation_ctx_update` for each matching view of C+0x2a0. hr takes the inputs after it returns.

| Input | Where | Whose |
|---|---|---|
| Wind (+0x70..+0x8c) | `[[[g_84c9e898]]+0x578]` +0x12bc..+0x12d8 (or its vfunc +0x148) | Take |
| Step rate, count | `[g_84eb4b20+0x10]` | Take the rate |
| Flags (+0x60) | F+0x140; its writer is U | Take (I) |
| Contact points, segments | below | Take |
| The player point and boxes (+0xc0..+0x12c, +0x1a0..+0x1bc) | C+0x348..+0x3a0; no writer found | Take (I: the point the lists sort by) |
| +0xa0 | `f_803a8c20` returns +0x87c of a parameter object | Take (I) |
| +0xa4 | a byte of `[g_84c9e180]` | U |
| The view words | the view entry: +0x28, +0x34, +0x38, +0x230 planes, +0x2bc cascades, +0x3dc sun, +0x3ec matrices | Ours |
| Turf and stone parameters, the LOD object | files; defaults at 0x80587ed4 | Ours |
| Parameter blocks (`STOPGAP(foliage-blocks)`) | packed once at load | Ours |

### The contact lists

Two double-buffered lists of things that bend the grass. The game writes the back buffer under a mutex;
`vegetation_ctx_update` reads the front one under the same mutex. hr reads the front buffers after `cull_frame_begin`,
the same way. The calls need no hook.

- **Points:** `f_8058f340`(C, record): position +0..+8, word +0xc, halfword +0x10, byte +0x12. List C+0x3d0 +
  0x800·buffer, slot C+0x3c8, mutex C+0x3a8. A full list drops its farthest node (distance to C+0x348).
- **Segments:** `f_8058c800`(id, F, p0, p1, flags): list C+0x13f8 + 0xb20·buffer, slot C+0x13f0, mutex C+0x13d0.
- **Writer:** `f_8058cb20`(actor component), called from `player_movement` 0x82c415e0 (+0xb80); I: every actor with the
  setting. Callers of the segments: `f_803a13e0`, `f_803a1860` (two bones).
- The buffer swap has no store in the foliage code (U).

### The placement files

`f_832f3760` (task vtable slot 0x84bd2398) takes the stage's Banc resource "Main" → `gpu_scratch_blocks_create` →
`f_80c61e40`(F, args) (names at args+0x20, +0x130, +0x240; enable bits into F+0x30 from the stage object's getters) →
`f_80c62200` → `cull_scene_blocks_init`, which asks for the LowTree and Ornament files
(`foliage_unit_placement_file_load` 0x80c63b80, b+0x628, b+0x670) and six grid files (`foliage_placement_file_load`
0x80388c00, b+0x878 + 0x130·i). Then `cull_task_block_fill` and `f_80c63e70` repack them. They load once per stage;
there is no tile streaming. The unload is U (`f_82c22030` frees C+0x2ad8, C+0x2b00, C+0x2a90).

hr takes the stage at the entry of `f_80c61e40` and loads the files itself (Ours).

## Terrain classes

| Class | Vtable | Role |
|---|---|---|
| TerrainModule | 0x84bfba18 | the module ("GameTerrainModule::TerrainModule") |
| Drawable | 0x84bfbd20 (draw +0x30, `draw_deformable_model` 0x80435bc0) | draws Terrain.TeraTerrain through a ModelUnit |
| Stage set | 0x84bfbd90 | the draw stages (Ground, OpaqueFar, OpaqueMiddle, deformable ones) |
| Event data | 0x84b411e8 ("TerrainCalcCenterInfo") | events can move the LOD centre (I) |

The game reads heights on the CPU through `tera_ground_node_test`, so the tera height data must stay loaded. hr needs:
the loaded scenes, the LOD centre and view, the map and its category, and an event's centre. Tiles, heights and
materials come from files.

## Terrain inputs

C unless marked.

- **Scene load:** `tera_scene_load_tscb` 0x80a34fa0: x0 the scene, x4 its name (`TerrainArc/HyruleField_02`); called
  from `f_80a38110` ← `f_80b0c4e0` +0x694.
- **View update:** `tera_scene_view_update` 0x80a3ba20: s0 the LOD scale, x0 the scene, w1 the view; `f_8079d830` calls
  it per frame and view.
- **LOD centre:** a view entry (`[scene+0x1e30]`, 0xf8 bytes) has a pending centre +0x1c..+0x24 with a priority +0x14.
  Setters: `f_80b0df00` (0x80b0e004..) from the scene load; `f_802320b0` (0x80232580, priority 1), from
  `actor_model_calc` (its centre is `[[g_84c9ea58]+0x2b8]+0x38`). `tera_scene_view_update` takes it (0x80a3bb38). In
  play `f_802320b0` is the only writer (C-run); the centre equals the game's gsys_user0 eye (C-run).
- **Unload:** `f_80a2ee50`, from `f_80a2ea40` and `f_8093ad10`. **Tiles loaded:** `terrain_tile_load` 0x80c17040 (a
  check only).

## Terrain visibility not yet in hr

`f_8043d720` (libs `tera::ViewMaskBuild`) tests a record only when its parent passed (0x8043db84..). Two parts hr does
not do: the occluder O = `[entry0]+0xd0` with the box test (`STOPGAP(terrain-occluder)`); the box y range widened by the
scene's deformers, scene+0x2d58 (`STOPGAP(terrain-deformer-y)`).

## Open questions

- The caller of slot 0x84b44d38, the writers of C+0x348 and F+0x140, the contact buffer swap, the interaction records'
  source.
- How the placing actor's translate reaches the scene (libs `TerrainActor::GetTerrainPosition`; hr:
  `STOPGAP(terrain-offset-host)`).
- A call that carries the bake category.
