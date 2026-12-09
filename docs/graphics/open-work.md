# Open work: questions without a topic page

Each topic page ends with its open questions; the open STOPGAP ids are in [stand-in-values.md](stand-in-values.md) and the
questions that need a game run in [run-requests.md](run-requests.md). This page lists what has neither.

## Model LOD

The rule and the numbers are in [gsys: models](../../libs/docs/gsys-models.md); the screen-size path is
`gsys::EvalSceneLodRule`. What is not found yet is listed under `lod-table` in [stand-in-values.md](stand-in-values.md),
plus the writer of byte +0x2e9 of the graphics system.

## RE question

- How the file system finds a versioned name: `gfx_module_unifytex_load` `f_831dca20` asks for
  `System/Gfx/UnifyTex.%s.byml` with "Product"; the romfs has `UnifyTex.Product.100.byml.zs`.

## Capture questions (checks only)

- **Light probes:** the interpolator's ResultBuffer (0x146630000 + 0xafc80) and inputs in sample_dekutree; whether its
  PointsBuffer equals ProbeReference's C buffer records there.
- **Bake records:** a dump of the whole 0x580020-byte block (the dump stops at 1 MB), for element 1 (0x16001 on) and
  slot 0's d1; a texdump of handle 0x102007b1 in sample_kokiri_day; the `[mgr+0x80]` table against the probe C buffer.
- **Volume fog:** SceneContext +0x18c in a scene with cascades, +0x1c8 after a camera cut; F1-F3 in [fog.md](fog.md).
- **Water:** a capture with an actor in the water (the ripple blocks u1 / u2, zero so far); id872 over two frames.
