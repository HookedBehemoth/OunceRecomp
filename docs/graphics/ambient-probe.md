# Ambient probe and environment cubes: open questions

Cube capture, the probe cube copy and bake lights in the faces are code: [gsys: lights](../../libs/docs/gsys-lights.md)
(`agl_CubeMap.h`: `CubeManager`, `CubeUnitPool`, `CubeProbeCopy`; `gsys_EnvCubeCapture.h`; `gsys_CubeFaceDraw.cpp`).
Baked probes are in [light-probes](light-probes.md). Marks: C = read; I = inferred; U = unknown.

## STOPGAP(cube-eye): the face cameras' eye

`CubeProbeCopy::UpdateUnitPosition` copies the copy object's +0x20 (`[[scene]+0xbf0]+0x20`) into the unit's eye +0x278.
The writer of +0x20 is U. In six captures it is the camera's look-at point: along the horizontal forward by the shadow
focus (Deku 3.585, Sage 3.5, Kokiri 3.83), y unchanged.

## STOPGAP(cube-near-far): the face draw's near and far

An entry takes near / far (+0x184 / +0x188) from its unit (+0x2a0 / +0x2c0, `agl_CubeMap.cpp`). The captured face
camera blocks hold 0.1 / 10000; the pool's defaults (`cubemap_unit_pool_init` 0x80911e10) are near 0.1 / far 1000 (I).
Which writer sets 10000 is U. The cull uses another pair: 0.1, and 45 or 100 by rendering mode
(`ApplySceneRenderingMode`). Kokiri, Sage and HF have mode index 0, Deku 1.

## STOPGAP(volume-flags): env 0x440 and 0x444

Read from the `Volume0..7` flags by `gsys_VolumeFlags.cpp` (`VolumeFlagMap`, name hashes in the code). What fills the
map (`pSlots`, `[[obj+0x30]+0xb0]`) is U. Both words were 1 in all six captures.

## Recipe: the probe cube's schedule and blend

The schedule and blend are `CubeManager::SetupFrame` and `CubeProbeCopy` (`agl_CubeMap.cpp`); the speed is in
[gsys: lights](../../libs/docs/gsys-lights.md). A still scene converges in about 20 blends, so a steady colour difference
means the raw faces differ: run request A24 in [run-requests](run-requests.md) compares the source entry with image #469 in
the same frame.

## Open questions

- **The +0x80 gap:** the probe cube's mean is 1.04 to 1.31 times the record's +0x80 (about 1.25 outdoors). I: the dispatch
  reads an older cube. Texdump `ab7699ee`'s c0+0x40 to settle it.
- The writers of b mgr+0xb and w mgr+0x268.
- `pass_env_cube_camera`'s face-0 branch (`f_8353fd20`, `f_8353c990`, `f_8353ed30`) runs when +0x18c is 0 (I: the cycle
  start).
- The writer of the cube cull's instance sphere `[item+0x60]`.
- env 0x228 (palette colour 0x78's w) and 0x448 (`scene+0x14f8`): 0 in every capture; readers not checked.
