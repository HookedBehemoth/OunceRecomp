# gsys: shadows

Sun, projected, local and screen-space shadows end up in one picture, the *shadow mask*, which the lighting reads.

- **Rendering mode.** The stage's GameBancParam field `RenderingMode` picks it. `MainField` (Hyrule Field, Kokiri Forest,
  Kakariko, the Sage Room) has cascades. `Dungeon` (the Deku Tree, Dodongo's Cavern) has none. WorldParam's `WorldType`
  uses the same names but is another value.
- **When the sun shadow is drawn.** `pass_opaque_xlu` has three call sites; the parameters `after_g_buffer` and `draw_timing`
  pick one. They change the time, never whether it is drawn.
- **Static depth shadow:** a picture baked for far objects, for scenes with `SceneShadowSetting.IsEnableStaticDepthShadow`
  (Kokiri, Kakariko). The agl field `IsUseStaticDepthShadow` does not decide it: the files say the opposite. The Model
  shader changes over from `BakeShadowStartDist` (10) to `StaticDepthShadowEndDist` (20).
- **Cascade 0's depth bias.** While the static picture updates, cascade 0 draws with units 6, factor 7. Bit 0 of
  `viewSetupFlags` comes from the sequence command `SeqOneShotUpdateStaticDepthShadow`; who sets bit 1 is U.
- **A misleading name.** The values `UpdateSceneEnv` stores in `record.splitDistances` are depth-bias pairs of the main passes,
  not split distances.
- **The mask's channels are swizzled:** every reader of `gsys_shadow_prepass` uses a view with (G, A, B, R), or (G, 1, 1, R)
  when the mask is RG8. So a sample's x is the mask's G, y its A, w its R.
- **Cloud shadow.** Projected shadow 0 is the clouds. Its scroll does not come from its own animation: `scene_env_wm_apply`
  writes `CloudScroll`'s translation every frame. The scroll is saved state, so a capture must carry it.
- **Projected shadows** do not move with the camera. The textures per map come from EnvSetParam through `$parent`.
- **Local shadows.** Types 0xb and 0xc take the main camera's view out to 30 units as their box, others their casters' box.
  Foliage uses 0xb (I): one 2432² map. The player's is 1024². Hyrule Field has both at once.
- **Screen-space shadow** runs with `SceneShadowSetting.IsEnableScreenSpaceShadow`: Hyrule Field, not Kokiri Forest or the
  Deku Tree.
- **Terrain casts no cascade shadow:** its record is a small template sphere near the origin, outside every cascade.
- **Bakeable objects** stay out of the cascades in Kokiri's capture; the game's code that does it is not found. Lead:
  0x80514944..0x80514b04, where a setting clears the caster bits.
