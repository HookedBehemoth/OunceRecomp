# libs reference

What the code of `libs/` cannot show about the engine: names and data of the game's files, traps, who writes what, what a
run cannot reach. Types, fields and formulas are in the headers; the map from directory to part is in
[libs/README.md](../README.md#the-map).

| Page | Covers |
|---|---|
| [gsys-frame.md](gsys-frame.md) | how a frame becomes draws: pipeline, queues, jobs, views |
| [gsys-models.md](gsys-models.md) | model units, LOD, world offset, recorded lists |
| [gsys-culling.md](gsys-culling.md) | views, model / shape / instance cull, occluder |
| [gsys-shadows.md](gsys-shadows.md) | sun, local, projected and screen-space shadows |
| [gsys-environment.md](gsys-environment.md) | environment update, exposure, sky, fog, fluid |
| [gsys-lights.md](gsys-lights.md) | light clusters, probes, bake records, environment cubes |
| [gsys-post.md](gsys-post.md) | depth of field, SMAA |
| [gsys-water.md](gsys-water.md) | water volumes and the water surface |
| [gsys-foliage.md](gsys-foliage.md) | grass, leaves, flowers, moss |
| [tera.md](tera.md) | the terrain |
| [vfx.md](vfx.md) | effects |
| [ui2d.md](ui2d.md) | the 2D layouts: HUD and menus |
| [agl.md](agl.md) | uniform blocks, binds, memory, programs |
| [gfx.md](gfx.md) | nn::gfx and nn::g3d |

- Names are labels of `games/oot/labels.txt`; `f_<address>` has no label. C: read in the engine's code. I: inferred.
  U: unknown. What has no mark was read in the code or in captured bytes.
- Code and header comments hold no guest addresses (`ounce lint`). The lint does not read these pages.
- Do not repeat code, field lists or test results. A fact that fits in a line beside the code goes there.
