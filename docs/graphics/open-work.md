# Open work: visible differences and capture questions

Each topic doc ends with its own open questions, and each stand-in value has a `STOPGAP(<id>)` section linked from
[zoo-inputs.md](zoo-inputs.md). This page lists what has no topic doc yet: the visible differences between the zoo and
the game, and the questions only a new capture can answer.

## Where the open items live

| Topic | Doc |
|---|---|
| Foliage, the forest's 0x5400 block | [foliage.md](foliage.md) |
| Volume fog, the pre-pass pair, the ReducePrePass | [fog.md](fog.md) |
| Fluid fog | [fluid.md](fluid.md) |
| Vfx, continuous emitters, ELink, collision | [vfx.md](vfx.md), [vfx-sim.md](vfx-sim.md) |
| Light probes, ProbeReference, the bake default, the Kokiri tunnel | [light-probes.md](light-probes.md) |
| Shadows, Bakeable | [shadows.md](shadows.md) |
| Water, the surface simulation | [water.md](water.md) |
| Terrain LOD, material, normal map | [terrain.md](terrain.md) |
| Post chain, the depth analysis | [post-chain.md](post-chain.md) |
| Missing passes, the colour-pass depth clear | [frame-passes.md](frame-passes.md) |

## Visible differences without a doc

- The Kokiri signpost's backside was dark in the zoo. The sign reads `gsys_user6`, and since the interpolator landed
  it is lit: in sample_kokiri_day its visible face matches the game. No golden shows the backside, so this needs a
  check from a view of the back.
- The Deku Tree's spider web draws black.
- The Deku Tree's enemies stand in T-pose: the zoo has no skeletal posing (animation, frame, skinning matrices, the
  files).
- The Deku Tree's butterflies and dust sparkles are missing (esets or ELink users).

## RE questions without a topic doc

- How the game's file system resolves a versioned romfs name: `gfx_module_unifytex_load` `f_831dca20` asks for
  `System/Gfx/UnifyTex.%s.byml` with "Product", and the romfs ships `UnifyTex.Product.100.byml.zs` (the `.100`
  version and the `.zs` compression are added somewhere in the resource layer; not read).

## Capture questions (verification only)

These need a new capture; none blocks RE.

- **Light probes.**
  - The light_probe_interpolator ResultBuffer (0x146630000 + 0xafc80) and its inputs in sample_dekutree: the
    mushrooms' check.
  - In sample_dekutree, whether the interpolator's s1 PointsBuffer equals ProbeReference's C buffer records.
- **The bake records** (the Kokiri tunnel).
  - The tunnel pixels' c4 +0x84 / +0x88 and the s1.3 record (the irpy inputs).
  - A blockdump of the whole 0x580020-byte records block (the dump stops at 1 MB), to see element 1's records
    (0x16001 on) and confirm slot 0's d1.
  - A texdump of handle 0x102007b1 in sample_kokiri_day.
  - The `[mgr+0x80]` table bytes against the probe C buffer.
- **The fluid.**
  - Which area slot k is active (+0x8c) in Deku and Kokiri, and its record.
  - A blockdump of the fluid cUBO (u0 of `6f2a263d`).
  - A texdump of the state pair +0x530 and id 865 at present 1500 (a zoo warm-up check).
  - The TYPE 13 log line in full (the drawlog cuts it before img 1..4).
  - FL1 in [fluid.md](fluid.md).
- **The volume fog.**
  - SceneContext +0x18c in a scene with cascades, and +0x1c8 after a camera cut.
  - F1-F3 in [fog.md](fog.md).
- **The water simulation.**
  - A blockdump of u0 (0x80 B) and u1 / u2 (0x1040 B each) at the `27e4` / `4859` / `2872` dispatches in
    sample_hyrulefield_child (log line 423: u0 0x12c181e00, u1 0x12f151100, u2 0x12f161100): the cUBO and ripple
    values.
  - `[g_84c9e890]+0x20`, to tell n = 6 × 1 from 3 × 2.
  - id872 over two frames.
