# libs reference

One short page per part of `libs/`. A page says what the part does, its main types, how the pieces run in a frame, the
facts about the engine that the code cannot show, and what is still engine code. Fields, offsets and formulas are in
the headers. Test notes are in the head comment of each `hr/port/tests/<test>/host_libs.cpp`.

| Page | Covers | State |
|---|---|---|
| [gsys-shadows.md](gsys-shadows.md) | sun, local, projected and screen-space shadows | written |
| [gsys-post.md](gsys-post.md) | depth of field, bloom, light sums | written |
| [gsys-culling.md](gsys-culling.md) | views, model / shape / instance cull, occluder, submesh runs | written |
| [gsys-frame.md](gsys-frame.md) | how a frame becomes draws: pipeline, queues, jobs, views | written |
| [gsys-models.md](gsys-models.md) | models: units, groups, instances, options, LOD | written |
| `gsys-environment.md` | environment update, palette, sky, fog | planned |
| `gsys-lights.md` | light clusters, environment cubes, bake records | planned |
| [gsys-foliage.md](gsys-foliage.md) | grass, leaves, flowers, moss | written |
| [gsys-water.md](gsys-water.md) | water volumes and the water surface | written |
| [agl.md](agl.md) | drawing helpers: uniform blocks, light grid, depth grid, parameters | written |
| [gfx.md](gfx.md), [g3d.md](g3d.md) | nn::gfx and nvn; nn::g3d (model drawing) | written |
| [tera.md](tera.md) | the terrain | written |
| [sead.md](sead.md) | sead and nn::util, the base classes | written |
| `vfx.md`, `game.md` | effects; game code | planned |

## Marks and addresses

- C: read in the engine's code, or in captured bytes. I: inferred. U: unknown.
- Addresses are guest addresses of `games/oot`. A page gives one only to find an engine function or a range. Names
  are labels of `games/oot/labels.txt`; `f_<address>` has no label.
- Code and header comments hold no guest addresses (`libs/tools/lint.py`). The lint does not read these pages.

## Writing a page

- One or two pages. Plain short sentences.
- Do not repeat code, field lists or test results.
- When a function is ported, move its facts into the code or its header, and delete them here.
