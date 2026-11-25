# Ambient probe: stopgap sources and open questions

The zoo reproduces the ambient record (`gsys_user1`): `sky_analyze` and its light block (`zoo/render/ambient.cpp`),
`cube_map_probe_analyze`, the env cube chain (face capture, `cubemap_mipmap`, the copy into the probe cube) and the
ambient env words (`zoo/render/renderer.cpp`, `zoo/render/scene_inputs.cpp`). The code cites the game functions. This
page keeps the sources behind the env cube and sky light STOPGAP tags, the parts the zoo does not draw, and open
questions. The baked light probes are in [light-probes.md](light-probes.md).

Marks: C = read in the code, the IR or the bytes; I = inferred; U = unknown.

## STOPGAP(sky-light-w): the light block's +0x0c

`exposure_light_readback` writes the `sky_analyze` light block (exposure object +0x150) at 0x80357a38..0x80357a64
from P = `[scene+0xc98]`. Its +0x0c is P+0xaf0, which scales d.y in the LUT lookup and the fog blend (C). It is 1 in
every capture; the writer of P+0xaf0 is U. To close it, find the stores to `[scene+0xc98]+0xaf0`.

## STOPGAP(cube-eye): the face cameras' eye

The face camera's eye is the cube unit's +0x278 (`env_cube_frame_setup` 0x8035dbb0), which is
`[[scene]+0xbf0]+0x20` (`env_cube_unit_position` 0x8034d910) (C). `pass_env_cube_camera` 0x8025e740 reads entry
+0x178. The writers of both are U.

The captures put the eye at the camera's look-at point: the eye moved by the sun shadow's focus along the horizontal
forward, y unchanged (C, the six env cube captures: y to the last digit; xz near env 0x230, Deku 3.585 ahead, Sage
3.5, Kokiri 3.83). The zoo uses that point (I).

## STOPGAP(cube-near-far): the face draw's near and far

The face draws use near 0.1, far 10000 (C, the captures' face camera blocks: m1 +0x118 = π/2, `P[2][2]` = −1.00002,
`P[2][3]` = −0.2). The game reads them from entry +0x184 / +0x188 (C); their writer is U. The unit pool's defaults
(`cubemap_unit_pool_init` 0x80911e10, agl CubeMapMgrParam Common) are 0.1 / 10000, so that is the likely source (I).

The cull's near / far are a different pair: `mgr+0x10` (0.1) and `mgr+0x14` (45, or 100 when the rendering mode byte
`[g_84e5e258]+0x2e5` is non-zero; `env_cube_cull_far_set` 0x80ea2d60). The zoo derives those. The mode's file source is
I: GameBancParam `RenderingMode` (`gamebancparam_rendering_mode_parse` 0x80f5d470); Kokiri, Sage and Hyrule Field have
index 0, the Deku Tree 1.

## STOPGAP(volume-flags): env 0x440 and 0x444

`scene_inputs.cpp` writes env 0x440 = 0x444 = 1 (`procedural__ambient_blend`). The game derives them from the
Volume0..7 flags at `scene+0xfa8` +0x1f8.. (`scene_env_procedural_update` 0x8049815c / 0x80498180): 0x440 = Volume3
? 0 : Volume1 ? 1 : (`scene+0x1178` bit 5) ? 1 : 0; 0x444 = Volume0 && !Volume2. `f_80b021e0` reads the eight bools
from a hash map at `[[obj+0x30]+0xb0]` keyed by murmur3_32 (seed 0) of "Volume0".."Volume7" (0x77668456, 0xa111530f,
0x4e000d81, 0x552950d7, 0x8472bd33, 0xe3ca3043, 0x21a31b6a, 0x40048493) (C for the hashes). What fills the map is
U; that the object is `scene+0xfa8`'s is I. Both are 1 in all six captures.

## Passes the zoo does not draw

- **The baked lights in the face capture** (listener phase 2 → `8027a258`): `bake_light_resource` (AglShader). LIGHT_TYPE
  0 / 2 = `1db60f10018f042b` (flat `cColor`), 1 = `b3478a1409526492` (spot: `cDir` +0x40, `cOuterCosAngle` +0x4c,
  discards outside the cone). Each draw is a 240-index sphere of radius 0.1 or 0.06 from `cWorldMatrix` (ObjectUBO
  +0x00), colour `cColor` (+0x30); blend SRC_ALPHA / ONE_MINUS_SRC_ALPHA, depth test on, no write. Deku 156 draws,
  Kokiri 6, Sage 1-2 (C). The source is the bklight file; the loader and the draw are in [lights.md](lights.md).
- **The second key** (`pass_key_draw(…, key mgr+0x148)`, flag bit 1): no draws in either capture.
- **The terrain in the cube faces:** its own job's cull is not read; the game draws 55 terrain tiles in a Kokiri face
  and 88 in a Deku face.

## Open questions

- **The +0x80 gap.** The mean of the texdumped probe cube is 1.04 to 1.31 times the record's +0x80 (about 1.25
  outdoors and in the Sage Room, more in blue; 1.04 in the Deku Tree). I: the dispatch at the frame's start reads an
  older cube. To settle it, texdump the image a compute dispatch samples (ab7699ee's c0+0x40), or read the record back
  after the frame's GPU work.
- **The face range a frame:** the writer of entry +0x1b8 / +0x1b9.
- **`pass_env_cubemap`'s weights:** the initial `[+0x18]` / `[+0x1c]`.
- **`[entry+0x1b0]` is the `cubemap_mipmap` filter object** (I: the copy into the entry was not read).
- **`pass_env_cube_camera`'s face-0 branch** (`f_8353fd20`, `f_8353c990(…, 6 layers)`, `f_8353ed30`; runs when +0x18c
  is 0, I: the cycle start).
- **The cube cull's instance sphere** `[item+0x60]`: its writer.
- **Palette names by value only:** 0xc (DirectionalLightBounceScale), 0xd (SkyLightBounceScale), 0x35
  (SkyLightAdhocScale), 0x4f / 0x50 (AfParam_attenuationForGrd / ForSky), 0x79 (CubeMapAmbientColor) (I).
- **env 0x228** (palette colour 0x78's w, 0 when `scene+0xe36` bit 2 is clear) and 0x448 (`scene+0x14f8`): 0 in every
  capture; their readers are not checked.
