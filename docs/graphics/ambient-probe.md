# Ambient probe and environment cubes: what is not in libs

Cube capture is code: [gsys: lights](../../libs/docs/gsys-lights.md), `agl_CubeMap.h`, `gsys_EnvCubeCapture.h`. The
sky record is in `hr/ambient.cpp`. This page keeps the `STOPGAP` sources, the probe cube copy and open questions. Baked
probes are in [light-probes](light-probes.md). Marks: C = read; I = inferred; U = unknown.

## STOPGAP(sky-light-w): the light block's +0x0c

It is `[scene+0xc98]+0xaf0` (`RmSkyGround::unkAf0`, `SceneShadingAnalyzer::UpdateLight`). It scales d.y in the table lookup
and the fog blend. 1 in every capture; its writer is U.

## STOPGAP(cube-eye): the face cameras' eye

The eye is the unit's +0x278, from `[[scene]+0xbf0]+0x20` (`CubeProbeCopy::UpdateUnitPosition`). The writer is U. In six
captures it is the camera's look-at point: along the horizontal forward by the shadow focus (Deku 3.585, Sage 3.5,
Kokiri 3.83), y unchanged (exact). The zoo uses that point (I).

## STOPGAP(cube-near-far): the face draw's near and far

Faces draw with 0.1 and 10000 (C, the captured camera blocks). Their source, entry +0x184 / +0x188, has an unknown writer.
The pool's defaults (`cubemap_unit_pool_init` 0x80911e10) are equal (I). The cull uses another pair: 0.1, and 45 or 100 by
rendering mode (`ApplySceneRenderingMode`; the mode's file source is GameBancParam `RenderingMode`, I). Kokiri, Sage
and HF have index 0, Deku 1.

## STOPGAP(volume-flags): env 0x440 and 0x444

The zoo writes 1 and 1. The game derives them from the `Volume0..7` flags (`GraphicsVolume::ReadParams`;
env 0x440: Volume3 ? 0 : Volume1 ? 1 : scene+0x1178 bit 5; env 0x444: Volume0 && !Volume2). What fills the hash map is U.
The hashes: 0x77668456, 0xa111530f, 0x4e000d81, 0x552950d7, 0x8472bd33, 0xe3ca3043, 0x21a31b6a, 0x40048493. Both were 1 in all
six captures.

## Passes the zoo does not draw

- **Bake lights in the faces** (`8027a258`): programs `1db60f10018f042b` (flat, LIGHT_TYPE 0 and 2) and
  `b3478a1409526492` (spot: `cDir`, `cOuterCosAngle`). A 240-index sphere per light, radius 0.1 or 0.06, blend over, depth
  test on, no write. Deku 156 draws, Kokiri 6, Sage 1–2. See [lights](lights.md).
- The second key (`pass_key_draw`, mgr+0x148, flag bit 1): no draws in any capture.
- Terrain in the faces: 55 tiles in a Kokiri face, 88 in a Deku face.

## Recipe: the probe cube's schedule and blend

The raw cube's face schedule is `CubeManager::SetupFrame`. After a capture ends, the entry releases and needs a new request
(its maker is U). One capture takes ⌈6 / faces per frame⌉ frames plus one to filter. The copy into the probe cube
(`pass_env_cubemap` 0x8025fee0, engine code) uses `[R+0xbf0]` (0x50 bytes, `f_80ddc310`): weight W at +0x18 (1.0), floor
+0x1c (0.2), next face +0x39, faces per frame +0x3a (2), source index +0x3b, enable bits +0x40.

1. Nothing when the unit has fewer than 2 raw cubes. Source is entry +0x3b of the list at unit+0x228 (I: a ring).
2. W ≥ 1: all six faces, no blending, then W = max(W − 1, 0.2).
3. Otherwise two faces (+0x39 on, mod 6) with constant alpha 0.2 over the old: new = 0.2 raw + 0.8 old.
4. Every mip is copied from the raw cube's, not filtered here (`1edafd48`).

For the cube colour (I): a still scene converges in about 20 blends, so a steady difference means the raw faces differ.
Run request A24 in [run-requests](run-requests.md): compare the source entry with image #469 in the same frame.

## Open questions

- **The +0x80 gap:** the probe cube's mean is 1.04 to 1.31 times the record's +0x80 (about 1.25 outdoors). I: the dispatch
  reads an older cube. Texdump `ab7699ee`'s c0+0x40 to settle it.
- The writers of b mgr+0xb and w mgr+0x268, and the maker of a capture request.
- `[entry+0x1b0]` is the `cubemap_mipmap` filter object (I). `pass_env_cube_camera`'s face-0 branch (`f_8353fd20`,
  `f_8353c990`, `f_8353ed30`) runs when +0x18c is 0 (I: the cycle start).
- The writer of the cube cull's instance sphere `[item+0x60]`.
- env 0x228 (palette colour 0x78's w) and 0x448 (`scene+0x14f8`): 0 in every capture; readers not checked.
