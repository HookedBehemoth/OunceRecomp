# gsys: environment

Turns the world's state (time, weather, palette) into the numbers that the shaders read. Game logic picks the state
([the seam](../../docs/graphics/seam/environment-and-lights.md)): `wm_mgr_update` and `scene_env_wm_apply` are game code
and write into `RmScene`. "env 0x..." is an offset in the environment block; `RmItem` +X is env +X + 0x1f0.

- **Two exposures.** EV comes from the palette. EV' follows what the GPU measured. Env 0x380..0x38c hold 2^−EV, 2^−EV',
  their ratio and EV'. The light is scaled by 2^−EV'. The ratio is fed back into sum B, so the game needs several frames
  to settle.
- **The three sums** are 16 × 16 samples of the screen. A: how much of the picture the sun reaches. B: the brightness of the
  baked light. C: how many samples a depth mask marks. Each is averaged over 15 frames.
- **The ground colour never reaches the sky:** `ApplySceneRenderingMode` overwrites SkyParam's `GroundColor` with black.
- **The sky's static values come from another file:** `sky_static_param_from_wm` (game code) sets both skies' base heights,
  Mie coefficient and Mie symmetry from `WmGlobalParam`, not from SkyParam. Only the main sky is bound to the SkyParam
  file.
- **Clouds** are effects of draw method 5, drawn into the fog pre-pass pair, not into the sky.
- **Water fog colours.** Env 0x350 holds the `Fishing` entry of `ModelSceneEnvParam`. Why that entry is used is U.
- **Clocks.** The caustics clock adds about one a frame and is reset at 9e7. The wind clock starts over at 10000. The fog's
  wind, clock and z power are sums over all earlier frames, and its history bit needs the last frame's volumes: a single
  frame does not reproduce them.
- **The fog pre-pass pair:** colour is the light already weighted by its coverage; alpha is what still shows behind it. The
  composite weights the scene colour by alpha.
- **The fluid's visible state** depends on about the last 1000 steps, and its phases come from the game's global random
  generator. An area actor's registration resets it for one frame.
- **Class defaults that no file gives:** RainFallIntensity 0.2, VolumeFogEndDistance 200, SfParam_far 15000 (I),
  SfParam_density 0.85 (I), SfParam_oppositionscale 3.
- **System textures** are bound by slot, not by sampler name. Slot 26 (`gsys_user2`) is the scene's height map, or a black
  texture when the stage has none.
- `lightDirectionBlend` has no known writer.
