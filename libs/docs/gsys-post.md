# gsys: post effects

After the scene is drawn, the picture is blurred, brightened and tone mapped. Only part of this is ported. Program
names, captured values and the passes not drawn yet are in [docs/graphics/post-chain.md](../../docs/graphics/post-chain.md).

## Types and entry points

- `DofStage::Draw` ([gsys_PostStage.h](../include/gsys/gsys_PostStage.h)): decides whether a view gets depth of field, and
  which of two versions runs. `DofStage::InitDraw` fills what the first version's draw takes.
- `DofOther`: the second version, ported whole (`gsys_DofStage.cpp`, `gsys_DofPasses.cpp`). It makes maps of how blurred
  each pixel is, finds the strongest blur per tile, blurs twice, and combines the results.
- `DofSettings` ([gsys_DofSettings.h](../include/gsys/gsys_DofSettings.h)): what the game sets for the depth of field in
  a frame (lens, dark edges, moved picture), and its way into the stage's parameters.
- `BloomStage::Draw`: the same choice for bloom, and whether the light shaft target and the detection are used.
- `SceneShadingAnalyzer::Update` ([gsys_SceneShadingAnalyzer.h](../include/gsys/gsys_SceneShadingAnalyzer.h)): reads back
  the light sums the GPU wrote and averages them for the exposure.

## What runs in a frame

`layer_post_effects` 0x8027e840 runs after the 3D layer, in this order in a captured frame: stars, sun occlusion, fog,
a half-size copy, depth of field, bloom, tone map, SMAA, then the UI and the present. The depth analysis runs last on
the async queue, and the next frame reads its result.

Both depth of field versions exist in the game. Every capture read so far uses the first (`Type_Final`), drawn by
`DofStage::DrawFinal`. No capture reaches the second (I). It was compared with the game by forcing it on.

## Still engine code

- `pass_copy_aa` 0x802abe30: tone map. SMAA.
- The writers of the shader registers inside these functions. The values used now are from captures.
- The stars and the shading-rate picture.
- The NDSR upscaler's network runs. The network objects are libs' set-up (`gsys::SmaaNetwork::Setup`,
  `ndsr_network_setup`: the pool, samplers, compute programs, lookup texture and layers). SMAA with draws (`smaa_graphics`,
  `ndsr_graphics_programs_init`) is not made: no pack that is loaded has it (`games/oot/deviations.tsv`, no-smaa-graphics).
  `games/oot/patches/ndsr.c` replaces the network run. The plan: keep the choice of upscaler.

## Addresses

- `pass_dof` 0x80280270: the first version's draw. `pass_dof_stage` 0x8027f550, `pass_bloom_stage` 0x8027e6c0: the choices. 0x8027fc80: `InitDraw`.
- 0x83515de0..0x83517890: the second version. `exposure_light_readback` 0x80357060: the light sums.

## Open questions

- Which files set `DofStage::type`, and whether the game ever uses the second version.
- The names of the first version's far ramp.
- The bloom mask has two color targets and its shader writes one.
