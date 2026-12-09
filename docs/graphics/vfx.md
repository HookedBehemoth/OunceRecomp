# VFX: what is not in libs

How effects are emitted, updated and drawn is in [the effects reference](../../libs/docs/vfx.md) and in `libs/src/vfx`.
This page keeps what the code does not show: the open `STOPGAP` ids, the channel and state tables, and the random
draw checks. ELink (which effects exist) and ground emission are in [vfx-sim.md](vfx-sim.md). The fog pre-pass pair is in
[fog.md](fog.md).

Tools: `tools/dump/ptcl.py` (the file format; `--keys`, `--census`, `--extract`, `-v`), `tools/dump/elink.py`. The words of
its blocks a stage reads: `cbufreads` (`tools/shaders/cbufreads.cpp`, built by `tools/shaders/build.sh`).

Marks: C = read in the code, the shaders, the files or a capture; I = inferred; U = unknown.

## STOPGAP(vfx-wind): c14 +0x1c0

The system's wind `[sys+0xea0]` (`nn::vfx::System::SetWind`). `vfx_system_wind_set` 0x812ac520 is called only from
`f_832c4c40` (0x832c7234), with the world's wind object `[[[g_84c9e898]]+0x578]`: direction (vfunc +0x100) × speed
(+0xf8). Game code; HF's capture holds (−4.82764, 0, −2.53643, 0).

## STOPGAP(vfx-tie): the draw list's order on equal keys

Equal keys have no fixed order in the engine's `std::sort` (introsort). libs keeps that sort step for step
(`vfx_DrawEntrySort.cpp`, `System::BuildDrawList`), so equal keys end in the engine's order. Nothing is open.

## STOPGAP(vfx-c13-30): c13 +0x30

`draw_method_dispatch` sets π/2, then `vfx_view_param_finish` 0x8027cde0 takes `[[sys+0x1030]+0x22d0]`
(`gsys::VfxSystem::unk22d0`, `nn::vfx::System::GetViewParamFinishScale`). The HF capture holds 0x3fc8f5c3 (1.57). U: its
writer.

## STOPGAP(vfx-cb3): the u7 block

`NnVfx3CustomShaderConstantBuffer3` (0x200 bytes). The names CustomShaderConstantBuffer0..4 are bound by
`vfx_custom_shader_slot_names` 0x801a2530 (libs: `FindCustomShaderSlots`). Block 2 (u16) is gsys's per-eset block
(`gsys::BindVfxRenderer`). U: block 3's writer. Its contents look like gsys's: camera direction and eye +0x00 / +0x10,
matrices +0xc0 / +0x100, wind +0x140 (I).

## The eset cull

Code: `gsys::CullVfxEmitterSet`; the rule is in the [reference](../../libs/docs/vfx.md) ("Cull"). Before drawing, eset
+0x19 and +0x1a bit 0 must be clear and |alpha| > eps, then the system callbacks run. U: the writer of eset +0xb0, which
turns on the occlusion grid test.

## The DrawPass values and the `_1` variation

The table is in the [reference](../../libs/docs/vfx.md). Value 6 (before DOF) is named from the code path only. Variations
are named `_N`; `f_8087fec0` fills the table. `pass_water_caller` 0x80279b30: key 1 draws `_0` of methods 0xc, 0xd; keys 2
and 3 tail-call `pass_water` 0x80279400, which turns colour writes off and draws them with kind 3, so selector
`[mgr+0x1404]` (1). `pass_water_depth_copy` passes 1 for methods 1, 0x16 and 7 (the half-size pass, I for 21, 26, 28).

## Render state

`vfx_particle_renderer_res_init` 0x8128e0c0 reads: `IsZBufferTestEnabled`, `IsZBufferWriteEnabled`; `ZBufferTestPassType` (0
never, 1 always, 2 equal, 3 not-equal, 4 less, 5 less-equal, 6 greater, 7 greater-equal); `IsBlendEnabled`; `BlendType` (0 normal
SRC_ALPHA, 1−SRC_ALPHA; 1 additive; 2 subtractive, reversed; 3 multiply; 4 screen; 5 premultiplied); `DisplaySurfaceType`
(0 none, 1 back, 2 front); `IsParticleRenderingEnabled`. `ptcl.py` has the maps.

## Where the game reads the channels

| Function | What it does |
|---|---|
| `vfx_channel_path_join` 0x81463f30, `_join3` 0x81463f80 | "owner/path" in a 0x100 buffer |
| `cityhash64` 0x80882590 | the path hash (FarmHash64, same up to 32 bytes) |
| `vfx_channel_table_find` 0x812f0130 | (table, out, hash, 1) |
| `vfx_renderer_channel_int` 0x81256370, `_bool` 0x81256450 | renderer vfuncs +0x40 / +0x48 |
| `vfx_emitter_channel_hashes` 0x81269280, `vfx_particle_renderer_hashes` 0x8128fcf0 | fill the hash fields |
| `vfx_attr_channel_defaults` 0x81337e80, `vfx_channel_float3_const` 0x812c6030, `vfx_const_table` 0x812c6650 | constant kinds (171 floats at 0x83e7aaf8) |
| `vfx_random_resource_init` 0x8127e120 | caches `RandomType`, `RandomSeed` |

libs: `vfx_Channel.cpp`.

## Recipe: CPU emission

In libs: `Emitter::Calc`, `EmitParticles`, the modules (`vfx_Emission.h`). Two things in older notes were wrong. Emission
runs before the live list is built. An emitter that reaches its duration restarts, unless its owner is endless.
"The per-frame calc", "EmissionTimeBased" and "A new batch" are those functions.

Record layout (Glow, stride 0x100; FairyDust 0x120): `EmitterMatrixPerParticle0-2` +0x10..+0x30, `ParticlePosition` +0x80,
`ParticleVelocity` +0x90, `ParticlePositionDelta` +0xa0, `ParticleVelocityDelta` +0xb0, scale +0xc0 / +0xe0, rotation
+0xd0 / +0xf0, `ParticleRandomValueX..W` +0xdc / +0xfc, birth +0xec / +0x10c, `RandomMomentum` +0xf0 / +0x110, life +0xf4 /
+0x114 (0x10000000 endless). Instance block: `EmitterRandomValueX..W` +0x60 (+0x6c), `Time` +0x70 (+0x7c). Unused records
hold 0x6f bytes.

## Recipe: randomness

The draw order is in the [reference](../../libs/docs/vfx.md). `vfx_random_property_init` 0x8127e430 makes the seed; type 1
takes `[[ctx+0x18]+0x3b4]` (the eset's, drawn at `vfx_eset_create` 0x8126f500). Sage capture: system draw 7 = 0x9710aac8 =
Navi's Glow_Outside's seed, 8 = 0xf7c38fb8 = Glow_Inside's. Glow_Outside's draws 6–9 and 16–19, and Glow_Inside's 6–9 and
22–25 match the capture; the sparkle's seed 0x2a20cb72 gives 16–19. The generator
is libs' (`nn::vfx::Random`, `libs/src/vfx/vfx_Random.cpp`, over `libs/src/util/util_TinyMt.cpp`). A seeded run: [vfx-sim.md](vfx-sim.md) "Inputs a code-only run needs".

## Open questions

- **Flags 5 and 6** (`f_81255240`, instance +0x10): the channel that fills them (they pick the gsys blend state).
- **c14 +0x15c / +0x16c** against `Time`: (1, t − 1) in both captures (I).
- **The sparkle's texture:** the file names `Noise_Perlin_Distrotion_03_Dst`; the capture bound `Noise_Abstract_FlowMap_00_Dst`.
- **LightRenderer:** what it writes and where it enters the scene.
