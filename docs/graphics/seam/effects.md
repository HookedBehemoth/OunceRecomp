# Effects and game-drawn passes at the seam

Emitter state comes from the game; simulation and drawing are hr's. The game decides which emitter sets (esets)
exist, where they are and when they fade. hr takes that state at the seam, runs the emitters ([vfx](../vfx.md)
"Recipe: CPU emission", [vfx-sim](../vfx-sim.md)) and draws them per pass. This page also covers screen filters,
projectors and decals, and the passes that game code records itself. Marks are in the
[seam overview](README.md#conventions).

Names: the vfx manager V = `[g_84ca2bc8]`; the Vfx3 system Y = `[V+0x1030]`; an eset E. C unless marked.

## Who creates esets

Almost every eset comes from an ELink2 asset event ([vfx-sim](../vfx-sim.md) "The ELink"). Game logic emits a key
(`searchAndEmit`, `f_804609e0`) on an actor's ELink user, or the user's `Always` call plays. The ELink containers
resolve to asset events, and the asset event starts its eset.

- **Start.** `elink_ptcl_asset_start` 0x8012dae0(asset) takes the mutex Y'+0x2290 (Y' = the ptcl system wrapper) and
  calls `ptcl_eset_create_id` 0x8012f400(&handle, Y', resource id, eset id, group). I: Y' is Y (both hold the
  resources at +0x670 and the eset pool). That function tail-calls `vfx_system_eset_create_id` 0x812ac220(…, 0). The
  ids are the asset's packed halfwords (`[sp+0x12c]`); the group is the asset's byte. On failure it logs "[key:%s]
  ptclSys->createEmitterSetID(AssetName=%s) failed".
- **What the create does.** `vfx_system_eset_create_id` picks the resource Y'+0x670 + `[Y'+0x688][resource]`·0x1a8,
  then the eset resource by id (`f_81274f70`). It takes a free eset (`f_812bae00`(Y'+0x648)) and calls
  `vfx_eset_create`. Then it sets the ids (`f_812711f0`) and enters the eset in the group's list (Y'+0x38 +
  group·0xc; slots `[Y'+0x20]` + group·0x18).
- **The handle.** The asset keeps it at asset+0xb8 (0x14 bytes). `vfx_handle_is_alive` 0x8012b940(handle) and
  `vfx_handle_eset` 0x8002a590(handle) → E are its accessors. 76 call sites use `vfx_handle_eset`: most are the ELink
  asset code (0x80120000..0x80140000).
- **Recreate (I).** `vfx_system_eset_recreate` 0x812abfa0(…, Y', E, resource, eset id) rebuilds an existing eset in
  place: same matrix (E+0x70..+0xa8), same slot E+0x5c. It is reached from `f_812abd60` ← `f_83ad34a0`; that caller
  is not read.
- **Other direct users** of E (U): `f_800d3f10`, `f_80849f70`, `f_8297bb40`, `f_82be6450`, `f_83755ab0`..`f_83758ab0`,
  `f_83b54cb0`, `f_83b56230`, `f_83bee890`, `f_809d0f60`, `f_80bf0530` (also a `vfx_eset_set_matrix` caller),
  `f_80040cd0`, `f_82be8800`.

## What the game updates per frame

- **The matrix.** `elink_asset_matrix_update` 0x8013b4f0 → `vfx_eset_set_matrix` 0x8012ba70(E, 3x4) every frame while
  the eset lives ([vfx-sim](../vfx-sim.md) "The eset's matrix"). The setter fills E+0x70..+0xa0 (axes and
  translation), E+0x2b0 (the column lengths) and E+0x270..+0x290 (the normalised axes).
- **Colour and alpha.** `elink_ptcl_asset_color_set` 0x80125f60(asset, rgba, mask): mask bit 0 stores rgb at
  asset+0xf0..+0xf8 and sets asset+0x141 bit 1; bit 1 stores alpha at +0xfc and sets bit 2. The asset's update copies
  these onto E (I: E+0x320..+0x32c, which `vfx_eset_color_get` 0x805ea910 reads for c14 +0x170). The game-side caller
  is `f_80ccc230` (vtable 0x84c3e368).
- **A driver's fade (I).** `f_8012f420` and `f_801367c0` set asset+0x138 = (1 − d+0x1c) × d+0x18 from a driver object
  d = `[[asset+0x18]+0xd0]` and asset+0x141 bit 3, and copy asset+0x13c to `[E+0x380]`+0x40. They apply only when the
  eset resource's byte +0xa is negative.
- **Curve params.** The asset params with reference type 2 (Alpha, RotationY, ShaderParam0..7, EmissionRate) follow
  ELink properties ([vfx-sim](../vfx-sim.md) "Curve params").
- **The ELink properties** that pick the trees (weather, area, water rate) are game state ([vfx-sim](../vfx-sim.md)
  "The runtime rules").

## Kill and fade

- `vfx_eset_fade` 0x8012f6e0(E, immediate). If E+0xb1 is already set, nothing happens. When immediate is 0 and E's bit
  (index E+0x5c) is set in the bitset `[E+0x48]` (I: the eset is being calculated), it sets E+0xb2 = 1 (a deferred
  fade). Otherwise it sets E+0xb1 = 1 and fades each emitter (`f_812616b0` over E+0xc0, count E+0xc8, when E+0xd0 ==
  1). `vfx_calc_job` calls it twice (I: the deferred fades).
- The asset's stop, `elink_ptcl_asset_stop` 0x8012f5a0 (vtable 0x84c3e1d0, I for the role): it calls the ELink
  system's callbacks (`[[g_84ea40e0]+0x1248]` vfunc +0x48 and the user's +0x118 one). When the handle is alive, E+0x18
  == 1 and E+0x1a bit 0 is clear, it calls `vfx_eset_fade`(E, 0) and sets asset+0x30 = 4. When asset+0xb0 == 2 it
  takes `f_80137190` instead.
- The other callers of `vfx_eset_fade`: `f_807642a0`, `f_812abbf0` (tail) and `vfx_system_eset_recreate`.
- An eset is drawable while E+0x18 == 1 and E+0x1a bit 0 is clear (the draw-list gates, [vfx](../vfx.md)
  `STOPGAP(vfx-tie)`). Where E+0x18 is cleared when the emitters finish is not read (U).

## The per-frame update and its thread

- `vfx_calc_job` 0x8007f340 runs each system's calc (vtable +0xd8) with the step in s0. Its callers are the job
  scheduler (`job_scheduler` 0x8007fe60 +0x5fc, `job_queue_drain` 0x8007f6c0 +0x2c8: worker threads), `f_8007f100`
  (from `module_stage_a_last_job_b` and `f_83b52550`), `f_812abc60` (tail-called by `f_835391b0`), `f_80adac20` and
  `f_83b55050` (vtables 0x84c825e0, 0x84cd9e48). The step per group is V+0x1420 + group·4, written by
  `vfx_step_write` 0x82bee380 ([vfx-sim](../vfx-sim.md) "Inputs a code-only run needs").
- The ELink asset update `elink_ptcl_asset_calc` 0x80128d70 (I: vtable slot 0x84c3e1b8) is where the asset reads its
  params and calls `vfx_eset_set_matrix` and `elink_ptcl_asset_start`. Its stage and thread are U.

## What the effect system reads from the scene

| Input | Where (C unless marked) | Whose |
|---|---|---|
| Camera | c13 `NnVfx3ViewParam`, built per draw from the pass's view by `vfx_view_param_build` and `vfx_view_param_finish` in `draw_method_dispatch` | Ours (the pass's camera) |
| Wind | `vfx_system_wind_set` 0x812ac520 from `f_832c4c40` (0x832c7234): the WorldMgr wind object's direction × speed → Y+0xea0 → c14 +0x1c0 | Take (the wind object, [Environment and lights](environment-and-lights.md)) |
| Depth and colour | `vfx_core_texture_set` in `vfx_draw_by_method`: the view record's texture at +0xd60 (slot 0x1e), or at +0x3be0 for method 0x16 (slot 0x1d) | Ours (hr's depth) |
| Lights | no read found. The u7 block (`NnVfx3CustomShaderConstantBuffer3`) holds gsys values, writer U ([vfx](../vfx.md) `STOPGAP(vfx-cb3)`) | U |
| Collision | the EmissionSettings rays against Phive ([vfx-sim](../vfx-sim.md) "The collision filter") | Take (the game's physics) or ours offline |
| Random seeds | the system TinyMT draws at `vfx_eset_create` and `vfx_random_property_init` ([vfx-sim](../vfx-sim.md)) | Ours (seeded the same way) |
| ELink properties | the global and local property arrays | Take |

## The draw entry per pass

`draw_method_dispatch` 0x8027c9e0(mgr, command context, group bytes, group count, method mask, view, flag) is the one
draw entry. It builds c13 from the view, builds the draw list for each group (`vfx_draw_list_build` 0x8027ce80), adds
the second core's group when flag bit 0 is set, sorts, calls `vfx_draw_method` 0x8027c880 → `vfx_draw` 0x81270d60, and
resets the list. Its callers are the passes that draw particles:

| Caller | Pass | Method (DrawPass) |
|---|---|---|
| `vfx_draw_by_method` 0x8027bfe0 ← `pass_fog_water` | the fog pre-pass pair | 5, then 3 ([fog](../fog.md)) |
| `vfx_draw_by_method` ← `pass_reduce_prepass` | ReducePrePass | 0x16 |
| `scene_listener_draw` 0x80279e10 (phase 1) ← `pass_env_cube_capture_face` 0x80288e50 | the env cube faces | the `_1` variation of DrawPass 5 ([vfx](../vfx.md) "The DrawPass values") |
| `pass_local_shadow` 0x80255be0 | local shadow maps | U |
| `water_surface_vfx_draw` 0x80278650 | the water sim's velocity target | group 0x10000 ("countup", [water](../water.md)) |
| `f_80277e30` ← `pass_water_depth_copy` | before water | U |
| `f_8027b740` ← `pass_water`, `f_80279c60`, `f_802795c0`, `f_80279730` | the water passes | U |
| `f_8027c330` ← `pass_water_depth_copy`, `pass_water_caller`, `pass_vrs_bilateral`, `f_802795c0` | the scene particle passes (I) | U |
| `f_8027b1b0` ← `pass_sky_a`, `pass_sky_b` | U | U |
| `f_8027b4f0` ← `f_83be7070` | U | U |
| `pass_snapshot` 0x8065afe0 | the snapshot targets | `[view+0xf8]` |
| `pass_wet_mask` 0x80669b80 | wet_mask | U |
| `f_8047c660` (no static caller) | U | U |

The DrawPass → pass map for the scene passes (1, 7, 12, 13, 21, 26, 28) is in [vfx](../vfx.md) "The DrawPass values
and the `_1` variation". Which wrapper carries which value is U for the rows marked so.

## Where hr takes the effect state

1. **Creation:** after `ptcl_eset_create_id` 0x8012f400 returns in `elink_ptcl_asset_start` (0x8012e230). Take: the
   handle (asset+0xb8), E, the resource and eset ids, the group, and the key `[[asset+0x28]]`; the asset name is the
   `getAssetName` value the failure message prints. Cover the direct users above separately; until they are read,
   take every eset by walking Y's group lists instead.
2. **Per-frame state:** after the ELink update and before `vfx_calc_job`. For each live E (E+0x18 == 1), read the
   matrix E+0x70..+0xa0, the colour E+0x320..+0x32c, the fade bytes E+0xb1 / E+0xb2 and the asset params hr's
   simulation needs.
3. **Fade:** the entry of `vfx_eset_fade` 0x8012f6e0 (x0 = E, w1 = immediate). hr starts its own fade there.
4. **Simulation:** stop Y's calc (`vfx_calc_job`'s vtable +0xd8 call) once hr runs the emitters. Until then the game's
   calc can keep running for the state that is not yet ported.
5. **Drawing:** replace `draw_method_dispatch` 0x8027c9e0. Every vfx draw goes through it, with the pass's view and
   method. hr records its own particle draws for that pass there.

## Screen filters, projectors, decals and fades

Read from code where marked C; the rest are leads from strings (I).

| Producer | What sets it | Entry point | What hr needs | Mark |
|---|---|---|---|---|
| The game-over filter | the action "ExecuteSetGameOverFilter" (inputs "StartRadius", "EndRadius", "Alpha") | the filter object F = `[scene+0xb88]`, scene = `[[[g_84c9e740]]+0x1e8]`: enter sets byte F+0x11 bit 0 (`f_80ea2c00`(F, 1), 0x8286aaec); each update writes F+0x18 = StartRadius, F+0x14 = EndRadius, F+0x1c = Alpha (0x8286ab08..0x8286ab34); the bit is cleared when Alpha is 0 (0x8286ab80) | F's enable bit and three floats | C |
| White balance | the palette's "WhiteBalanceTemperature" and "WhiteBalanceTint" (0x83452160), an override flag "IsOverwriteWhiteBalance" (0x83466620) | not read | the palette values | I |
| Fades | the fader has a target of its own, made by `f_809ec490` at scene set-up ("rndr_FaderLayer"); the framework has a fader task ("NullFader", 0x80f48d60) | who starts a fade is not read | | C for the target, U for the trigger |
| Projection shadow items | `gsys__ProjectionShadowParam` (0x80d20c30), `agl__ProjectorParam` (0x834fc2b0); updated by `proj_shadow_items_update` | who creates an item at run time is not read | | I |
| Decals | gsys owns a decal system ("CreateDecal", "DecalDrawer", "DecalAo*", "DecalTrailMax": 0x835867c0, 0x8361c090); a game-side "Footprint" string is at 0x805e3e50 | not read | | I |

The cloud shadow projector is in [Environment and lights](environment-and-lights.md#lights-from-game-logic).

## Passes that game code draws itself

Some code outside agl and gsys records draws through the engine's immediate helpers instead of through models. The
list is every caller of `draw_state_blend` 0x802a2fc0, `draw_viewport_scissor` 0x802a46e0, `draw_texture_handle`
0x80104de0, `shader_program_bind` 0x802a1760, `dta_alloc` 0x8005ed00 and `vbuf_dynamic_map` 0x80105e80 that lies in a
cold range other than agl and gsys (C for the call sites; the hot region's unlabelled callers cannot be classed and
are not listed).

**The game's gfx module (0x83180000..0x83200000).** Full-screen passes that engine pass functions call. Each binds one
program, its blocks and textures, and draws the shared quad (`f_809f0900`). The pass functions that call them stop
with the engine's frame, so hr draws the game-over filter, the white balance, the shadow pre-pass write-back, the light
object's full-screen pass and the fog pass itself, from the same objects' gates.

| Function | Called from | Object | Program | What it draws | Gate |
|---|---|---|---|---|---|
| `f_831e4fe0` | `pass_copy_color_buffer` 0x80697c28 | `[scene+0xb88]` (init `f_80dda8d0`) | `game_over_filter` | the game-over filter over the scene colour, around the screen point of the world position `[[g_84c9e740]]`+0x29c | object byte +0x11 bit 0 |
| `f_831fb660` | `pass_copy_color_buffer` 0x80697c00 | `[scene+0xc68]` (init `f_80c55bd0`) | `white_balance` | a white-balance pass from the view's texture +0x3b78 | object byte +0xbc bit 0 and `[scene+0xb98]`+0x6c bit 0 |
| `f_831f7f00` | `pass_copy_color_buffer` 0x80697b54 | `[scene+0xc10]` | a variation of its set (`shadow_pre_pass_merge`, `shadow_pre_pass_write_back`) | writes the shadow pre-pass back, then frees its transient target | object byte +0x22 |
| `f_831e5990` | `pass_local_shadow` | the light object of `render_light_visibility_readback` (+0xa48 its program set) | a variation chosen by +0xb84 and +0xc0d (name U) | a full-screen pass with three textures and the env block | object word +0xc08 == 0 |
| `f_831fa8f0` | `pass_scene_pipeline` | U (it holds two fog packs at +0xd48 and +0xdbc) | a variation per mode 0..2 (name U; I: the water volume fog) | a full-screen fog pass | object byte +0x18 |
| `f_831f9820` | `pass_snapshot` | — | none | viewport, scissor and clear for the snapshot target | — |
| `f_831afe70` ← `f_831b02a0` (a vfunc) | U | an object with a drawer at +0x180 | none here | sets a blend state, then `f_831e7970` and `f_831e7a40` | byte +8, +0x180 set, +0x190 bit 2 |
| `f_831e7b10` ← `f_831eb8c0` (a vfunc) | U | an object with a position (vfunc +0x38) | the line drawer `f_83552fc0` | three axis lines of length 3 or 10 from a point: an edit gizmo (I: debug) | +0xf0 set, +0x132 bit 0, per-view bits +0x131 and +0x148 |

**Other game code (0x82200000..0x83480000).**

| Function | Reached through | What it does | Mark |
|---|---|---|---|
| `vegetation_draw_list_dispatch` 0x82c222a0, `vegetation_grid_draw_list_dispatch` 0x82c22820 | `cull_pass_calls_a` | bind the vegetation compute programs: the foliage draw lists ([foliage](../foliage.md)) | C |
| `f_82bcb880`, `f_82bcb930` | vtable entries (0x84b36050) | set a blend state, then draw the object's +0x60 member (`f_82bdde00`, `f_82bdde90`); skipped when `[g_84ea2de0]`+0xa38 bit 1 is set or the object's word +0x34 bit 6 is clear. What the member draws is U | C for the calls |
| `f_8325a8f0` | a vtable entry (0x84bbcf40) | sets the viewport and scissor from a layer's fields: no draw of its own | C |
| `f_833ab7b0` ← `f_8342b6d0` (a vtable entry, 0x84c11020) | a UI-side class next to the map code | renders into its own target (the view it registers is named "countup"): target, viewport, one program, draws. What the picture is, is U (I: a map or counter texture for the UI) | C for the calls |
| `f_833330b0`, `f_83336250`, `f_83337850` ← `f_83379730`, `f_83379e70` (vfuncs) | U | set a blend state for debug text (sound information: "(Sound: %s)", "Abs.Hi: %.3f") | I: debug only |

**The engine:: module (0x83ac0000..0x83c66200).**

| Function | What it does | Mark |
|---|---|---|
| `movie_player_update` 0x83b7c710, `movie_renderer_copy_frame` 0x83b82250, `movie_renderer_draw_ndve` 0x83b83360 | the movie player: its own targets (`dta_alloc`) and blits ([movie-player](../../direct/movie-player.md)) | C |
| `f_83aca6a0`, `f_83aca900` ← `f_806836e0` | "tera::update_grid" and "tera::update_frame": allocate transient targets for the terrain updates | C for the calls |
| `f_83acbdf0` (a vtable entry, 0x84cd90b8) | binds one of two programs and draws a quad (`f_809f0900` with the +0x1f0 geometry). What it is, is U | C for the calls |
| `f_83be7070` (a vtable entry, 0x84c93d60) | viewport, scissor and render-target set-up for a layer | C |

Vfx3 and the ui library call `draw_texture_handle` (`f_81256bc0`, `f_81256eb0`, `f_81256f60`, `f_81269c40`;
`ui_material_setup`, `ui_text_draw`, `f_8155f830`) and Vfx3 maps the dynamic vertex buffers (`f_8124dcc0`,
`f_8124dd90`). They are the effect and UI drawers, which stay on their own path. The two debug drawers and the gizmo
need no answer unless a run shows their gates set.

## Open questions

- Who creates esets at a scene load and during a sword swing (whether actor effects go through the ELink path).
- The callers of `vfx_eset_fade` and the writer of E+0x18 for a one-time eset.
- The method mask of each `draw_method_dispatch` caller; the writer of E+0x320 (the colour path).
- Who starts a fade or asks for a decal: the callers of the fader object's setters; "Footprint" 0x805e3e50.
- The object and program names of `f_831e5990` and `f_831fa8f0`; the classes behind the vtable entries 0x84b36050,
  0x84c11020 and 0x84cd90b8; the hot unlabelled callers of the six helpers (for example `f_8043f950`, `f_835b1bf0`,
  `f_8360f9a0`, `f_80947380`, `f_80a25570`).
