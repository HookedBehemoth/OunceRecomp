# gsys: water volumes and the water surface

Two things. *Water volumes* are boxes of water that a pass draws into small pictures, so that other shaders know what
lies under the surface. The *surface simulation* is a small ripple picture that moves with the camera. The pass and its
shaders are engine or game code; see [water](../../docs/graphics/water.md).

Marks are explained in the [index](README.md#marks-and-addresses).

## Types and entry points

- [gsys_Water.h](../include/gsys/gsys_Water.h): `WaterVolumeObject` (the list of volumes), `WaterVolumeItem`,
  `BuildWaterVolumeViewList`, `SetWaterVolumeItemParams`, `RegisterWaterVolumeModel`
  ([gsys_ModelComponent.h](../include/gsys/gsys_ModelComponent.h)).
- Also there: `WaterSurfaceParam`, `WaterSurfaceRecord`, `UpdateWaterSurface`, and `WriteViewSystemSlotsEnv` (which
  picture a view's texture slots get).
- [gsys_HeightMap.h](../include/gsys/gsys_HeightMap.h): the height map the simulation and the plants read.
- [gsys_VolumeFlags.h](../include/gsys/gsys_VolumeFlags.h): volumes with light values.

## What runs in a frame

1. Models with water parts and water actors are registered when they load.
2. `BuildWaterVolumeViewList` makes each view's list, blocks and table entries.
3. `UpdateWaterSurface` moves the ripple grid (called from `UpdateSceneEnv`).
4. Engine code runs the simulation and draws the volumes.

## Facts the code does not show

- **The index of a volume** is its place in the pool: actor items 0..63, model items 0x40 + (0..31). A fresh pool hands
  out the last place first, so the first model volume is 0x40 + 31, and a freed one is used first. Hyrule Field's two
  are 95 and 94.
- **Which volumes draw.** A model volume needs the view's bit in both of the model's view words, then its sphere test.
  The two in Hyrule Field are the ones whose surface is also drawn. The zoo draws all 14: `STOPGAP(water-view-test)`.
- **Values.** Water fog type 0, caustics ratio 1 is the default and what Hyrule Field has. An override sets fog type 1
  to 4.
- **The simulation runs for 3 seconds after the last disturbance.** A disturbance is an effect of group 0x10000
  ("countup") drawn into the ripple picture. It also runs on every frame that is not paused, because
  `UpdateWaterSurface` sets the flag when its step is not 0.
- The only parameter file is `Default.game__gfx__WaterSurfaceSimulationParam.bgyml`; it sets NormalHeight 100 and the
  Weapon values. Class defaults are in `WaterSurfaceParam`.
- Steps per frame: SubStep 6 at 60 Hz. All 32 words of the block matched the Hyrule Field capture.

## Still engine code

| Function | Job |
|---|---|
| `water_surface_sim_init` 0x809e58d0, `water_surface_sim_ctor` 0x80ecc740 | textures, programs |
| `water_surface_sim_gate` 0x80067160, `pass_mip_chain_compute` 0x800672e0 | the simulation |
| `water_surface_vfx_draw` 0x80278650 | the disturbance |
| `pass_closest_surface` 0x80299510 | the volumes' pass |

## Open questions

- Who writes the ripple lists (+0xe8, +0x1b0; zero in Hyrule Field) and bit 7 of the gate's flags.
- The pass that keeps a water shape out of the normal passes; the source of `[a1]+0x1b30` and `[g_84c9e090]+0x68`.
