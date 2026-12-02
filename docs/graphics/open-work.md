# Open work: visible differences and capture questions

Each topic page ends with its open questions, and each stand-in value has a `STOPGAP(<id>)` in
[zoo-inputs.md](zoo-inputs.md). This page lists what has no topic page.

## Visible differences

- The Kokiri signpost's back was dark. Since the light probes' interpolator landed its visible face matches
  (sample_kokiri_day). No golden shows the back.
- The Deku Tree's spider web draws black.
- The Deku Tree's enemies stand in T-pose: no skeletal posing.
- The Deku Tree's butterflies and dust sparkles are missing (effect set or ELink users).

## Model LOD

The rule and the numbers are in [gsys: models](../../libs/docs/gsys-models.md). Open in the zoo: it runs the rule for
models with a sample row only (`STOPGAP(lod-table)`) and draws LOD 0 of the rest. Not found: the start LOD
(`[x23+0x2c]`, 0x8009e2b0), the writers of `[mgr+0xe20]` bit 22 and of +0x1514 / +0x1518, of +0x2e9 of the graphics
system.

The screen-size path, the owner and the Q words are in `gsys::EvalSceneLodRule`. `hr/scene_inputs.h` names this section
"The screen-size path": S+0x1510 is the height H (1080), +0x1514 is 1, +0x1518 the scale per kind (5, 1.5, 1, −1).

## RE question

- How the file system finds a versioned name: `gfx_module_unifytex_load` `f_831dca20` asks for
  `System/Gfx/UnifyTex.%s.byml` with "Product"; the romfs has `UnifyTex.Product.100.byml.zs`.

## Capture questions (checks only)

- **Light probes:** the interpolator's ResultBuffer (0x146630000 + 0xafc80) and inputs in sample_dekutree; whether its
  PointsBuffer equals ProbeReference's C buffer records there.
- **Bake records:** a dump of the whole 0x580020-byte block (the dump stops at 1 MB), for element 1 (0x16001 on) and
  slot 0's d1; a texdump of handle 0x102007b1 in sample_kokiri_day; the `[mgr+0x80]` table against the probe C buffer.
- **Fluid:** which area slot is active (+0x8c) in Deku and Kokiri; its uniform block (u0 of `6f2a263d`); the state pair
  +0x530 and id 865 at present 1500; the TYPE 13 log line in full; FL1 in [fluid.md](fluid.md).
- **Volume fog:** SceneContext +0x18c in a scene with cascades, +0x1c8 after a camera cut; F1-F3 in [fog.md](fog.md).
- **Water:** a capture with an actor in the water (the ripple blocks u1 / u2, zero so far); id872 over two frames.
