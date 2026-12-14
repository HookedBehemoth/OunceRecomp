# gsys: shadows

Four kinds of shadow end up in one picture, the *shadow mask*, which the lighting reads. The mask's own passes are
still engine code; they are described in [docs/graphics/shadows.md](../../docs/graphics/shadows.md) with the captures.

Marks are explained in the [index](README.md#marks-and-addresses).

## Types and entry points

Sun shadow ([gsys_SunShadow.h](../include/gsys/gsys_SunShadow.h), [gsys_Shadow.h](../include/gsys/gsys_Shadow.h)):

- `SunShadowModule`: the scene's shadow module. `Init` once, `UpdateFrame` per frame, `UpdateSunShadow`,
  `BindCascadeCameras` and `DrawPass` per view.
- `SunShadow`: one per view. It holds the cascade records, the render target and the two cull tests.
- `ShadowCascadeRecord`: one cascade: its light view and projection, the slice of the camera view it covers, its planes.
- `SunShadowQuality::UpdateSplit`: splits, cascade count (1 or 3), map size, skip limits.
- `SunShadowTarget`: the depth array; `DrawVarianceShadowMap` is the optional soft version.
- `SmoothViewFocus` ([gsys_View.h](../include/gsys/gsys_View.h)): eases the focus distance.

Projected shadows (clouds, leaves): `ProjectionShadow` in `gsys_SunShadow.h`, `CloudScroll` in
[gsys_CloudScroll.h](../include/gsys/gsys_CloudScroll.h), `WriteViewProjectionTextures`.

Local shadows ([gsys_LocalShadow.h](../include/gsys/gsys_LocalShadow.h),
[gsys_LocalShadowComponent.h](../include/gsys/gsys_LocalShadowComponent.h)):

- `LocalShadowManager`: the lights, the casters' lists, the pass (`DrawShadows`).
- `LocalShadowLight`: one light: its box, camera and settings.
- `ModelManagerLink::SubmitShadowListsOwn` (`gsys_ShapeCull.h`, the cull's call of `model_mgr_shadow_lists_submit`):
  puts a model's shapes into the lights' pass lists, the casters' list and the scene's shape and material lists
  (`gsys_LocalShadowCasters.cpp`). Its model info is `ModelInfo` (the light +0x28, the sign +0x2c, the flags +0x88,
  +0x8c).

Screen-space shadow: `ScreenSpaceShadow` ([gsys_ScreenSpaceShadow.h](../include/gsys/gsys_ScreenSpaceShadow.h)).

Stage settings: `ApplySceneRenderingMode`, `ApplySceneBancShadowSetting` and the shadow part of `UpdateSceneEnv`
([gsys_Env.h](../include/gsys/gsys_Env.h)). Which cascades a model casts into: `BuildModelCascadeMask`
([gsys_ModelUnit.h](../include/gsys/gsys_ModelUnit.h)).

## What runs in a frame

1. `SunShadowModule::UpdateFrame` moves the projected shadows and computes their matrices.
2. `UpdateSceneEnv` writes the shadow words of the environment block. It copies the focus, then calls
   `SunShadowQuality::UpdateSplit` and updates the local shadows (the lights' boxes and cameras).
3. `SunShadowModule::UpdateSunShadow` sets up the cascades of each view.
4. The cull finds each model's cascades. It also fills the casters' lists ([culling](gsys-culling.md)).
5. `BindCascadeCameras` fits each cascade to its casters and sets its camera.
6. `DrawPass` draws the cascades. `LocalShadowManager::DrawShadows` draws each local light's depth map, then draws the
   light's box onto the mask.
7. Engine code merges everything into the mask and deferred lighting reads it.

The order of steps 1, 3 and 5 is I. The rest is C from the calls.

## Facts the code does not show

**Rendering mode.** The stage's GameBancParam field `RenderingMode` picks the mode. `MainField` (Hyrule Field,
Kokiri Forest, Kakariko, the Sage Room) has cascades. `Dungeon` (the Deku Tree, Dodongo's Cavern) has none.
HyruleField_Adult inherits it through `$parent`. That the world manager hands over exactly this index is I (its virtual
+0x180 was not read; every capture agrees). WorldParam's `WorldType` uses the same names but is another value.

**When the sun shadow is drawn.** `pass_opaque_xlu` 0x80a47660 has three call sites: before the G-buffer, after
it, or after the prepass. The parameters `after_g_buffer` and `draw_timing` (both 0 in the constructor) pick one. They
change the time, never whether it is drawn. Whether a file overrides them is U.

**Static depth shadow.** A picture baked for far objects. The near ones use the cascades. GameBancParam
`SceneShadowSetting.IsEnableStaticDepthShadow` turns it on: true in Kokiri and Kakariko, false in the Sage Room, not set
in Hyrule Field and the Deku Tree. (The scene's word for it is filled from +0x6e, which the field visitor calls
`IsEnableFadeStaticDepthShadow`. `IsEnableStaticDepthShadow` is +0x70 and goes to the scene's LOD flags bit 0. Which
key the per-scene values above were read from is U.) The agl field `IsUseStaticDepthShadow` does not decide it (the files say the opposite).
The Model shader changes over between the near and the far shadow from `BakeShadowStartDist` (10) to
`StaticDepthShadowEndDist` (20). Every view gets the same words.

**Cascade 0's depth bias.** While the static picture updates, cascade 0 draws with bias units 6, factor 7: a code
constant (`UpdateSceneEnv`, `viewSetupFlags` bits 0 and 1). Bit 0 comes from the sequence command
`SeqOneShotUpdateStaticDepthShadow` (`env_static_shadow_update` 0x8049a790). Who sets bit 1 is U.

**A misleading name.** The values `UpdateSceneEnv` stores in `record.splitDistances` are depth-bias pairs of the main
passes, not split distances (from where the job records read them; see "Depth bias" in the other page).

**Default values seen.** `ModelSceneEnvParam` has one file, `Default.bgyml` in the Bootup pack. Its missing fields take
class defaults: DynamicDepthShadowFadeOutDist 80, ShadowOffsetSkinScale 0 (I, from captures).

**Cloud shadow.** Projected shadow 0 is the clouds. Its scroll does not come from its own animation: the world
environment writes `CloudScroll`'s translation into `biasTrans` every frame (`scene_env_wm_apply` 0x803dab48, engine code).
The scroll is saved state, so a capture must carry it. Its weight is cloud palette value 0x48 × a WorldParam byte, faded by
wm+0xaec (the palette name CloudShadowRate is I). Weight 0 in Kokiri and the Deku Tree, 0.85 in Hyrule Field.

**Projected shadow's matrix.** The projector (an agl `ProjectorParam` object) is not ported. Its matrix is perspective ×
look-at from ViewPos, ViewAt, ViewUp, Near, Far, Aspect and Fovy (45 by default, in degrees), or orthographic when
ProjType is 1. Nothing moves it with the camera. `projector_matrix_update` 0x8025c8a0. The game multiplies the world rows
by the inverse view before it writes them.

**Local shadows.** Types 0xb and 0xc take the main camera's view out to 30 units as their box. Others take their
casters' box. Foliage uses type 0xb (I): one big 2432² map. The player's is 1024². Hyrule Field has both at once.

**Screen-space shadow.** GameBancParam `SceneShadowSetting.IsEnableScreenSpaceShadow` turns it on. Hyrule Field has it.
Kokiri Forest and the Deku Tree do not. The settings (0.02, 16, 0.03, 1e-6, 100, 3000) come from a capture. Who writes
them is U. The marching shader is in the game's archive and is run as it is.

**Terrain.** It casts no cascade shadow: its record is a small template sphere near the origin, outside every cascade (C).
No capture draws terrain into a cascade. Hyrule Field's forest foliage never casts (`foliage_forest_draw` returns in
passes 1 and 8). The Blade drawer casts into cascades 0 and 1 only.

## Still engine code

| Function | Job |
|---|---|
| `pass_shadow_prepass` 0x8065e180, `pass_deferred_lighting` 0x8066bec0 | the mask's target, the merge |
| `pass_screen_space_shadow` 0x80664830, 0x8065e9a0 | the target and the dispatch |
| `layer_decals_static_shadow` 0x8006f9c0 | the static picture's passes (unread in part) |
| `depth_grid_result_read` 0x80652a80, `depth_grid_view_record_update` 0x831e3140 | the measured focus |
| `view_bias_table_update` 0x807ce270, `draw_bias_per_shape` 0x831e5d50 | depth bias |
| `light_shadow_params_write` 0x831eb120, the size part of 0x8049dd00 | a light's shader settings |
| `view_slots_shadow_bind` 0x803594d0 | the textures of the view |
| 0x8025c8a0, 0x8025cb00, 0x8025c950 | the projector's matrices |

## Addresses

- Sun shadow: 0x80730cc0..0x80735e00, with 0x807318b0 (refit), 0x80731c40 (planes), 0x80733be0 (warp), 0x80492370
  (splits), 0x80668fc0 (pass), 0x809ccbc0 (set-up), 0x835688b0 (soft version).
- Local shadows: 0x80255be0 (pass), 0x8049dd00 (update), 0x8051a9a0 (casters), 0x82e73160 (component).
- Projected: 0x805283d0, 0x80528860, 0x80528a00, 0x83622b50, 0x80cf8f30. Screen space: 0x8034eff0.
- Settings: 0x80ea2840, 0x80839fc0. Cascade mask: 0x805100d0.

## Open questions

- Who sets the parameter `disableFlags` (bit 0 turns the cascades off). `viewEnable` is set at set-up.
- What the shadow quality classes 1 and 2 select.
- Bakeable objects: the Kokiri capture keeps them out of the cascades, and the code that does it is not found. Leads: the
  model unit's `IsBakeCaster` flag, and 0x80514944..0x80514b04, where a setting clears the caster bits (I: static shadow).
- The mask's A is 0 over Link. Not read.
- The automatic box of the static picture (`IsEnableAutoCalcSDShadowAABB`: Sage Room, Zora's Domain).
