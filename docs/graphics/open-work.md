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
| Light probes, ProbeReference, the bake records | [light-probes.md](light-probes.md) |
| Shadows, Bakeable, the Kokiri tunnel | [shadows.md](shadows.md) |
| Water, the surface simulation | [water.md](water.md) |
| Terrain LOD, material, normal map | [terrain.md](terrain.md) |
| Post chain, the depth analysis | [post-chain.md](post-chain.md) |
| Missing passes, the colour-pass depth clear | [frame-passes.md](frame-passes.md) |

## Visible differences without a doc

- The Kokiri signpost's backside was dark in the zoo. The sign reads `gsys_user6`, and since the interpolator landed
  it is lit: in sample_kokiri_day its visible face matches the game. No golden shows the backside, so this needs a
  check from a view of the back.
- **The HF spruces by Lon Lon Ranch draw as bare branches.** They are placed `Land_HrlField_Tree_A_01` actors, not a
  foliage list. See "The model LOD" below.
- The Deku Tree's spider web draws black.
- The Deku Tree's enemies stand in T-pose: the zoo has no skeletal posing (animation, frame, skinning matrices, the
  files).
- The Deku Tree's butterflies and dust sparkles are missing (esets or ELink users).

## The model LOD

**The trees in sample_hyrulefield_child (C).** The spruces right of Lon Lon Ranch and at the far right are
`Land_HrlField_Tree_A_01` (`Model/Land_HrlField_Tree_A.Land_HrlField_Tree_A_01.bfres`). Its shapes have three LODs;
the counts are index counts:

| Shape | Material | LOD 0 | LOD 1 | LOD 2 |
|---|---|---|---|---|
| `BranchA_Lv1_024` | `Mt_Tree_HrlField_SpruceTrunk_A_01` | 5196 | 6 | 6 |
| `LeafEdit1` | `Mt_Tree_HrlField_SpruceLeaf_A_01` | 1242 | 1242 | 3 |
| `LeafEdit1` (NoShadow) | `Mt_Tree_HrlField_SpruceLeaf_A_01_NoShadow` | 858 | 858 | 3 |
| `OnlyShadowBillboard` | `Mt_Billboard_A_01_OnlyShadow` | 135 | 135 | 135 |
| `Trunk` | `Mt_Tree_HrlField_SpruceTrunk_A_02` | 6 | 5196 | 3 |
| `billboard22` | `Mt_Billboard_A_01` | 6 | 87 | 87 |

- The game draws these trees at **LOD 2**: only `billboard22`, with 87 indices and the `Land_HrlField_Tree_A_03`
  textures plus `CmnTex_Map_UtilityTexture_Billboard_FadeNoise_A_Fx`.
  - Colour: prog `9c5ad2a4f5a3f926` (codes `500b27d6180ac176` / `0fad8899ff08ecf0`), 19 draws of 87.
  - Prepass: prog `c1f407f92803753c` (codes `c15d67b20dbf938e` / `110c623cffb97b8e`), 20 draws.
  - No draw in the capture binds a `Tree_HrlField_Spruce*` texture.
- The zoo draws LOD 0 of every shape in the main view (`zoo/render/model.cpp`, "the LOD build draws: LOD 0"). That
  is the 5196-index branch mesh and the leaf shapes.
- The zoo frame shows the branches without the needles. So the zoo also loses the LOD-0 leaf shapes (U, zoo side).
  - The leaf material is `ns_alpha_select` 207, alpha test GEQUAL 0.5. It has the overwrite-vertex and expression
    graphs, and the FadeNoise texture.

**The LOD rule (`cull_cpu_shapes` 0x8009bb80, per cull item), C unless marked.**
- P = `[[[item+8]]+0x78]+0x18`, the model's LOD parameter object. U: which resource builds it.
- P+0x84 (s8) != −1: the LOD is min(P+0x84, count − 1) (0x8009e1c8, 0x8009f71c).
- P+0x87 > 0, or P+0x87 == 0 with `[mgr+0xe36]` bit 5: the quality-setting paths (0x8009efd4, 0x8009f4f4; not read).
- **The screen-size path** runs when `[mgr+0xe20]` bit 22 is set and P+0x48 >= 0 (0x8009e1d8..0x8009e1f8):
  1. p = item+0x5c = −(view+0x1e0 · r) / z. Here z = view row (+0xc8..+0xd4) · the sphere centre; p = FLT_MAX when
     z >= 0 (0x8009dec4..0x8009df14).
  2. p > 1 keeps the start LOD.
  3. Otherwise s = H · p / (`[mgr+0x1514]` · `[mgr+0x1518]`), with H = `[mgr+0x1510]`, or 1080 when P+0x8a bit 7.
  4. For k from the start up to count − 2, with T[k] = P+0x48 + 4k: stop at k when T[k] < 0, or when
     T[k] >= 1e-7 and 2r / T[k] < s. Past the last k the LOD is count − 1 (0x8009e244..0x8009e2a8, 0x8009f140).
- **The distance path** (0x8009efe8..0x8009f124) is otherwise. It uses `[mgr+0xd8c]` / `+0xd90`, P+0x40 / +0x44,
  item+0x60 (z) and P+0x8b bit 0. It is not read to the end.
- To close it:
  1. Read the distance path.
  2. Find P's resource, and the writers of `[mgr+0xe20]` bit 22 and `[mgr+0x1510..0x1518]`.
  3. Check the rule against the 20 spruces at LOD 2.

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
- **The bake records.**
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
  - A capture with an actor in the water: the ripple UBOs (u1 / u2) nonzero, for their writer.
  - id872 over two frames.
