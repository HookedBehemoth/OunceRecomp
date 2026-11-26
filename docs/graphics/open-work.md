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
- The zoo draws LOD 0 of every shape in the main view (`hr/model.cpp`, "the LOD build draws: LOD 0"). That
  is the 5196-index branch mesh and the leaf shapes.
- The zoo frame shows the branches without the needles. So the zoo also loses the LOD-0 leaf shapes (U, zoo side).
  - The leaf material is `ns_alpha_select` 207, alpha test GEQUAL 0.5. It has the overwrite-vertex and expression
    graphs, and the FadeNoise texture.

**The LOD rule (`cull_cpu_shapes` 0x8009bb80, per cull item), C unless marked.**
- P is the model unit's LOD parameter object (see "The sources" below).
- P+0x84 (s8) != −1: the LOD is min(P+0x84, count − 1) (0x8009e1c8, 0x8009f71c).
- P+0x87 > 0, or P+0x87 == 0 with `[mgr+0xe36]` bit 5: the quality-setting paths (0x8009efd4, 0x8009f4f4; not read).
- **The screen-size path** runs when `[mgr+0xe20]` bit 22 is set and P+0x48 >= 0 (0x8009e1d8..0x8009e1f8):
  1. p = item+0x5c = −(view+0x1e0 · r) / z. Here z = view row (+0xc8..+0xd4) · the sphere centre; p = FLT_MAX when
     z >= 0 (0x8009dec4..0x8009df14).
  2. p > 1 keeps the start LOD.
  3. Otherwise s = H · p / (`[mgr+0x1514]` · `[mgr+0x1518 + 4·kind]` (kind below 4, else +0x1518)), with H = `[mgr+0x1510]`,
     or 1080 when P+0x8a bit 7. hr implements the instance copy of this rule (foliage.md, step 4.5).
  4. For k from the start up to count − 2, with T[k] = P+0x48 + 4k: stop at k when T[k] < 0, or when
     T[k] >= 1e-7 and 2r / T[k] < s. Past the last k the LOD is count − 1 (0x8009e244..0x8009e2a8, 0x8009f140).
- **The distance path** (0x8009efe8..0x8009f124) runs when P+0x87 == 3, or bit 22 is clear, or P+0x48 < 0; it
  goes to the quality path instead when `[mgr+0xe36]` bit 4 is set. Here rec = item, D = rec+0, E = rec+8,
  z = rec+0x60, and n = min(count, 5) − (P+0x88 bit 22).
  1. f = 1 if 0.02·D − 1 < 0, else 1 − min(0.02·D − 1, 1).
  2. v = z + D·((`[mgr+0xd90]`·P+0x40 − 1)·f + 1).
  3. The limit L is `[mgr+0xd8c]`. When P+0x8b bit 0 is set and `[mgr+0xd88]` != 0:
     L = FovyScaleForNoraml · (d84 + d8c + StaticOffset) / d88 − (StaticOffset + d84) (0x8009f1c4..0x8009f24c).
  4. If v > L, the start LOD stays.
  5. Otherwise x = (L − v)·E, W = P+0x44 · MaxLevelDistScale · (n > 3 ? 3 : 1), and the LOD is n − 1 when W < x,
     else int(x·(n − 2)/W + 1). The result is max'd with the start LOD and remapped at 0x8009f7fc when count >= 6.
- **The sources (C unless marked).**
  - P = `[[unit+0x78]+0x18]` (`model_instance_setup` 0x80513534). The cull reaches it through `[[item+8]]` only
    on one branch (0x8009e188..0x8009e19c).
  - rec = `[unit+0x40]` + view·0x100. `f_80516f10` sets rec+0 = 0.25 and rec+8 = 16/3 (0x40aaaaab).
    `model_lod_table_write` 0x80516d50 then overwrites rec+0 = D, rec+4 = 1 and rec+8 = 1 / (D − 1) in every view when
    (P+0x88 & 0x20000001) == 1. D comes from the ActorInfo row's DisplayRadius and AABB, the LOD count and P+0x88
    (see [foliage.md](foliage.md), "The writer of T+0 / T+4 / T+8"). hr computes it.
  - P+0x40 = the placement's `GameModelController_LodStartDistCoef`. P+0x44 = its
    `GameModelController_LodMaxLevelDistScale`. Both default to 1.0, and `f_800a9540` 0x800a97e8 writes them
    unless P+0x8a bit 2 is set. All 22 HF child spruces (`HyruleField_Child_Dynamic`) have MaxLevelDistScale 0.7.
  - The bfres user data, in `model_instance_setup`:

    | User data | Effect |
    |---|---|
    | `has_only_cube_map_lod` | P+0x88 bit 22 |
    | `disable_deviation` (or P+0x87 == 2 and unit+0x17 < 4) | P+0x87 = 3 |
    | `lod_max_deviation` | P+0x48.. (up to 15 floats; else −1) |
    | `lod_cube_map_level` | P+0x85 (else unit+0x17 − 1) |
    | `lod_force_skinning_low_scale` | P+0x87 = 1 when it was 0 |
    | `lod_ignore_low_resolutions_for_handheld` | P+0x88 bit 23 |
    | `lod_force_level_ride` | P+0x86 |
    | `lod_ignore_fovy_scale_timeline` | P+0x88 bit 24 (= P+0x8b bit 0) |

    `Land_HrlField_Tree_A_01` has `disable_deviation` 1 and `lod_ignore_fovy_scale_timeline` 1, so it takes the
    distance path.
    hr reads P+0x40 / +0x44 and the user data the rule uses (bit 22, P+0x87 = 3, P+0x48, bit 24) from files; they
    match the walk for the three walked models. P+0x38, +0x3c, b+0x84 and bit 5 have no writer found yet.
  - The scene words. d84 is ModelLodParam DynamicOffsetForStaticDemo when `[[g_84c9e740]+0x2e9]` == 0, else
    DynamicOffsetForNormal (`dynres_fixed_flag`). d88 is FovyScaleForNoraml (+0x40), or FovyScaleForTimeline (+0x44,
    `f_831c2fc0`). d90 is LodStartDistCoefForConsole (+0x48, `f_831c3200`) in console mode and
    LodStartDistCoefForHandheld (+0x4c) in handheld mode (`scene_resolution_update`). d8c is
    −(StaticOffset + d84) − d88·s9 (0x804953c4), where s9 = max(s10/x − 1, 0) comes from the camera.
  - ModelLodParam's defaults (the visitor's `g_83f2804c..68`): DynamicOffsetForNormal 0, ForStaticDemo 10000,
    StaticOffset 0, FovyScaleForNoraml 450, ForTimeline 300, MaxLevelDistScale 1, CoefForHandheld 0.8,
    CoefForConsole 1. `Default.game__gfx__ModelLodParam.bgyml` sets FovyScaleForNoraml 0 and ForTimeline 100.
- To close it:
  1. The scene words, read with guestlog at present 1500. They are the same in sample_kokiri_day, sample_dekutree and
     sample_hyrulefield_child (C):
     - The flag object is `[[g_84c9e740]]`, two loads: `dynres_fixed_flag` 0x831f41e8..0x831f41f0. The guestlog
       expression is `[[84c9e740]]+2e8:2`, and it reads ff 01, so +0x2e9 = 1. The scene is `[[[84c9e740]]+1e8]`
       (`scene_env_wm_apply` 0x803da824..0x803da82c).
     - Scene +0xd84..+0xd90 read 0, 0, −0, 1.0:
       - d84 = DynamicOffsetForNormal = 0, the +0x2e9 = 1 branch.
       - d88 = FovyScaleForNoraml = 0, from `Default.game__gfx__ModelLodParam.bgyml`. So the fovy form of L (P+0x8b
         bit 0 and d88 != 0) is skipped.
       - d8c = −(StaticOffset + d84) − d88·s9 = −0.
       - d90 = LodStartDistCoefForConsole = 1.
     - So L = d8c = −0, and v = z + D (d90 · P+0x40 = 1).
     - For the HF spruce, n = 3, W = P+0x44 = 0.7, D = 31.4285 and E = 1 / (D − 1) = 0.0328639. It reaches LOD 1
       beyond a view depth of 31.43 m and LOD n − 1 = 2 when E · (d − D) > 0.7, beyond 52.7 m.
     - The capture's spruces at 265..382 m draw at LOD 2, which matches. The writer of +0x2e9 is still
       open in [terrain.md](terrain.md); only its value is known.
  2. Find the start LOD (`[x23+0x2c]`, 0x8009e2b0) and the writers of `[mgr+0xe20]` bit 22 and `[mgr+0x1514/0x1518]`.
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
