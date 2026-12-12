# Effects (nn::vfx and gsys)

Particle effects (Vfx3). An *emitter set* (eset) is one effect. It owns *emitters*. An emitter has *modules*, which give
particles their behaviour, and *renderers*, which draw them. `nn::vfx` is the library, gsys adds the engine's parts.
What creates esets, and the parts still in engine code, are in
[docs/graphics/vfx.md](../../docs/graphics/vfx.md) and [vfx-sim.md](../../docs/graphics/vfx-sim.md).

Marks are explained in the [index](README.md#marks-and-addresses).

## Types and entry points

Library ([vfx_System.h](../include/nn/vfx/vfx_System.h)):

- `System`: groups of esets, callbacks, the calc and draw entries. `EmitterSet`, `Emitter`: one frame of each
  (`Calc`), setup (`Init`), end (`Finish`). `EmitterOwner`: the file's data behind emitters.
- `ParticleAttributeBuffer`, `ParticleAccessor`: a particle's values, by channel.
- Emission ([vfx_Emission.h](../include/nn/vfx/vfx_Emission.h)): `EmissionTimeBasedModule`,
  `EmissionDistanceBasedModule`, `LifetimeModule`, `RandomnessModule`, `EmitterShapePointModule` and others.
- Channels ([vfx_Channel.h](../include/nn/vfx/vfx_Channel.h)): how a file stores a value, and its set-up
  (`ParticleAttributeBuffer::InitChannels`, `InitRecords`).
- Curves ([vfx_Curve.h](../include/nn/vfx/vfx_Curve.h)), random numbers ([vfx_Random.h](../include/nn/vfx/vfx_Random.h)),
  GPU data ([vfx_EmitterBuffer.h](../include/nn/vfx/vfx_EmitterBuffer.h)), setup
  ([vfx_EmitterInit.h](../include/nn/vfx/vfx_EmitterInit.h)).
- Renderers from files ([vfx_Resource.h](../include/nn/vfx/vfx_Resource.h)): `ParticleResource::Init` makes the states,
  the shader slots, the textures' list and the vertex input.
- An effect file ([vfx_ResourceFile.h](../include/nn/vfx/vfx_ResourceFile.h)): `Resource::Load`, and its shaders, textures
  and meshes by their numbers (`FindShader`, `FindTexture`, `FindPrimitive`).
- Drawing ([vfx_Renderer.h](../include/nn/vfx/vfx_Renderer.h)): `ParticleRenderer`, `ViewParam`, the particle sort.

gsys: `VfxManager` and the draw entries per pass ([gsys_VfxDraw.h](../include/gsys/gsys_VfxDraw.h)), the culling and blend
callbacks ([gsys_VfxCallback.h](../include/gsys/gsys_VfxCallback.h)), the view block
([gsys_VfxViewBlock.h](../include/gsys/gsys_VfxViewBlock.h)).

## What runs in a frame

1. ELink (game code) creates esets, moves them and sets their colour and parameters.
2. The calc jobs run `EmitterSet::Calc`, in steps of one frame with a catch-up time. Each emitter runs `Emitter::Calc`:
   module events, emission, CPU particles or the live list, then the matrices. GPU data are written after it.
3. `vfx_compute_pass` 0x80664620: one compute dispatch per GPU emitter updates its records.
4. A pass calls a draw entry (`vfx_draw_by_method`, `vfx_draw_scene_method`, `vfx_draw_view_kind_method`) with a draw
   method. `System::BuildDrawList` picks the esets, `SortDrawList` sorts them, `DrawMethod` draws.
5. For each renderer: the variation's program, the state, the textures, the buffers, then gsys's blend override.

All C from the calls.

## Facts the code does not show

**The renderer bind.** libs' `VfxSystemCallback` takes over the game's callback object and its table, so the game's
renderer bind slot (`vfx_gsys_renderer_bind`) is never called. Random numbers must match the game's for an effect to
look the same. Tests: fire, rain, boss scenes, menus with effects.

**Draw methods.** A renderer's `DrawPass` channel is its method. Where each is drawn:

| Method | `_0` variation | `_1` variation |
|---|---|---|
| 1 | translucent scene colour | none |
| 3 | fog pre-pass pair | none |
| 5 | fog pre-pass pair (sky clouds) | 128 × 128 env cube, unless `NSurface/DisableCubeMapDraw` |
| 7 | after depth of field; becomes 6 (before) past `AfterDofAutoSwitchDist` | none |
| 12, 13 | opaque and alpha-test scene colour, no depth write | depth pass, with its own depth write |
| 21 | as 22 | half-size particle pass |
| 22 | ReducePrePass (960 × 540) | none |
| 26, 28 | as 1, as 7 | half-size particle pass |

The variation is chosen by a selector in the camera block. A negative record index draws nothing. The half-size
passes' `_1` is I. The colour pass also draws methods 20 and 21 when the manager's masked flags are 8.

**Blend state on fog targets.** gsys replaces the file's blend state for methods 3, 8, 22, 23, 31, and for 5 when it
draws into the fog pair. Three states: over with alpha = transmittance, additive that keeps alpha, and max / min. This
is why clouds darken the sky. A file's own state would leave alpha 1 and the sky too bright. Flag 5 or 6 of the renderer
picks the state; which file channel sets them is U.

**Cull.** Esets of methods 4, 5, 16 and 25 are drawn without any test. Others pass a sphere test, and some an occlusion
grid test, whose flag's writer (eset +0xb0) is not found.

**The draw order.** The sort is `std::sort`, so esets with equal keys have no fixed order. The key is the eset's
distance along the view axis plus the sort bias and the eset's SortingOffset channel. Hyrule Field has offsets −1000 and
−2500 (DeathMountain cloud).

**Random numbers.** One TinyMT value per draw. The system's generator is seeded once with 0x12345678. A Randomness
module's `RandomType` picks its seed: 0 takes the next system value (depends on everything created before), 1 the
eset's seed, 2 the file's `RandomSeed`. Draws of a point emitter with one particle per batch:

| Draws | When | What |
|---|---|---|
| 0–5 | creation | six transform factors |
| 6–9 | start | `EmitterRandomValueX..W` |
| 10 | first batch | the batch value (+6 transform factors if `IsRandomWidthUpdateEnabled`) |
| 11–15 | per particle | shape point: direction 2 + 3 |
| 16–19 | per particle | `ParticleRandomValueX..W` (+1 for a finite life) |
| 20 | after the batch | the next interval |

Checked on the Sage Room capture's seeds (Navi's glow).

**Emission rate jitter** is drawn every frame, also when nothing is emitted, so a stream depends on the number of calc
frames.

**The compute rewrites the life** as int(float(life)): 0x0fffffff becomes 0x10000000. With no velocity a record does not
change after birth. Its `ParticlePositionDelta` becomes (0, 1e-6, 0) for a still particle.

**Curves.** The values an emitter owner has are all constants (10.9 million checked). An emitter's and a particle's own
values can be curves over the emitter's time, the particle's age or its life. What files use is counted in
[remaining.md](../../docs/graphics/seam/remaining.md#what-the-effect-files-use). The curves that matter for ELink are
ELink's own (see the other page).

**Channel names.** A channel is found by the FarmHash64 of "owner/module/channel". About 60 per emitter can be named;
shaders read the rest by offset. `tools/dump/ptcl.py <file> --names <ids.txt>` names them: it tries
`<owner>/<Module>/<id>` for each id of the list (the executable's identifier strings).

**A rejected particle** keeps its slot as a dead record. That is why live lists of captures have dead entries.

**The view block's last 8 bytes** (c13 +0x208). The engine uploads 0x210 bytes, but `ViewParam` fills only 0x208. The rest is
left over from the engine's stack. Whether a shader reads it is U.

**The fixed step.** With `input.fixed_step` = 60 the step is exactly 1.0.

## Still engine code

| Function | Job |
|---|---|
| ELink (`elink_*`, 0x80120000..) | which effects exist, where they are |
| `elink_ptcl_asset_*` 0x80128d70, 0x8012dae0, 0x8012f5a0 | an asset's life |
| `vfx_emission_settings_*` (gsys EmissionSettings) | ground rays at birth |
| the divided circle shape (vtable 0x848953b8), other shapes, Spin, GpuNoise | modules not ported |
| LightRenderer, HistoricalStripe and StripeConnection renderers | drawing not ported |

## Addresses

- Channel table 0x812ef8c0, records 0x812efb80. Particle renderer from a file 0x8128e0c0.
  Effect file 0x81272760.
- Calc job 0x8007f340; `Emitter::Calc` 0x8125f0e0; emit 0x812618c0; init 0x8125b9c0; eset create 0x8126f440.
- Draw dispatch 0x8027c9e0, list 0x8027ce80, sort 0x812afcc0, draw 0x81270d60, renderer 0x812902e0, stream write
  0x81260600, view param 0x8027d040.
- gsys: cull 0x82bf1020, blend 0x80038110, states 0x80880160, pass switch 0x8003bf90, manager 0x8087c1d0, water
  0x80279400. Callback object's vtable 0x84b3ffb8.
