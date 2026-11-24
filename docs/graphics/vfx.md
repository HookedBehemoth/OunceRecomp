# VFX (NintendoWare Vfx3 particles)

State: 2026-11-24, first slice. **C** = confirmed (read in the game code, the files or a capture), **I** = inferred.
Captures: `work/oot/runs/blocks2_sage`, `blocks2_kokiri` (present 1500, drawlog + blockdump). Tool:
`tools/dump/ptcl.py`.

## Summary for an implementer

- The effects are **Vfx3 "ResourceModel" files**, not the classic VFXB/ptcl layout. An emitter is a list of
  **modules** (Randomness, EmissionTimeBased, ParticleLifetime, Vfx2Physics, ...) whose parameters are **channels**
  addressed by `CityHash64("<emitter>/<Module>/<Channel>")`, each with an **evaluator** (constant, key curve, random,
  expression). **C** for the structure, **I** for most evaluator kinds.
- A drawn emitter is a **GPU emitter**:
  - a compute program (from the file's compute BNSH) advances the particle records in a storage buffer;
  - a VS/FS pair from the file's draw BNSH draws one **instanced** mesh (a quad, or a static mesh from the file) per
    particle, pulling the particle from the storage buffer;
  - two uniform blocks: the per-pass view block (c13) and the per-emitter instance block (c14). **C** from the Sage
    capture.
- Textures are not embedded: the file names them by GUID, and the images are the normal `Tex/` textures. **C**
- **The first test case is in the Sage capture: Navi's `Npc_Navi_Wait_0x`** (emitters Glow_Outside and Glow_Inside).
  The FS code keys of all four of its draws match the file's variations. **C**
- **A still frame needs the particle records:** positions, colours, ages. Evaluating them at time t needs the evaluator
  decode, not done yet (see "Simulation"). The quickest route to a picture is to replay captured records, but
  `debug.blockdump` does not see the GPU's writes (see "Draw path").

## 1. Asset format

### Where

- `romfs/Effect/*.Nin_Ounce_NVN2.vsetb.byml.zs`: **1,432 files** (1,435 entries with `Blur/`, `Setting/`,
  `EffectFileInfo.Product.110.Nin_Ounce_NVN2.byml.zs`).
- `EffectFileInfo…byml` maps file names to themselves (`BinaryDict`).
- `static.Nin_Ounce_NVN2.vsetb` (9 MB compressed, 52 MB of PtclBin) holds the common effects: Navi's in-game esets,
  hits, UI and others. The other files are per actor or per demo.
- `romfs/ELink2/elink2.Product.110.belnk.zs` maps actor events to eset names. Its user `Npc_Navi` names Npc_Navi_Wait_00/01,
  Talk_00/01, Trail_00/01, LockOn_*, Attention_* and others.

### Outer BYML (v5 and v7, zstd with the game's dictionaries)

- `Esets`: the eset names.
- `Textures`: `[{name, guid}]`. The file refers to textures by the GUID as a decimal string.
- `PtclBin`: BYML node type **0xA2** (binary with alignment: u32 size, u32 alignment 0x1000, then the data at the
  aligned offset).

### PtclBin = `BFFH` file (`Nintendo.Vfx3.ResourceModel.Core.Vfx3ResData`) **C**

- **Header:**
  - +0x08 u32 size;
  - +0x0c u32 alignment (0x1000);
  - +0x10 u32 first section header (0xa8);
  - +0x18 u32 section count (2);
  - +0x1c u32 offset of the type name (at 0x28).
- **Section headers** `BFSI` (0x28 bytes each): +0x04 u32 data offset, +0x08 u32 size, +0x18 name. The sections are
  `Default` (at 0x1000) and `StringPool` (NUL-terminated names).
- **Pointers** are u64 offsets from the PtclBin start (no relocation table needed for reading).
- **Arrays** are `{u64 ptr, u32 count, u32 stride}`. The stride is 8 for arrays of pointers, or the element size for
  inline arrays.

**Vfx3ResData** (start of `Default`):

| Offset | Field |
|---|---|
| +0x00 | ptr to the `VFX3` tag (followed by the first eset) |
| +0x08 | u32 4, u32 1, u32 2 (version? **I**) |
| +0x18, +0x20 | ptr to the source path (`D:/home/Project/Owl/.tmp/PreContent/…/<name>.bvres`) |
| +0x28 | u64 hash |
| +0x30 | emitter sets, inline, stride 0x68 |
| +0x60 | draw shader container (stride 0x40): one BNSH of VS+FS programs |
| +0x70 | compute shader container (stride 0x40): one BNSH of compute programs |
| +0x90 | static meshes, stride 0x38 |
| +0xa0 | stride 0x28, seen in some files, unknown |

**EmitterSetResData** (0x68):

- +0x00 name;
- +0x08 emitters (pointer array);
- +0x18 channels (pointer array);
- +0x28 a pointer array of 5 (unknown);
- +0x38 modules: always EmitterSetBasicSettings, EmitterSetBasicChannels, EmitterSetRandomness,
  BoundingSphereInfo, EmitterSetRenderSettings and EmitterSetVfx2UserData.

**EmitterResData:**

- +0x00 name;
- +0x08 channels;
- +0x18 / +0x28 pointer arrays (5 and 22 in Navi, unknown);
- +0x38 modules;
- +0x48 renderers;
- +0x58 / +0x60 / +0x68 unknown;
- +0x78 u32 CPU channel-storage size (0x970 for Navi's Glow emitters; the channel offsets reach it) **I**;
- +0x7c u32 emitter-instance channel size (0x80 = the `s11` storage buffer below) **I**;
- +0x80 u32 particle record stride (0x100; 0x110 to 0x140 elsewhere, matching docs/direct/pool-users.md) **I**.

**Module** (`ModuleBaseResData`, 0x38 and more for renderers):

| Offset | Field |
|---|---|
| +0x00 | `{ptr, n}` list of u64 type hashes |
| +0x10 | u64 type hash |
| +0x18 | u32 version |
| +0x1c | u32 type id (e.g. 0x02000002 Randomness, 0x020000c8 EmissionTimeBased, 0x0200012c Vfx2ParticleRenderer, 0x020007d0 LightRenderer) |
| +0x20 | ptr type name |
| +0x28 | ptr owner (the emitter's name) |

- A renderer continues with arrays that name:
  - the draw-shader variation (`_0`, `_1`);
  - the texture GUIDs with their samplers (`NnVfx3SamplerTexture1/2/4/5`);
  - the mesh GUID (`ParticleMesh`).
- ptcl.py lists these strings. Their exact fields are not decoded.

**Channel** (`ChannelResData`, 0x10 bytes plus an optional inline payload):

- u64 hash = **CityHash64 v1.1** of `"<owner>/<Module>/<Channel>"`. The game's hash is `cityhash64` (`f_80882590`).
  `vfx_channel_path_join` builds the path.
  - Matched in Navi: `PointLight/Randomness/RandomSeed`, `…/RandomType`, `…/FadeOut/FadeOutTime`,
    `…/FadeIn/FadeInTime`, `…/Vfx2Physics/Gravity`, `…/BasicChannels/Time`.
  - Most channel names are not plain strings in the executable. `ptcl.py --names <ids.txt> -v` tries a word list.
- u64 descriptor (bits from `SetupEvaluators`, `f_81337e80`):
  - bits 2-6: value type. 0 = float with 4-byte storage, 2 = float4 with 16-byte storage; 6 and 7 are others.
  - bits 7-26: byte offset into the emitter's channel storage.
  - bits 32-41: evaluator kind.
  - bits 42-63: argument; bits 45-60 index the evaluator data (`f_812c6650`).
- Inline payload: kind 0x0d carries a Float4 (Navi: 0.75, 0.95, 1, 0).
- Evaluator kinds by count over all files:

  | Kind | Count | Meaning |
  |---|---|---|
  | 0x31 | 3.6 M | **I**: unknown |
  | 0x30 | 3.1 M | **I**: unknown |
  | 0x1 | 2.4 M | **I**: constant? |
  | 0x6 | 0.89 M | **I**: unknown |
  | 0x14 | 0.39 M | **I**: default? |
  | 0x2 | 0.36 M | **I**: unknown |
  | 0xf, 0xd, 0x1b, … | fewer | **I**: unknown |

- The evaluator families come from the executable's `SetEvaluator` overloads **C**:
  - constant arrays of bool, int, float, Float2-4 and Float4x4;
  - key arrays (`FloatKey`, `Float4Key`, …) with 1-4 `string_view`s, which name the time inputs;
  - a value array with a float, int or bool array (**I**: random choice or weighted table);
  - a bare `string_view` (a native or expression function; `ExpressionCodeBinaryResData` and
    `expression::DefaultBackend` exist).
- **Where a constant's value is stored is not decoded yet.** The kind-1 records carry no payload, so the data is in an
  evaluator table reached through bits 45-60. This is the next step for any CPU evaluation.

**Shader container** (0x40):

- +0x00 ptr `BNSH`;
- +0x08 u32 size;
- +0x10 ptr to an array of name strings (decimal GUIDs);
- +0x20 ptr to an array of u64 hashes;
- +0x28 u32 count, one per variation.

The BNSH is the ordinary nn::gfx container (`tools/dump/bfsha.py` `Bnsh`), with a reflection per program:

- VS inputs: `NnVfx3VertexAttrPosition0/Uv0/Normal0/Tangent0/Binormal0`;
- uniform blocks: `NnVfx3ViewParam`, `NnVfx3EmitterInstanceNativeChannel`, `Env`, `Context`,
  `NnVfx3CustomShaderConstantBuffer3`;
- storage buffers: `NnVfx3ParticleChannel`, `NnVfx3ParticleContext`, `NnVfx3EmitterInstanceChannel`, `EnvObjData`,
  `ViewProjData`;
- samplers: `NnVfx3SamplerTexture0-5`, `NnVfx3SamplerDepthBufferTexture`, `cSkyInscatter`, `cGSysCubeEnvMap`,
  `sysCustomShaderTexture3DSampler0-3`.

`ptcl.py --extract DIR` writes each BNSH out.

**Static mesh** (0x38): GUID string, name (e.g. `Shape_Plane_Octagon_Low_Mesh_00`, 9 vertices, 24 u32 indices), and
vertex streams. Not fully decoded.

### Census (`ptcl.py --census romfs/Effect`, all 1,432 files parse) **C**

| Item | Count |
|---|---|
| Emitter sets | 6,888 |
| Emitters | 23,797 |
| Channels | 10,906,683 (about 460 per emitter) |
| Texture references | 19,513 |
| Shader containers | 2,854 (10 files have no draw container) |
| Shader variations | 49,261, matching work/assets/formats.md |
| Static meshes | 1,331 |

- **Renderers:**

  | Renderer | Count |
  |---|---|
  | Vfx2ParticleRenderer | 21,723 |
  | LightRenderer | 1,758 |
  | HistoricalStripe2Renderer | 184 |
  | VolumeRenderer | 68 |
  | RadialBlurRenderer | 48 |
  | HistoricalStripe1Renderer | 16 |

- **Modules on every emitter:** Randomness, BasicChannels, SimulationSettings, FadeIn/FadeOut,
  EmitterMatrixPerParticle, Acceleration, ParticleFollowType, CustomParticleChannels, EmitterTransform,
  ParticleLifetime, InitialVelocitySetting, Vfx2Physics, RandomMomentum, UserDefinedChannel.
- **Optional modules:**

  | Module | Emitters |
  |---|---|
  | EmissionTimeBased | 22,499 |
  | InheritEmitterVelocity | 21,235 |
  | EmitterShapePoint | 9,509 |
  | EmitterShapeCircleEvenlyDivided | 3,888 |
  | EmissionSettings | 2,468 |
  | GpuNoise | 2,004 |
  | EmitterShapeSphereVolume | 1,964 |
  | GlobalWind | 1,330 |
  | EmissionDistanceBased | 1,276 |
  | CurlNoise | 1,037 |
  | Spin | 963 |

  Rarer modules: WaterFlow, FluidInteraction, MagneticForce, Vfx2Random, Confetti, SimpleCollision, Accumulation,
  AttachParticlesOnCrowd and others. `ptcl.py --census` lists all 58.

## 2. Draw path (Sage capture) **C** unless marked

The particle draws are in the post chain (docs/graphics/post-chain.md): **pass 6** (half-res, `rt42` 960x540) and
**pass 11** (full-res, the scene colour). All are on the main list (lr 0x8007b0c8, kind 3).

| Draw | Program | VS / FS code keys | Navi variation | Target | Blend (Vk src/dst) | Depth | Count |
|---|---|---|---|---|---|---|---|
| 1344 | `b26602e2` | 376a150f / **85ee1d5a** | draw #1 (Glow_Outside) | half-res 960x540 | SRC_ALPHA / ONE (additive) | test on, write off | 24 indices |
| 1346 | `88d8dec2` | fe727cd0 / **12eee547** | draw #3 (Glow_Inside) | half-res | SRC_ALPHA / ONE_MINUS_SRC_ALPHA | test on, write off | 24 |
| 1355 | `93dc0d46` | 8988fc48 / 5df53670 | not Navi (Glow_Sphere_03_Fi + Noise_Abstract_FlowMap_00_Dst) | full-res | SRC_ALPHA / ONE | test on, write off | 4, non-indexed |
| 1357 | `3c7a05d5` | 376a150f / **a47e0f10** | draw #0 (Glow_Outside) | full-res | SRC_ALPHA / ONE | on / off | 24 |
| 1359 | `cdf1f603` | fe727cd0 / **45843d11** | draw #2 (Glow_Inside) | full-res | SRC_ALPHA / ONE_MINUS_SRC_ALPHA | on / off | 24 |

- All have cull none (0) except `93dc0d46` (2), and blend constant 0,0,0,1.
- **Mapping to the file:** the FS code keys (`sharcb.code_key` over the BNSH stage) equal variations 0-3 of
  `Dm_Npc_Navi` / `static` `Npc_Navi_Wait_0x`'s draw container. **C**
  - The VS keys differ from the file's (509f5bec, 453ea5f4). **I**: the VS goes through a runtime step (merged or
    patched shader) that changes the hashed bytes. Not checked.
- **Each Glow emitter draws twice**, once per pass, with a different FS variation each time. It is the same instance:
  the c14 address is the same. **I**: the renderer's `_0` / `_1` name the full-res and half-res variations.
- **Compute:** Navi's compute variations 1/2 (`755a777a`, shared code) are dispatched twice (the two Glow emitters).
  - Recorder: lr 0x80665580 (`vfx_compute_pass`).
  - Grid 1x1x1.
  - It writes `s8` = `0x68553000+0x4000`, while the draws read `s12` = `0x6854e200+0x4000`. **I**: double-buffered
    particle records, so a draw reads the previous compute output or the other buffer.
  - The PointLight emitter (LightRenderer, compute variation 0) is neither dispatched nor drawn. **I**: it feeds the
    light list.

### Vertex input

- **Instanced static mesh:**
  - stream 0: `a2` float3 position (format 0x22), stride 12;
  - stream 1: `a4` float2 uv (format 0x16), stride 8;
  - Navi's mesh is `Shape_Plane_Octagon_Low_Mesh_00`: 24 u32 indices, 9 vertices (stream sizes 108 and 72 bytes).
- **The draw call:** `vfx_mesh_draw_instanced` → `draw_elements_instanced(triangles, u32 indices, count, instances,
  base instance)`.
  - **I**: instances = the live particle count;
  - the drawlog does not print the instance count.
- **No per-particle vertex attributes:** the particle is read from the storage buffer by instance id. `93dc0d46` has
  no attributes at all (a 4-vertex primitive, **I**: a strip quad from the vertex id).

### Bindings (slots by the capture; names by reflection)

| Slot | Name | Contents |
|---|---|---|
| VS/FS c13 | `NnVfx3ViewParam` **I** | 528 B, per pass: the same for both emitters in a pass, different between half and full res. |
| VS/FS c14 | `NnVfx3EmitterInstanceNativeChannel` **I** | 464 B, per emitter, in the Vfx3 resource pool. |
| FS c12 | `Context` | The gsys camera block (`0x124ca0000` / `0x124c90000`, 0x3500 B; docs/graphics/blocks-camera.md). |
| FS c15 | `Env` | The gsys environment block (`0x124c80000`, 0x4240 B; blocks-environment.md). |
| VS s11, FS s11 | `NnVfx3EmitterInstanceChannel` | 0x80 B. Glow: +0x60 a float4 (0.593, 0.132, 0.151, 0.222), +0x70 1204.07 (**I**: emitter time). |
| VS s12 | `NnVfx3ParticleChannel` | 0x4000 B: the particle records, stride 0x100. |
| VS s15 | `NnVfx3ParticleContext` | 0x400 B. |

**c13 contents (`NnVfx3ViewParam`):**

| Offset | Contents |
|---|---|
| +0x00 | eye position (0.094, 101.97, -3.45) |
| +0x10 | view direction |
| +0x20 | near 0.1, far 25000, then the viewport as u32 (960, 540) |
| +0x30 | 1.57, fovy 0.8727 (50°), aspect 1.7778, 0.001 |
| +0x40 | view 3x4 |
| +0x80 | projection 4x4 |
| +0xc0 | view-projection 4x4 |
| +0x100 | inverse view 4x4 |
| +0x140, +0x180 | a second projection (**I**: the 1/±5 entries look like a light or ortho view) |
| +0x1c0 | the view rotation |

The FS reads all of it. Values are from `blk.py blocks2_sage b26602e2815daaa8 0x210`.

**c14 contents (`NnVfx3EmitterInstanceNativeChannel`):**

| Offset | Contents |
|---|---|
| +0x00, +0x40, +0x80 | three copies of the emitter matrix (3x4 + translation (0.554, 101.29, -0.148)) |
| +0xc0, +0x100 | two identity 4x4 matrices |
| +0x140..+0x1af | ones, except +0x16c = 1203.07 (**I**: emitter time) |
| +0x1c0 | (0.835, 0, 0.471) |

**Particle record (s12, stride 0x100), record 0:**

| Offset | Contents |
|---|---|
| +0x10..+0x3f | a 3x4 per-particle emitter matrix (EmitterMatrixPerParticle), translation (0.092, 100.2, 0.0005) |
| +0x80 / +0x90 / +0xa0 | velocity-like vectors, (0, 1e-6, 0) at +0xa0 |
| +0xc0 | scale (1, 1, 1) |
| +0xdc | 0.312 |
| +0xe0 | colour (0.862, 0.449, 0.942) |
| +0xf0 | 1.0 |
| +0xf4 | u32 0x10000000 |

- The other records hold the 0x6f fill of `vfx_attr_buffer_init`.
- **Caveat:** with the direct back end, the CPU setters' words reach the GPU as buffer clears
  (docs/direct/pool-users.md), and the compute writes are GPU-only. So `debug.blockdump` shows guest memory, not
  what the draw read.
- The +0x80/+0x90/+0xa0 vectors and one word in +0xf4..+0xfc are compute-written (pool-users.md).

### Textures

The textures are by sampler name, through the program's sampler dictionary (as for the other non-archive programs).

**Glow_Outside, half-res:**

| Slot | Texture | Details |
|---|---|---|
| VS +0x48 | `Noise_Gaussian_00_Fi` | |
| FS +0x40 | `Gradation_Ramp_Color_00_Fc` | 2x256, clamp |
| FS +0x50 | `Noise_Cloud_02_Fi` | |
| FS +0x58 | `Flare_Ghost_Noise_00_Fc` | |
| FS +0x80 | 256x256 format 0x29 | **I**: a system texture |
| FS +0x90 / +0x98 / +0xd8 | three 128x72x96 3D volumes | the volume fog / light froxels: `sysCustomShaderTexture3DSampler*` |
| FS +0xa8 | the 1920x1080 depth | `NnVfx3SamplerDepthBufferTexture`, soft particles |
| FS +0xe0 | a 4x4 dummy | |

Glow_Inside uses `Gradation_Ramp_Color_01_Fc` and fewer textures. All the texture names are in the Navi file's
`Textures` list.

### Half-res composite **I**

- `render_buffer_color` 3 writes the downsampled scene into image #2092 (960x540 RGBA16F).
- The half-res particles blend into a 960x540 target (rt42). It is probably the same image; the target image is not
  printed.
- dof_mipmap writes RGB at 960x540.
- `dof_final` samples **image #2092** (id 2481) and alpha-blends it over the full-res scene.
- So the half-res particles reach the screen through the DOF final composite. To confirm, log the rt42 / rt47
  colour images.

### Kokiri (only listed)

Draws that bind `u0.13`:

- k2 jobs at 1920x1080, rt0: 7 draws (`7eba43f8`, `8c51d220`, `56a351bf`, `2e56722b`, `c13bf5fa`, `6e8edac7`,
  `8eb68d09`), inside the scene lists;
- 960x540 passes rt35/37/39: `f4ac85cb`, `51b6efd7`, `8aeb6b45`, `7732511a`, `394056a4`, `1711a399` x2,
  `62de72a3` x2;
- half-res rt50: `eb5d8904`, `3bc546b9`, and Navi's `b26602e2` / `88d8dec2`;
- full-res rt60: Navi's two, `93dc0d46`, `325574c7`, `25c55a26`, `a4c901de`, `2cf0528d`;
- 4 dispatches of `755a777a` (Navi plus one more emitter pair, **I**).

Not identified against files yet. A code-key index over all Effect BNSH would do it; the pure Python FNV is slow.

## 3. Simulation

- **CPU:**
  - `vfx_calc_job` (`0x8007f340`) calls each system's calc (vtable +0xd8) with a **float step in s0** from the job
    runner.
  - Per emitter: `vfx_emitter_calc` → `vfx_particle_init_callbacks` (emission: new particles' setters write the
    records).
  - **C** for the call chain; **I**: s0 is the frame step.
- **GPU:** `vfx_compute_pass` records one dispatch per GPU emitter (`vfx_compute_2x1`), on the compute container's
  program. It updates every live record in place. **C**
- **Time is a float accumulator, not a frame count:** the Glow emitters' time is 1203.07 in c14 and 1204.07 in s11 at
  present 1500 (frames, **I**). The step is not exactly 1 per present. The calc job runs on the frame's step, so
  frame pacing changes particle ages.
- **History:**
  - Closed form at time t, given birth time, lifespan and seed (**I**, standard for Vfx3 key-curve channels): colour,
    alpha and scale curves over `ParticleNormalizedTime`, fades, and constant gravity or acceleration.
  - Needs integration history: Vfx2Physics with drag, CurlNoise / GpuNoise, GlobalWind, WaterFlow,
    FluidInteraction, MagneticForce, Convergence, collision, ParticleFollowType with a moving emitter,
    InheritEmitterVelocity, EmissionDistanceBased (emitter path), and the historical stripe renderers (trail
    history).
- **Randomness** (`vfx_random_property_init`, read this slice) **C**:
  - The system TinyMT (`[ctx]+8`) is seeded once with **0x12345678** at `vfx3_pools_create`.
  - Each Randomness module sets its seed from the channel `RandomType`:
    - **0**: a u32 drawn from the system TinyMT. Order-dependent: every earlier creation in the session shifts it.
    - **1**: the parent's seed (`[[ctx+0x18]+0x3b4]`, **I**: the emitter set's).
    - **2**: the channel `RandomSeed`.
  - The seed is stored at +0x38, and a TinyMT at +0x40 is initialised from it (`vfx_random_seed`), then handed to
    `f_812620a0`.
  - The eset has its own EmitterSetRandomness.
  - Per-particle randoms: **I**, drawn from the emitter's TinyMT at emission (CPU), and in the compute shader from
    particle index and seed.
- **For a deterministic "emitter at t = N frames with seed S":**
  1. the emitter's resolved channel values (evaluator decode: the open item);
  2. the emission schedule (EmissionTimeBased start frame, duration and rate) and the lifespan, to list the live
     particles and their birth frames;
  3. the emitter's TinyMT seeded with S, drawn in the game's order per emitted particle;
  4. a fixed step of 1.0 per frame;
  5. for history-dependent modules, running the compute program N times (or a CPU port of it);
  6. the emitter matrix (c14) and the view block (c13).

  The alternative for a still: replay one captured frame's GPU particle buffer. That needs a capture of the
  GPU-written buffer (a readback after `vfx_compute_pass`), which blockdump cannot do today.

## 4. Navi

- **ELink2 user `Npc_Navi`** names these esets:
  - **`Npc_Navi_Wait_00`** (static) and **`Npc_Navi_Wait_01`** (Dm_Npc_Navi): the idle glow. Same layout: emitters
    PointLight (LightRenderer), Glow_Outside, Glow_Inside (Vfx2ParticleRenderer, octagon mesh, GPU compute).
  - **`Npc_Navi_Trail_00/01`** (static): the trail, emitters `FairyDust_NotFollow_00` / `FairyDust_Follow_00`, texture
    `Glow_Sphere_03_Fi` with Perlin noise. Record stride 0x120.
  - Talk_00/01, LockOn_*, Attention_* (all static), and demo variants in Dm_Kokiri_0030 and Dm_TimeTemple_*.
- **The Sage capture draws Wait's Glow_Outside / Glow_Inside** (four draws, above). It is the first test case.
  - Material: an additive outer glow, an alpha-blended inner core, a ramp texture for colour, and noise for shape.
  - One live particle each.
  - The world position is in the record's matrix and c14.

## Not done / next

- **Evaluator data:**
  - where kind-1 constants and the curve/random tables live (follow `f_812c6650` and the kind handlers
    `f_813569f0`…`f_8133b240` in `f_81337e80`);
  - names for the channel hashes: a word list from the shader reflection and the module code, or the CPU's lookups.
- The renderer module's fields: blend state, draw path (half/full res), shader variation and texture slots as data.
- The VS code-key mismatch.
- The c14 +0x140..+0x1c0 meaning.
- The ParticleContext (s15) layout.
- Kokiri's other particle programs → files (an FS code-key index over all Effect BNSH).
- The rt42 / rt47 images (confirm the half-res composite).
- What the job runner passes as the step.
