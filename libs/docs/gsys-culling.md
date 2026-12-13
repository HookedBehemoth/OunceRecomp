# gsys: culling

Culling means leaving out what nobody can see. It decides what each view draws. It runs per model, then per shape or per
instance, then per submesh. What game logic asks for is in [models at the
seam](../../docs/graphics/seam/models.md#visibility-requests-from-game-logic).

## Types and entry points

- [gsys_ModelViews.h](../include/gsys/gsys_ModelViews.h): views, the model tests, instances, LOD choice.
- [gsys_ShapeCull.h](../include/gsys/gsys_ShapeCull.h): shapes: world spheres and boxes, cascade tests, records.
- [gsys_Occluder.h](../include/gsys/gsys_Occluder.h): `GridOccluder`, a small depth picture for hidden objects.
- [gsys_DrawList.h](../include/gsys/gsys_DrawList.h): `NextVisibleSubmeshRun`.
- [gsys_InstanceDraw.h](../include/gsys/gsys_InstanceDraw.h): the 512 instance drawers.
- [sead_Frustum.h](../include/sead/sead_Frustum.h): `sead::Frustum`, the camera volume class.

## What runs in a frame

1. Each view gets a `GridOccluder` from the GPU depth grid of an earlier frame, turned to the current camera.
2. Each model is tested against each view. A model with instances uses the box of all its instances.
3. Instances are tested per view: near, four sides, occluder, then LOD. The visible ones go in the view's list.
4. Shapes are tested against each cascade of the sun shadow. The result goes into the shape's record.
5. At draw time a job tests each submesh and draws runs of neighbours as one draw.

## Facts the code does not show

- An instanced model's shape records are in *model* space: its own matrices do not place it. The cascade sphere test
  then tests a sphere near the origin. Its result only adds low bits to the record, so it must not be used to drop a
  shape. The instances are culled per instance instead.
- Terrain is like that too: its sphere is the template's, so it gets no cascade bit.
- The record's reader in the cascade passes is not found. The reading that fits (I): the walk-all drawers draw instanced
  models there and test each instance's sphere. The check is run request A19.
- Main view: the drawers walk the visible list. In the run `verify_hf_batch10`, every walk-all hit was a cube face view.
  The job context's bit 8 selects the list drawers. Who sets it is U.
- The depth grid is one or two frames old. When neither is valid, nothing is hidden. The grid is therefore state that a
  capture must carry.
- A grid cell holds |depth|; a negative sign is a flag. A cell not covered completely, or far away, never hides
  anything.
- Whether a cell holds the smallest or largest depth is U (`pass_occlusion_depth` 0x802ad740,
  `job_occlusion_grid_dispatch` 0x8067c310, `pass_occlusion_grid_gather`).
- The occluder's settings (thickness, margin and so on) have no known writer. A bit of the scene's flags (+0x3b14 bit
  16) turns the occluders on; its writer is U.
- Submesh boxes are tested conservatively, so drawing the whole mesh instead changes no pixel (I). Exceptions: the list
  built by the cull uses the cull view's volume, depth clamping passes, skinned shapes (their boxes are not written),
  and boxes of models that moved without the dirty bit.
- No box is written for a skinned shape.
- A cascade whose skip limit is 1 or more is skipped. The limit is a screen size from `SunShadowQuality::UpdateSplit`.
- Pre-actor models all start with model flags 0xbe.
- Before any test: the group must be in the scene and in one of the three walk lists, and the unit's view bit must be
  set. Game logic sets all three. No test drops a model by its distance or DisplayRadius; distance picks only a LOD.
- The calc threads walk lists 1 and 0 (groups with more than one unit, then single units). Nothing reads list 2, the
  effects group (I).
- A model with no instance set uses its own record for depth and screen size. Its sphere is the union of its shapes.
- The LOD rule is shared: instances, models and the mirror call the same function. The cascades use the same LOD as the
  main view (I: one record per instance and view). When the LOD is at or past the table's limit, the cascade bits are
  dropped.
- Of a unit's view bits, game code writes only bit 0, the main view.
- Checked on `verify_hf_batch15`: 865 of 949 instance records were made by this cull, none contradicts the computed near
  and side tests. 84 were made by another cull that is not known.
- Cold copies: the template functions at 0x812342c0, 0x83647b20 and the drawers at 0x8366d820..0x836a83b0 hold the same
  code.
- What the cull owns on the GPU side: the shapes' visibility words, the query memory (a ring), the item lists.
  `cull_cpu_shapes`, `cull_cpu_occlusion_reader` and `cull_instances_view_e111` call NVN only through what they inline
  (the query blocks' buffer set-up, the query reads' invalidates, the LOD flushes): connecting the template bodies
  (`CallModelInstancesView`) takes them from the game. The cull is entered from `job_calc_runner` and
  `cull_population_worker`; tables 0x84c2f838 and 0x84c30038 are its variants. Test: every scene, and a frozen
  comparison of the lists.
- An entry of table 0x84c2f838 takes the arguments of `ModelUnit::CallInstancesView` without the entry: the model (x0),
  the record (x1), the count (w2), the cull calc (x3, not a `ModelInstanceCullArgs`), the flags (w4) and the arena
  (w5), and returns whether an instance is visible. state_snap.c's diagnosis rows at both entries take every register;
  the lift's check of a `GUEST_REPLACE` takes the function's code without its own rows, so they read no operand.
- The instance and model templates (`CullInstancesViewEntry`, the model views' and the records' helpers) call the
  model's shape count and shape items, its event handler's `HasListeners` and `Invoke` and the LOD owner's `SelectLod`
  on the game's objects through the game's vtables (a C++ virtual of libs' class would index the game's table at a host
  slot: entry 79 under a twin ran `f_80517850` for the shape count and crashed). As the game devirtualizes them: the
  shape count is `ModelUnit::GetShapeItemCount` (slot +0x1e8, `model_shape_item_count`, h[model+0xf4]), a shape item
  `ModelUnit::GetShapeItem` (+0x1f0, `model_shape_item_get`, a signed index); the handler at +0x90 is
  `ModelEventHandler` (vtables `vt_model_event_handler`, the unit's own, which none listens to and which drops an
  event, and `vt_model_event_delegate`, the pre-actor model's): `HasListeners` is slot +0x10 against
  `model_event_delegate_listens` (0x800a8770, returns 1), `Invoke` slot +0 called. `SceneLodSettings::SelectLod` is
  slot +8 of the scene's LOD owner part (`vt_scene_lod_owner`, a model's +0x88), called: the game compares it with
  f_831f4d80 and that one's slot +0 with f_831f48b0 to run the scene's rule inline, and libs' `CalcLod` reads its own
  model of the scene, not the part's offsets.
- The x3 of the instance entries (and of the model view loops, and `cull_cpu_shapes`'s x4) is the render pipeline
  (`RenderPipeline`). The draw list entries go into its views (`RmViewRecord::AddDrawEntry`, a view past the count: the
  first): only with both bits of `Flag54dc_DrawLists`, into the list being filled, its count taken by a relaxed atomic
  add (`ldadd`) and counting on past the capacity; an entry is the kind (`ViewDrawKind`: 0 a model, 1 an instance) and
  the subject's address, the key the frame's sort orders them by. A subject goes in when it is visible in the view and
  no occluder cell was involved. The cascades are the pipeline's shadow module (`SunShadowModule` at +0xae0: its
  `shadowCount` +0xd58, `pShadows` +0xd60, `cascadeLimits` +0xd88).
- The sun shadow's cull tests (`SunShadow::boxTest` / `sphereTest`, +0x1c0 / +0x1d0) are pointers to member as the
  engine stores them: the code, then the adjustment times two plus the virtual bit. The model loops and the shapes'
  cascade test call them, inlining the plane tests (`sun_shadow_box_planes` / `sun_shadow_sphere_planes`, compared with
  their GOT slots 0x84cb5920 / 0x84cb5928); the instance entries run the sphere plane test inline without looking at
  the pointer. The game's bounding calc type is 2, the plane tests. The ten functions are ported
  (`gsys_SunShadowCull.cpp`, `GUEST_REPLACE`d) and libs' cull calls them by the bounding calc type, not through the
  pointers. Only +0x1c0 still has a reader in the game, `cascade_box_test` (from `terrain_views_update`), so
  `SetCullTests` stores the box test there as the game's code (`engine::addresses`' `pSunShadowBox*`, which the GOT
  slot holds too); +0x1d0's readers (`cull_cascade_mask_box` / `_sphere`) are reached only through the model-views
  table, which libs' cull replaces, so the sphere test is not stored. The planes and the sphere test fuse their dot
  products: `fma(nz, z, fma(nx, x, ny * y))`.
- The instance entries fuse their float work: the depth and the occluder path's rows 0 and 1 are
  `fma(m2, s2, fma(m0, s0, m1 * s1)) + m3`, the rows of the path without the occluder `m3 + fma(m2, s2, fma(m1, s1, m0 *
  s0))` (two lanes), each side plane `fma(z, pz, fma(y, py, x * px)) - pw` (four lanes, their largest against the
  radius). Plain products and sums differ from the game's by an ulp or two (twin of entries 79 and 111).
- The LOD word's offset in an instance's uniform block is loaded through two pointers: the scene layout's +0xa0, its
  +0, then +0x64 (the layout of `SceneViewLayout::shapeBlock`, the block at +0x90: member 8's offset).
- A visible list's entries start at its arena's cursor (`s_pArenaSlots[arena].cursor`, 0x84ea2998);
  `cull_arena_commit` moves the cursor past them. The LOD nibbles' frame half is the frame counter's parity, their
  offset in an instance's uniform block the scene layout's `[+0xa0]+0x64`.
- The CPU-cached tests before the query reads' invalidates and the blocks' flushes (`IsCpuCached`) ask NVN for the pool's
  flags (`nvnMemoryPoolGetFlags` on the pool's NVN object), as the game's inlined test does; agl's kept flags can differ
  from them.
- agl's occlusion queries (`agl::OcclusionQuery`) are three classes: cylinder, box and sphere. Their virtual function
  +0x30 is the program, +0x38 binds the program, the view block and the shape's vertex array, +0x40 binds the object's
  element of the objects block and draws the shape. The scenes of the tests make cylinder queries only.
- A shape's stored list (its culled index stream) is drawn by `ShapeOcclusionQuery::DrawIndexStream` (`occl_gating_c`):
  one indirect draw of the view's first LOD between the render manager's primitive restart on (`agl_rm_primitive_restart`)
  and off.
- `cull_cpu_shapes` (x0 the model, w1 the cull flags, x2 the views, w3 their count, x4 the render pipeline, w5 the
  arena) reads its context from the pipeline: the view mask +0x3b2c, the clock step +0x3b40 (the animations' step times
  the controller's rate), the frame +0x3bf8, the shadow module, the probes (`pProbes` +0x30f0: the cube faces at the
  cube manager's +0xf18, culled only when `pProbeOptions->probeJobs` is 1), the push list of the query blocks +0x3b70
  and the geometry cull +0x3b78. A view's cull volume is `ModelView::ppCullVolumes[camera]`.
- The model's slots it calls (ModelUnit): +0 the type cast, +0x68 the instance set's scale, +0xc8 the material count,
  +0x1e8 / +0x1f0 the shape items (with a getter not the class's own it asks for the next item ahead, its result
  unused), +0x258 the cube cull, +0x2a0 the animation step, +0x2a8 the blocks update (inline when it is
  `model_unit_blocks_update`), +0x2b0 the pre-update, +0x2e8 the shape spheres, +0x320 the units. An animation item's
  slots are +0x18 (after the owner's frame step) and +0x38 (applied to the model's +0xd8); the frame's curve is the
  parameter's +0x10, nn::g3d's play policy. The shape items' (ShapeItemOfGame): +0x30 the part count (1 without LOD
  meshes), +0x38 a part's box, +0x40 the sphere, +0x50 the LOD test (`shape_item_lod_test`, which itself inlines the
  default +0x40 and +0x30), +0x60 the pass word (program slot k's +0x28 of the item's ShapeResource at +0x68).
- A shape's world sphere (`shape_sphere_world_update`, the cull's model sphere from it) fuses the center's first three
  columns (`fma(c2, z, fma(c1, y, c0 * x)) + c3`) and takes the radius's scale as the longest of the first three columns,
  each the sum of its four lanes squared in pairs, `(2 + 0) + (3 + 1)`. The submesh world boxes
  (`submesh_boxes_world_update`) fuse their center the same way and add the extent unfused (`|c0| hx + |c1| hy + |c2|
  hz`). An instance's world matrix (`model_world_matrix_set_full`) fuses its sphere's rows as `t + fma(r2, cz, fma(r0,
  cx, r1 * cy))` (the y product first) and the model's matrix as `(0, 0, 0, t) + fma(M2, z, fma(M1, y, M0 * x))` (a
  vector add: a -0 column is +0). Plain products leave a box or an instance an ulp off (twin of `cull_cpu_shapes` in
  hyrule_field).
- The workers cull models at once: the appends to a view's queues (`RenderQueue::recordCount` +0x2c), the cube faces'
  record counter and key lists, and the query blocks' push list take their places by relaxed atomic adds. Plain adds
  lose records, a model missing for a present now and then.

## Still engine code

- The depth grid's GPU passes; the box test of `[view+0x180]`, 0x8356d490 (not read).

## Addresses

- 0x8009bb80..0x800a7f00: shapes. 0x8363c470: instances. 0x834bca90: the sphere against the occluder.
- 0x80822260, 0x808226e0, 0x80823e00: the occluder's build. 0x800a8120, 0x800acd20: submesh runs and boxes.
- 0x800955a0: which instance drawer (table 0x84c304a0).
