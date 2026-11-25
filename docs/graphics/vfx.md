# VFX (NintendoWare Vfx3 particles)

State: 2026-11-25, slice 11 (CPU emission, record allocation, live list and the TinyMT draw order: section 3a;
channel names from the executable; Navi's sparkle program 375 and compute 274: section 7); slice 10 (the channel hash
is FarmHash64, the render-state channels located in the files, DrawPass values and the `_1` rule); slice 9: variation index as data, the render-state decoding, Kokiri's programs
matched; earlier: channel values, the Glow programs decompiled, the record layout. **C** = confirmed (read in the game code, the files or a capture), **I** = inferred.
Captures: `work/oot/runs/blocks2_sage`, `blocks2_kokiri` (present 1500, drawlog + blockdump). Tool:
`tools/dump/ptcl.py`.

## Summary for an implementer

- The effects are **Vfx3 "ResourceModel" files**, not the classic VFXB/ptcl layout. An emitter is a list of
  **modules** (Randomness, EmissionTimeBased, ParticleLifetime, Vfx2Physics, ...) whose parameters are **channels**
  addressed by `FarmHash64("<emitter>/<Module>/<Channel>")` (equal to CityHash64 up to 32 bytes). **Every channel in every file is a constant** (10.9 M of
  10.9 M; kinds < 0x33), and ptcl.py prints its value. **C**
- **Curves, randoms and colours are baked into the shader code** as literals (Navi: the pulse `0.975 - 0.025 cos`,
  the noise scroll 0.02 / 0.01 and scale 0.2, the inner colours 0.65 / 0.6196 / 0.9 / 0.7 are all VS/FS constants and
  also channel values). So the CPU does not need to evaluate anything to draw: the programs are self-contained. **C**
- A drawn emitter is a **GPU emitter**:
  - a compute program (from the file's compute BNSH) advances the particle records in a storage buffer;
  - a VS/FS pair from the file's draw BNSH draws one **instanced** mesh (a quad, or a static mesh from the file) per
    particle, pulling the particle from the storage buffer;
  - two uniform blocks: the per-pass view block (c13) and the per-emitter instance block (c14). **C** from the Sage
    capture.
- Textures are not embedded: the file names them by GUID, and the images are the normal `Tex/` textures. **C**
- **The first test case is in the Sage capture: Navi's `Npc_Navi_Wait_0x`** (emitters Glow_Outside and Glow_Inside).
  The FS code keys of all four of its draws match the file's variations. **C**
- **A still frame needs the particle records:** for the glow one record per emitter, all of it known (section 5). The
  VS reads only +0x80 (position), +0xc0 (scale), +0xd0 (rotation), +0xdc..+0xe0 (randoms), +0xec (birth time) and +0xf4
  (life) of the record. Section 5 has the recipe and the expected numbers.
- **Emission is simple to reproduce** (section 3a): EmissionTimeBased's interval/rate schedule on the emitter time,
  records taken in ring order (0, 1, 2, … reusing dead ones), the live list = the ring from the oldest live slot to the
  newest, and a fixed per-module order of TinyMT draws. Navi's Glow and sparkle emit **one endless particle at t = 0**
  into record 0.
- **Navi's sparkle** (the Sage draw 1355, `Npc_Navi_Trail_00/FairyDust_Follow_00`, variation 375): one camera-facing
  quad with procedural twinkling stars in screen space (section 7). Compute 274 is the 0x120-stride twin of compute 6.
- Decompiled programs (IR prints): `work/handover/vfx_ir/` (`static_s_<variation>_<stage>.ir.c`), made with
  `work/handover/tools/stagetool.cpp` (meshtool's twin for VS/FS/CS).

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

- A renderer (`Vfx2ParticleRenderer`) continues with three tables at +0x30 / +0x50 / +0x70, each `{u64 names, u64
  values, u64 hashes, u32 n, u32 8}` **C** (ptcl.py prints them):
  - variations: names `_0`, `_1`, values u64 (not the container's keys; **I**: `_0` full-res, `_1` half-res);
  - textures: sampler name -> texture GUID string. Glow_Outside: Texture1 `Gradation_Ramp_Color_00_Fc`, Texture2
    `Noise_Gaussian_00_Fi` (the VS's), Texture4 `Noise_Cloud_02_Fi`, Texture5 `Flare_Ghost_Noise_00_Fc`. Glow_Inside:
    Texture1 `Gradation_Ramp_Color_01_Fc`, Texture2 `Noise_Gaussian_00_Fi`;
  - mesh: `ParticleMesh` -> the static mesh's GUID (`11920691279083616538`, the octagon).
  - +0x00 `{ptr, n=30}`: sorted u64 sub-module type hashes.
- **Variation values -> shader index** **C**: a variation's value is a key of the file's draw container: the container's
  name strings are these u64s in decimal (sorted as strings), and the container's **+0x18 is a u32 array, per key, of
  the BNSH variation index**. Navi Wait_00 (static): Glow_Outside `_0` 66498601d57eaf8a -> key 1715 -> **378**, `_1`
  debbc43eefe8c1b2 -> 750 -> **379**; Glow_Inside `_0` 19d418a00b22e96f -> **380**, `_1` 72bff52126c6e02c -> **381**.
  The emitter's own +0x58/+0x60/+0x68 table (one entry `_0`) is the same for the compute container. `ptcl.py` prints
  `draw _0: draw variation N` per renderer and `compute: variation N` per emitter, `--keys` adds the code keys.
- **Blend, depth and cull come from renderer channels** (section 2, "Render state"), ordinary channels of the
  emitter's main list (slice 10).

**Channel** (`ChannelResData`, 0x10 bytes plus an optional inline payload):

- u64 hash = **FarmHash64** (`farmhashxo::Hash64`) of `"<owner>/<Module>/<Channel>"`. The game's hash is `cityhash64`
  (`f_80882590`, label kept). It equals CityHash64 v1.1 only up to 32 bytes; 33-64 and 65-96 bytes use farmhashxo's
  H32 forms (read in the game's code), 97-256 farmhashna (checked against the >96-byte
  `ParticleRotationEulerAngles` channel hashes). `ptcl.py`'s `cityhash64()` implements all of it up to 256 bytes **C**.
  `vfx_channel_path_join` builds the path.
- **Names (slice 11):** every identifier string of the executable (80 k) x the emitter's module and renderer types,
  hashed with FarmHash64, names **about 60 channels per emitter** (Navi's Glow: 60 of 524): every module parameter
  the CPU looks up by string (`EmissionTimeBased/EmissionInterval`, `ParticleLifetime/IsInfiniteLifespanEnabled`,
  `RenderSettings/BlendType`, ...) and the record / instance layouts (`BasicChannels/ParticleBirthTime`,
  `Randomness/ParticleRandomValueX`, ...). Table in section 3a. The rest (about 90 %) are read only by the shaders
  (by offset) and their names are not shipped. `ptcl.py --names <list> -v` prints them; the list is made by
  `work/handover/tools/vfx_channel_names.py --list <files>` (exe strings, so not in the repo). **C**
  - Earlier (slices 6-9) only 11 of Navi's 1,136 hashes matched: the brute force hashed paths over 32 bytes with
    CityHash64, which is wrong there (`vfx_names.c` still is).
  - The expression-function names in the string pool give module / channel words for the evaluator authoring
    (`<emitter>ParticleScaleBasicParticleScaleAnimationValueAnimationFunction`, `…Color0ColorAnimationFunction`,
    `…EmissionTimeBasedEmissionRateAnimationFunction`), but `"<emitter>/ParticleScaleBasic/ParticleScaleAnimationValue"`
    matches no channel. **C**
- u64 descriptor (read in `vfx_attr_channel_defaults` `f_81337e80`, from `vfx_attr_buffer_init`) **C**:
  - bits 0-1: 1 on every Glow channel (**I**: the storage class);
  - bits 2-6: value type: 0 float, 1 float2 (8-byte slot), 2 float3 (16-byte slot), 3 float4, 6 int, 7 bool
    (the code maps 5/6/7 to internal 4/5/6);
  - bits 7-26: byte offset into the emitter's channel storage;
  - bits 32-41: kind;
  - bits 45-60: a signed int16 or an index into `vfx_const_table` (`f_812c6650`, 171 floats at 0x83e7aaf8: -0.9 ..
    -0.0001, 0.0001 .. 0.009, 0.01 .. 0.99 in 0.01 steps with 0.025 and 0.075, 0.999, 0.9999, 1.01 .. 1.1, 1.2 .. 1.9,
    2.5, 3.6).
- Payload (+0x10): an f32, a u32, or 2/3/4 inline floats, by kind.
- **Kinds** (`vfx_attr_channel_defaults`, `vfx_channel_float3_const` `f_812c6030`) **C**. "int" = the int16 in bits
  45-60 as a float, "table" = `vfx_const_table[bits 45-60]`, "f32" = the payload float; the scalar is splatted into the
  components the mask names, the rest are 0:

| Kind | Value |
|---|---|
| 0x0 / 0x1 / 0x2 | float: f32 / int / table |
| 0x3 | float2 inline |
| 0x4-0x6 / 0x7-0x9 / 0xa-0xc | float2 int / table / f32, masks x, y, xy |
| 0xd | float3 inline |
| 0xe-0x14 / 0x15-0x1b / 0x1c-0x22 | float3 int / table / f32, masks x, y, z, xy, yz, xz, xyz |
| 0x23 | float4 inline |
| 0x24-0x28 | float4 int, masks x, y, z, w, xyzw |
| 0x29-0x2d | float4 f32, masks **w, x, y, z, xyzw** (the order the code gives; 0x29 puts the value in w) |
| 0x2f / 0x30 | int: payload u32 / unsigned bits 45-60 |
| 0x31 | bool: bits 45-60 != 0 |
| 0x32 | 24 zero bytes (internal type 0x98) |
| 0x33-0x7c | per-kind handlers (`f_813581e0`, `f_8134b500`, `f_8133a2b0`, `f_813396d0`, ...): **never used by a file** |

- Counts over all files: 0x31 3.6 M, 0x30 3.1 M, 0x1 2.4 M, 0x6 0.89 M, 0x14 0.39 M, 0x2 0.36 M, ...: all < 0x33.
- The evaluator families come from the executable's `SetEvaluator` overloads **C**:
  - constant arrays of bool, int, float, Float2-4 and Float4x4;
  - key arrays (`FloatKey`, `Float4Key`, …) with 1-4 `string_view`s, which name the time inputs;
  - a value array with a float, int or bool array (**I**: random choice or weighted table);
  - a bare `string_view` (a native or expression function; `ExpressionCodeBinaryResData` and
    `expression::DefaultBackend` exist).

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
| 1355 | `93dc0d46` | 8988fc48 / 5df53670 | Navi's trail: static `Npc_Navi_Trail_00/FairyDust_Follow_00` `_0` (variation 375; slice 9) | full-res | SRC_ALPHA / ONE | test on, write off | 4, non-indexed |
| 1357 | `3c7a05d5` | 376a150f / **a47e0f10** | draw #0 (Glow_Outside) | full-res | SRC_ALPHA / ONE | on / off | 24 |
| 1359 | `cdf1f603` | fe727cd0 / **45843d11** | draw #2 (Glow_Inside) | full-res | SRC_ALPHA / ONE_MINUS_SRC_ALPHA | on / off | 24 |

- All have cull none (0) except `93dc0d46` (2), and blend constant 0,0,0,1.
- **Mapping to the file:** the game draws **`static`'s `Npc_Navi_Wait_00`**: static's one draw container (all its
  esets share it) has, at **variations 378 / 379 / 380 / 381**, exactly the captured VS **and** FS keys (378: 376a150f /
  a47e0f10 = Glow_Outside full-res, 379: 376a150f / 85ee1d5a = Glow_Outside half-res, 380: fe727cd0 / 45843d11 =
  Glow_Inside full-res, 381: fe727cd0 / 12eee547 = Glow_Inside half-res). The compute is static's compute container
  (code 755a777a, shared by ~150 variations). **C**
  - **The VS-key mismatch is explained:** the earlier match was against `Dm_Npc_Navi`'s own copy (`Npc_Navi_Wait_01`,
    variations 0-3), whose FS code is byte-identical but whose VS (509f5bec, 453ea5f4) is not. The VS bakes the emitter's
    constants as literals (section 5) and the two esets differ in at least one. No runtime patching. **C**
  - The link is data (slice 9): renderer `_0`/`_1` value -> container key -> container +0x18 index (section 1). **C**
- **Each Glow emitter draws twice**, once per pass, with a different FS variation each time. It is the same instance:
  the c14 address is the same. `_0` = 378/380 drew at full res (rt 50/60), `_1` = 379/381 at half res. **C** for Navi.
  Across Kokiri (below) `_0` is the emitter's main pass (full-res rt 60, the scene list rt 0, or the 960x540 rt 35/39
  passes) and `_1` a second pass of the same instance (half-res rt 50, the 128x128 rt 4 for the sky cloud, a blend-off
  depth-writing scene draw for the falling leaves). **C** (slice 10): the main pass is the channel `DrawPass/DrawPass`
  (`vfx_renderer_res_base_init` keeps it at +0x38); the second-pass rule is in "DrawPass values" below.

### Render state **C** (the code and, since slice 10, where the values sit in the file)

`vfx_particle_renderer_res_init` (`f_8128e0c0`, RendererModuleVfx2ParticleResource; HistoricalStripe1/2 and
StripeConnection have the same code) reads these channels through the renderer's channel lookup (vfunc +0x40 int,
+0x48 bool: `"<prefix>/<path>"`, prefix from vfunc +0x2b8, found through the emitter's vfunc +0x210/+0x218) and builds
three nn::gfx state objects the draw binds (`f_802fd650`: blend, then depth/stencil, then polygon):

| Channel | Becomes |
|---|---|
| `RenderSettings/IsZBufferTestEnabled`, `IsZBufferWriteEnabled` (bool) | depth test / write enable |
| `RenderSettings/ZBufferTestPassType` (int) | compare: 0 never, 1 always, 2 equal, 3 not-equal, 4 less, 5 less-equal, 6 greater, 7 greater-equal (byte table 0x0604030105020700) |
| `RenderSettings/IsBlendEnabled` (bool) | blend enable |
| `RenderSettings/BlendType` (int) | 0 normal (SRC_ALPHA, 1-SRC_ALPHA; alpha ONE, 1-SRC_ALPHA), 1 additive (SRC_ALPHA, ONE; alpha ONE, ONE), 2 subtractive (as 1 with REVERSE_SUBTRACT), 3 multiply (ZERO, SRC_COLOR), 4 screen (1-DST_COLOR, ONE), 5 premultiplied (ONE, 1-SRC_ALPHA) |
| `DisplaySurfaceType/DisplaySurfaceType` (int) | cull: 0 none, 1 back (front faces drawn), 2 front |
| `DrawPass/DrawPass` (int, base init) | +0x38 of the renderer resource: the pass (table below) **C** |
| `ParticleRenderingEnabled/IsParticleRenderingEnabled` | checked by the init |

Factors are Vulkan/nn::gfx numbering (they coincide). The captures fit: Glow_Outside, FairyDust, Dust, Env_Fog
Single_Smoke = type 1; Glow_Inside, fish, insects, fog, sky cloud = type 0; every particle draw has depth test on and
write off; cull 0 or 2 (Vk BACK) only, i.e. DisplaySurfaceType 0 or 1. `ptcl.py` holds the maps (`BLEND_TYPES`,
`Z_TEST_PASS`, `DISPLAY_SURFACE_CULL`).

**Where the values are in the file (slice 10) C.** They are ordinary channels of the emitter's main list (+0x08),
hashed as `"<emitter>/<renderer type>/<path>"`, e.g. `"Glow_Outside/Vfx2ParticleRenderer/RenderSettings/BlendType"`:
the renderer's lookup (`f_812557a0`) prefixes the type name at its ResData +0x20, the emitter's (`f_8126a6a0`) its
name. The earlier search failed because these paths are longer than 32 bytes, where the game's hash is not CityHash64
(see section 1: it is FarmHash64). `ptcl.py`'s `render_state()` reads them; the dump prints a `state:` line per
Vfx2Particle / HistoricalStripe1/2 renderer. Checks: every renderer in static decodes (no unknown values); Navi's
Glow_Outside = additive, Glow_Inside = normal, both depth test LESS_OR_EQUAL without write, cull none, DrawPass 28,
which is what the captures show.

### DrawPass values and the `_1` variation **C**

Read in gsys's VfxSystemCallback (vtable 0x84b3ffb8: `f_80559ea0`, `f_80559f70`, `f_8003bf90`, `f_8002e240`,
`f_80105170`). `_0` is drawn in the pass the DrawPass value selects. `_1` is drawn only for some values:

| DrawPass | `_0` drawn in | `_1` drawn in |
|---|---|---|
| 1 | scene translucent (rt 0) | - |
| 5 | sky cloud, 960x540 (rt 37) | 128x128 env cube map (rt 4), unless `NSurface/DisableCubeMapDraw` |
| 7 | after DOF, full res (rt 50/60); switches to 6 (before DOF) past `dof_dist + NSurface/AfterDofAutoSwitchDist` | - |
| 12, 13 | opaque / alpha-test scene colour pass (rt 0), depth write forced off (`f_80105ec0`) | the depth pass, keeping `IsZBufferWriteEnabled` |
| 21 | as 22 (960x540 fog prepass, rt 35) | half-res particle pass (rt 42/50) |
| 22 | 960x540 fog prepass (rt 35) | - |
| 26 | as 1 (scene translucent) | half-res particle pass |
| 28 | as 7 (after DOF) | half-res particle pass |

`ptcl.py` has the names as `DRAW_PASS_NAMES`. Values 3 (mid fog, half) and 6 (before DOF) are named from the code
paths; no file sample was checked for them.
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
| VS s11, FS s11 (Glow_Inside: s9) | `NnVfx3EmitterInstanceChannel` | 0x80 B. +0x70 the emitter time (1204.07), read by VS and FS. +0x60 a float4 (Outside 0.593, 0.132, 0.151, 0.222; Inside 0.920, 0.092, 0.492, 0.538; **I**: per-emitter randoms; the Glow VS does not read it). |
| VS s12 (Glow_Inside: s10) | `NnVfx3ParticleChannel` | 0x4000 B: the particle records, stride 0x100 (64 records). Glow_Inside's buffer is 0x68553000. |
| VS s15 | `NnVfx3ParticleContext` | 0x400 B: **the live list**: u32 record index at `instance_id * 16` (**C** from the VS; captured as zeros, i.e. instance 0 -> record 0). |

Storage slots by the code: the VS reads storage descriptors at c0+0x110+16·slot (0x1c0 = s11, 0x1d0 = s12, 0x200 = s15;
Glow_Inside's VS 0x1a0 / 0x1b0 / 0x200). **C**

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
| +0x140 | float3 scale multiplier A (1, 1, 1); +0x14c **time offset 1.0**: age = s11.t - c14[+0x14c] - birth |
| +0x160 | float3 scale multiplier B (1, 1, 1); +0x16c 1203.07 (= s11.t - 1; not read by the Glow programs) |
| +0x170 | colour multiplier rgba (1, 1, 1, 1): the VS passes (r, g, b, a·0.2) to the FS |
| +0x1a0, +0x1a4 | alpha multipliers (1, 1) |
| +0x1c0 | (0.835, 0, 0.471), not read by the Glow VS |

The Glow VS reads c14 +0x00..+0x3b (the matrix: world = p.x·M[0..2] + p.y·M[4..6] + p.z·M[8..10] + M[12..14]),
+0x140..+0x14c, +0x160..+0x168, +0x170..+0x17c, +0x1a0, +0x1a4; the FS +0x14c. Both Glow emitters' c14 hold the same
values (Outside 0x68552400, Inside 0x68557200). **C**

**Particle record (s12, stride 0x100)**: layout from the Glow VS and the compute program **C**; values = record 0:

| Offset | Field | Glow_Outside | Glow_Inside |
|---|---|---|---|
| +0x10..+0x3f | 3x4 emitter matrix at birth (EmitterMatrixPerParticle; translation (0.092, 100.2, 0.0005)); not read by the Glow programs (they follow the emitter: c14) | | |
| +0x80 | float3 position (emitter-local) | 0 | 0 |
| +0x90 | float3 velocity | 0 | 0 |
| +0xa0 | float3 `ParticlePositionDelta`: the last step's move (compute; section 7 has the exact rule) | (0, 1e-6, 0) | (0, 1e-6, 0) |
| +0xc0 | float3 scale | (1, 1, 1) | (0.2, 0.2, 0.2) |
| +0xd0 | float3 rotation, radians (Euler, x y z) | 0 | 0 |
| +0xdc | f32 random (noise phase x) | 0.312305 | 0.763928 |
| +0xe0 | f32 random (noise phase y); +0xe4, +0xe8 more randoms | 0.862385, 0.448613, 0.941937 | 0.663031, 0.139968, 0.717298 |
| +0xec | f32 birth time (emitter time); < 0 = dead | 0 | 0 |
| +0xf0 | f32 `RandomMomentum/RandomMomentum`: the velocity scale (compute) | 1 | 1 |
| +0xf4 | s32 lifespan in frames (0x10000000 = endless) | 0x10000000 | 0x10000000 |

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
- Slice 2: still **I**. The drawlog's "rt N" is a target-set number (rt 41 = render_buffer_color, rt 42 = both
  half-res particle draws, rt 47 = dof_mipmap, rt 48 = dof_final, rt 50 = the full-res particles); it prints the image
  only for sampled textures, so #2092 appears only at dof_final (as its texture). The particle VS/FS write one colour
  and the FS's alpha is the glow alpha, so additive Glow_Outside raises the target's alpha by a·a (SRC_ALPHA on alpha
  too, unless the blend state splits it), which dof_final then uses as its blend weight. Needs a log of the colour
  attachments per rt to close.

### Kokiri: every particle program matched (slice 9) **C**

By VS **and** FS code key (`ptcl.py <file> --keys`, run over the 543 files that hold a captured texture, 47 s on 16
processes). File / eset / emitter, variation (`vN` = BNSH index), state from the capture (Vk blend src/dst, cull):

| Program | Pass | Emitter | Var | Blend, cull |
|---|---|---|---|---|
| `7eba43f8` | rt 0 | static `Env_LeafFall_Ply_00/LeafMain_Green_Copy2` (also `_Ply_01/LeafMain_Brown` v265, same code) | `_1` v263 | blend off, cull 0, **depth write on** |
| `8c51d220` (gated) | rt 0 | static `Env_LeafFall_Ply_00/LeafMain_Green_Copy2` | `_0` v262 | blend off, cull 0 |
| `56a351bf` / `eb5d8904` | rt 0 / half rt 50 | `EftLoc_Animal_KokiriForest_FishMigration_00/Fish` | `_0` v0 / `_1` v1 | 6/7, cull 2 |
| `2e56722b` / `3bc546b9` | rt 0 / half rt 50 | `EftLoc_Animal_KokiriForest_FishMigration_01/Fish` | `_0` v0 / `_1` v1 | 6/7, cull 2 |
| `c13bf5fa` | rt 0 | static `Env_KokiriForest_Insect_OutdoorOnly/Env_KokiriInsect_C_Glow` | `_0` v256 | 6/7, cull 0 |
| `6e8edac7` | rt 0 | static `…Insect_OutdoorOnly/Env_KokiriInsect_C` (mesh `Mt_Body_Animal_KokiriForest_Insect_C`, 720 indices) | `_0` v257 | 6/7, cull 2 |
| `8eb68d09` | rt 0 | static `…Insect_OutdoorOnly/Env_KokiriInsect` | `_0` v258 | 6/7, cull 2 |
| `f4ac85cb` | rt 35 960x540 | `Animal_Kokiri_Insect_C`: `Anml_KokiriInsectC_Move_00/Glow` | `_0` v0 | 6/7, cull 0 |
| `51b6efd7` | rt 35 | `Animal_Kokiri_Insect_D`: `Anml_KokiriInsectD_Move_00/Glow` | `_0` v1 | 6/7, cull 0 |
| `8aeb6b45` | rt 35 | static `Env_Fog_Kokiri_00/Single_Smoke` | `_0` v236 | 6/1, cull 2 |
| `7732511a` / `9664d94c` | rt 37 960x540 / rt 4 128x128 | static `Env_CloudSetSky_01/FarCloud` | `_0` v161 / `_1` v162 | 6/7, cull 2 |
| `394056a4` | rt 39 960x540 | `EftLoc_KokiriForest_MidFog_05`: `Env_KokiriForest_Fog_Mid_05/Single_Smoke_L_Front_06` | `_0` v0 | 6/7, cull 2 |
| `1711a399` x2 | rt 39 | `…MidFog_05`: `Single_Smoke_L_Front_04` (v2) and `_05` (v1), same code | `_0` | 6/7, cull 2 |
| `62de72a3` x2 | rt 39 | `EftLoc_KokiriForest_MidFog_04`: `Single_Smoke_L_Front_04` (v0), `_05` (v1) | `_0` | 6/7, cull 2 |
| `93dc0d46` | full rt 60 | static **`Npc_Navi_Trail_00/FairyDust_Follow_00`** (also the Sage capture's draw 1355) | `_0` v375 | 6/1, cull 2 |
| `325574c7` | rt 60 | static `Env_Dust_Outside_01/DustCamFront_Large` | `_0` v206 | 6/1, cull 2 |
| `25c55a26` | rt 60 | static `Env_Dust_00/Dust_Near_01` (same code in `Env_Dust_OutsideGanonCastle_00`, `Env_Dust_Outside_Hyrle_00`) | `_0` v194 | 6/1, cull 2 |
| `a4c901de` | rt 60 | static `Env_Dust_Outside_Hyrle_00/Dust_Near_00` | `_0` v209 | 6/1, cull 2 |
| `2cf0528d` | rt 60 | static `Env_Dust_Outside_Hyrle_00/DustCamFront_Large` | `_0` v212 | 6/1, cull 2 |

Plus Navi's Wait_00 four (section 2). Where two emitters share code (Dust_Near_01 in three esets, Front_04/05) the
c14/s12 contents tell them apart, not the code. **I**: the daytime Kokiri frame draws the falling leaves, two fish
schools, the forest insects (static Env set and the two Animal_Kokiri files), the Kokiri fog (static and MidFog_04/05),
the sky's far cloud, the outdoor dust and Navi (glow + trail).

## 3. Simulation

- **CPU:**
  - `vfx_calc_job` (`0x8007f340`) calls each system's calc (vtable +0xd8) with a **float step in s0** from the job
    runner.
  - Per emitter: `vfx_emitter_calc` → `vfx_particle_init_callbacks` (emission: new particles' setters write the
    records).
  - **C** for the call chain; **I**: s0 is the frame step.
- **GPU:** `vfx_compute_pass` records one dispatch per GPU emitter (`vfx_compute_2x1`), on the compute container's
  program. It updates every live record in place. **C**
- **Emission, record allocation, the live list and death:** section 3a (slice 11).
- **The compute program `755a777a` (static compute variation 6, decompiled)** **C** for the code, **I** for the
  meaning of the global words:
  - one thread per record: index = workgroup·64 + local id; record = storage 0 + index·0x100;
  - reads two words at a GPU address from c0+0xc0 plus the program's c1 offset: **t** at the address, **step** at
    address - 16. **I** (compute 274, section 7, reads the same pair at literal offsets of the c14 block): c14 +0x16c
    (1203.07 = s11.t - 1, the time at the start of the frame) and c14 +0x15c (1);
  - dead (no write) if birth (+0xec) < 0, or t < birth, or t - birth >= lifespan (+0xf4 as float);
  - otherwise: position (+0x80) += velocity (+0x90) · (+0xf0 · step); velocity written back unchanged (no forces in
    this variation); +0xf4 rewritten as int(lifespan); +0xa0 = `ParticlePositionDelta`, the step's move (the rule,
    with its 1e-6 fallbacks, in section 7's compute 274, which is this program for the 0x120 stride).
  - So with velocity 0 (the Glow) the record never changes after emission: a closed form is exact.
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

## 3a. Emission on the CPU (slice 11) **C** unless marked

Read in `vfx_emitter_calc` (`f_8125f0e0`), `vfx_particle_init_callbacks` (`f_812618c0`), the module vtables and
`f_8125b9c0` (`vfx_emitter_create`). Field names are emitter-instance offsets (`e+…`).

### Channel names: the modules' own lookups

The modules look their parameters up by name: `"<emitter>/<Module>/<Channel>"`, FarmHash64. With the slice-10 hash,
**every identifier the executable holds** (80 k strings) **x the emitter's module types** names about 60 channels per
emitter: all the module parameters the CPU reads (the rest are shader-only). Navi's three emitters, for example:

| Channel (Glow_Outside / Glow_Inside / FairyDust_Follow_00) | Value |
|---|---|
| `EmissionTimeBased/StartFrame`, `EmissionDuration`, `EmissionInterval`, `RandomEmissionInterval` (int) | 0, 1, **1**, 0 / same / 0, 1, **10**, 0 |
| `EmissionTimeBased/EmissionRate`, `EmissionRateRandom` (float) | 1, 0 (all three) |
| `EmissionTimeBased/IsOneTimeEnabled` | true (all three) |
| `ParticleLifetime/IsInfiniteLifespanEnabled`; `ParticleLifespan` (particle channel, int); `LifespanRandom` | true; 100 / 100 / 60; 0 / 0 / 20 |
| `Randomness/RandomType`, `RandomSeed` | 0, 1 (all three) |
| `FadeIn/FadeInTime`, `FadeOut/FadeOutTime`; `AlphaFadeInType`, `AlphaFadeOutType` | 8, 8 / 8, 8 / 10, 10; 1, 1 / 1, 1 / 0, 1 |
| `ParticleFollowType/ParticleFollowType` | 0 / 0 / **2** |
| `EmitterShapePoint/RandomEmissionPositionRadius` | 0 |
| `EmitterTransform/IsRandomWidthUpdateEnabled` | **false / true** / false |
| `InitialVelocitySetting/*`, `Vfx2Physics/Gravity`, `InheritEmitterVelocity/InheritedEmitterVelocityRatio` | all 0 (AirResistance 1) |

The particle channels named the same way give the record layout by name (Glow, stride 0x100 / FairyDust, 0x120):
`EmitterMatrixPerParticle0-2` +0x10/+0x20/+0x30, `BasicChannels/ParticlePosition` +0x80, `ParticleVelocity` +0x90,
`ParticlePositionDelta` +0xa0, `Acceleration/ParticleVelocityDelta` +0xb0, `Randomness/ParticleRandomValueX..W`
+0xdc..+0xe8 / +0xfc..+0x108, `BasicChannels/ParticleBirthTime` +0xec / +0x10c, `RandomMomentum/RandomMomentum` +0xf0 /
+0x110, `ParticleLifetime/ParticleLifespan` +0xf4 / +0x114. The instance channels: `Randomness/EmitterRandomValueX..W`
s11 +0x60..+0x6c (FairyDust +0x6c..+0x78), `BasicChannels/Time` +0x70 (+0x7c). The scale (+0xc0 / +0xe0) and rotation
(+0xd0 / +0xf0) are renderer channels (`vfx_particle_renderer_hashes`: `ParticleScale/ParticleScale`,
`ParticleRotation/ParticleInitialRotation`). Scratch tool: `work/handover/tools/vfx_channel_names.py`.

### The per-frame calc (`vfx_emitter_calc`, step `s` = the calc job's float step)

1. `e+0xe4 += s`.
2. CPU emitters only (`e+0x20 == 1`): per live slot, the modules' particle-calc hooks. Not used by the GPU emitters.
3. **The live list (s15)** for GPU emitters: clear `e+0x2c8` (`e+0x2d0` entries of 16 bytes), count `e+0xd0 = 0`. If
   the ring is not empty (`tail = e+0xcc >= 0`, `head = e+0xc8`): advance `tail` over dead slots (birth < 0, or age =
   t - birth outside [0, life)) up to `head`, store it, then write every index from `tail` to `head` (mod `e+0x7c`, the
   record count) into the list at 16-byte stride, `e+0xd0` = their number. **Slots in between that died are still
   listed**: the compute and the VS cull them by birth/life. A single-slot ring is listed only if alive. The u32 at
   `instance * 16` is what the VS reads. **I**: `e+0xd0` is the instance count of the draw.
4. Modules' emission hooks (vfunc +0x338; EmissionTimeBased `f_8128b800`, EmissionDistanceBased `f_8128a600`), then
   the other per-frame hooks (+0x340, +0x360 / +0x4d8 renderers, +0x368 / +0x4e0).
5. `e+0xe8 += s` (**the emitter time `t`**, written to s11 `BasicChannels/Time`). Before it, an end check: unless the
   emitter resource's byte +0x19 is set (and +0x1a clear) or `e+0x26`, an emitter with `t >= e+0xec` goes to
   `f_81260460` instead (**I**: the finished emitter's last frame; not reached by Navi). Emission in step 4 used the
   time **before** this increment.
6. The emitter matrix (`e+0xa80..`) from `EmitterTransform` (scale, rotation + `RandomRotation * e+0x568..0x570`,
   position + `RandomPosition * e+0x548..0x550`).

### EmissionTimeBased (`f_8128b800`, state in the module instance)

Instance fields: `+0x30` → `EmissionRate`, `+0x48` IsOneTimeEnabled, `+0x49` the infinite-lifespan flag, `+0x4c`
EmissionDuration, `+0x50` float(EmissionInterval), `+0x54` float(RandomEmissionInterval), `+0x58` EmissionRateRandom,
`+0x5c` current interval, `+0x60` particle accumulator, `+0x64` phase, `+0x68` first-emission-done, `+0x6c`
float(StartFrame), `+0x70` float(StartFrame + Duration). Start/reset (`f_8128b5b0`, `f_8128bd40`): `+0x5c = +0x64 =
interval`, `+0x60 = 0`, `+0x68 = 0`.

Per frame, at emitter time `t` (before the increment) and step `s`:

```
if !emission_enabled (e+0x83) or t < start: return
if one_time and first_done and end <= t: return
phase   = fmod(+0x64, +0x5c)
rate    = EmissionRate * eset_rate_scale            (f_81270fe0, 1 for Navi)
k       = 1 - r * EmissionRateRandom / 100   with r = rand01()   -- the draw only when EmissionRateRandom != 0
count   = int(+0x64 / +0x5c) * k * rate             (summed one interval at a time)
if !first_done:
    if interval >= s: count = max(count, 1)
    else: f = ((min(end, t + s) if one_time else t + s) - start) / interval
          count = max(rate * f, rate) if one_time else rate * f;  phase += fract(f)
    first_done = 1
acc += count; n = floor(acc)
if n >= 1:
    vfx_particle_init_callbacks(e, n, ...)
    +0x5c = (EmissionInterval + round(rand01() * RandomEmissionInterval)) * eset_interval_scale   -- always one draw
    acc -= n
+0x64 = phase + (min(s, max(0, end - (t + s))) if one_time else s)
```

So Navi's Glow (interval 1, duration 1, one-time, rate 1) emits **exactly one particle, at t = 0**, and nothing after
(`end` = 1). FairyDust_Follow_00 (interval 10) the same. The per-emitter record count is `f_8128b770` (2·ceil(rate) +
ceil(rate)·emissions per lifetime), rounded up by the buffer setup (Glow: 64 records).

### A new particle (`vfx_particle_init_callbacks(e, n, info)`)

1. `info+0x20` = **one `rand01()`** for the batch; `e+0xc4 = t` (last emission time).
2. Modules with flag bit 2 of byte +0xa: vfunc +0x3b8 (none in Navi's modules).
3. If `EmitterTransform/IsRandomWidthUpdateEnabled`: **six `rand11()`** (2r - 1) into `e+0x548..0x550` and
   `e+0x568..0x570` (the creation-time values otherwise; see the draw order below).
4. Modules with bit 1 of +0xa: vfunc +0x3b0, may change `n` (some shapes).
5. Per particle:
   - **slot** = `f_81261700(e, head + 1)`: the first index from `head + 1` (mod the record count) whose birth < 0 or
     whose age is outside [0, life); -1 when all are alive (then the batch stops). So records fill **0, 1, 2, …** and
     wrap, reusing dead ones. `head = slot`; `tail = slot` if the ring was empty.
   - the shape (bit 3 of +0xa, vfunc +0x3c0): position and direction. **EmitterShapePoint** (`f_81282230`): position =
     `RandomEmissionPositionRadius * random unit vector` (`f_81464180`: z = rand11, angle = 2π·rand01: **2 draws**), then
     direction = normalize(rand11, rand11, rand11) (**3 draws**).
   - the modules' particle-init hooks in module order (vfunc +0x358, modules with bit 1 of byte +9), then the
     renderers' (+0x380). The ones Navi's emitters have:

     | Module (vtable) | Particle init | Draws |
     |---|---|---|
     | Randomness (0x84886d88) | `vfx_randomness_particle_values`: ParticleRandomValueX..W = rand01 ×4 | **4** |
     | EmitterMatrixPerParticle (0x84894bc8) | `f_8128d140`: **birth = `t`** (into the slot), the emitter matrix into +0x10..+0x3f | 0 |
     | ParticleLifetime (0x84885da8) | `f_8127d860`: infinite (and emitter res +0x19) → life **0x0FFFFFFF**; else life = int(int((100 - rand01·LifespanRandom)·0.01·ParticleLifespan)·eset_life_scale) | 0 / 1 |
     | InitialVelocitySetting (0x84882e08) | `f_8127a980`: velocity from the shape direction; two rand11 only when that direction is ~0 | 0 |
     | Vfx2Physics (0x8488ad08) | `f_81281db0`: one float channel | 0 |
     | InheritEmitterVelocity (0x84886598) | `f_8127dd60` | 0 |

   - then the slot's birth, life, position, velocity and the values the hooks left go into the particle channels
     (the record), through the dirty-range setters (`f_805e8ba0` float, `f_812eecd0` int, `f_8003d280` float3).
   - a hook returning failure kills the particle at once: birth = -1, life = 0.
6. **Death** is passive: a slot is dead when birth < 0, or `t - birth` is outside [0, life). Nothing clears it; the
   allocator reuses it and the list builder skips it at the tail. The GPU compute rewrites +0xf4 as int(float(life))
   every frame, which turns the CPU's 0x0FFFFFFF into the **0x10000000** the captures show.

### The TinyMT draw order (emitter TinyMT, `e+0x68` = the Randomness module's +0x40)

The random object's vtable (0x8489a3d8): +0x10 u32, +0x20 `vfx_random_f32` (rand01 = (u32 >> 8) / 2^24), +0x28 rand11
= 2·rand01 - 1, +0x30 u32 mod n, +0x38 ±1, +0x40 (u32 & 1) == 0. Each takes **one** TinyMT u32. Draw indices for a
Point-shape emitter with one particle per batch:

| Draws | When | What |
|---|---|---|
| 0-5 | creation (`f_8125b9c0`, end) | rand11 ×6: EmitterTransform random factors `e+0x548..0x550`, `e+0x568..0x570` **C** (code) |
| 6-9 | emitter start (Randomness vfunc +0x318, `f_8127e560`) | rand01 ×4: `EmitterRandomValueX..W` = s11 +0x60 **C** (code and capture) |
| 10 | first batch | rand01: the batch value (`info+0x20`) |
| (+6) | if IsRandomWidthUpdateEnabled | rand11 ×6: the transform factors again |
| 11-15 | per particle | EmitterShapePoint: 2 + 3 |
| 16-19 | per particle | `ParticleRandomValueX..W` = record +0xdc.. **C** (capture) |
| (+1) | per particle, finite lifespan | ParticleLifetime's rand01 |
| 20 | after the batch | EmissionTimeBased's next-interval rand01 |

This explains the Sage capture exactly: Glow_Outside's particle randoms are draws 16-19 and Glow_Inside's 22-25,
because Glow_Inside has IsRandomWidthUpdateEnabled (6 more draws). **C**

Second emitter, the trail sparkle: a brute-force search over all 2^32 seeds for its `EmitterRandomValueX, Y`
(0x3f2219f5, 0x3f5e0539) finds one seed, **0x2a20cb72**, with X at draw 6. That seed's draws 16-19 are 0.586793,
0.307643, 0.041852, 0.744575: exactly the capture's record randoms. So the table holds on a second emitter. **C**

### Navi's Glow, particle for particle

Per Glow emitter: seed the emitter TinyMT from the system TinyMT (0x12345678; Sage run: draw 7 Outside, 8 Inside);
skip draws 0-5; s11 +0x60 = draws 6-9; at t = 0 emit one particle into **record 0** with birth 0, life 0x10000000 (as
the GPU leaves it), randoms = draws 16-19 (Outside) / 22-25 (Inside), position 0, velocity 0, `RandomMomentum` 1,
`ParticlePositionDelta` (0, 1e-6, 0) after the first compute; live list `[0]`, one instance. No later emission and no
death: from then on only `t` advances (s11 `BasicChannels/Time`). FairyDust_Follow_00 is the same with stride 0x120
(section 7).

## 4. Navi

- **ELink2 user `Npc_Navi`** names these esets:
  - **`Npc_Navi_Wait_00`** (static) and **`Npc_Navi_Wait_01`** (Dm_Npc_Navi): the idle glow. Same layout: emitters
    PointLight (LightRenderer), Glow_Outside, Glow_Inside (Vfx2ParticleRenderer, octagon mesh, GPU compute).
  - **`Npc_Navi_Trail_00/01`** (static): the trail, emitters `FairyDust_NotFollow_00` / `FairyDust_Follow_00`, texture
    `Glow_Sphere_03_Fi` with Perlin noise. Record stride 0x120.
  - Talk_00/01, LockOn_*, Attention_* (all static), and demo variants in Dm_Kokiri_0030 and Dm_TimeTemple_*.
- **The Sage capture draws Wait's Glow_Outside / Glow_Inside** (four draws, above). It is the first test case.
  - Material: an additive outer glow, an alpha-blended inner core, a ramp texture for colour, and noise for shape.
  - One live particle each (**I**), endless, never moving: see section 5 for the closed form and the numbers.
  - The world position is c14's translation (the record's position is 0).

## 5. Drawing Navi's Wait glow (still frame, Sage capture)

Per emitter (Glow_Outside, then Glow_Inside), per pass: **one instance** (**I**: the instance count is not logged; the
live list holds index 0 and the eset emits one endless particle at emitter time 0), the octagon mesh (24 u32 indices),
the static variation's VS/FS (378/379 Outside, 380/381 Inside; `ptcl.py --extract` + the variation index), blend and
depth as in section 2.

**Buffers to bind** (all values from the capture; `blk.py blocks2_sage b26602e2815daaa8 0x4000`, `88d8dec27648fea8`):

- c13: the pass's view block (528 B; half-res and full-res differ: the viewport at +0x28 and the matrices).
- c14: the 464 B of the table in section 2 (identical for both emitters).
- s11 / s9: 0x80 B, +0x70 = 1204.073974609375 (0x4496825e), +0x60 the float4 above.
- s12 / s10: record 0 as in the table above, the rest dead (birth < 0; the game fills 0x6f, which reads as a large
  positive birth: also culled since t < birth).
- s15: 0x400 B of zeros (instance 0 -> record 0).
- Textures by sampler as in section 1 (renderer tables); the FS also takes the depth buffer (soft fade), the sky
  inscatter (c2+128), the 3D fog volumes (c2+144/152/216) and c12 (camera), c15 (environment, +1504..+1676 read).

**What the Glow VS computes** (variation 378; 380 is the same with Inside's literals) **C**:

1. idx = s15[instance·16]; rec = s12 + idx·0x100.
2. age = s11.t - c14[+0x14c] - rec.birth = 1204.074 - 1 - 0 = **1203.074**; cull if birth < 0, t' < birth, or
   age > life.
3. world = c14 matrix · rec.position = c14 translation **(0.554015, 101.292, -0.14841)**; cull if behind the eye
   (c13 +0x00 eye, +0x10 view direction).
4. pulse = 0.975 - 0.025·cos(age·0.20943953) (period 30) = **0.95500** at the capture.
5. scale = rec.scale · pulse · c14[+0x160] · c14[+0x140] · (dist+0.05)/dist (the 0.05 push towards the eye).
6. vertex: mesh xy (a2) displaced by a noise: Noise_Gaussian_00_Fi (VS sampler, c2+72) alpha at
   uv·0.2 - 0.1 - (age·(0.02, 0.01) + (fract(sin(r0·555.555)·333.333), fract(sin(r1·444.444)·444.444))·2 - 1) + 0.5,
   times 0.1 / max(|xyz|, 0.001), applied as x, y · (1 + n) when |xyz|² >= 0.01; then rotated by rec.rotation and laid
   on a camera-facing basis (eye - world, and c13's view row +0x44/+0x54/+0x64).
   Noise phases at the capture (fract, float64, **I** to ~1e-3 since sin of ~170 rad in float32 drifts): Outside
   (0.4590, 0.3489), Inside (0.9984, 0.3163).
7. near the eye (dist < 2) the quad shrinks: offset · min(dist, 2)·0.5 / ((dist+0.05)/dist).
8. clip = c13 projection (+0x80) · (c13 view 3x4 (+0x40) · pos); near fade v = saturate(view_z·-2 - 1), culled at v <= 0.
9. outputs: Generic0.x = pulse · c14[+0x1a0] · c14[+0x1a4] · v (alpha factor), Generic2 = c14 colour (rgb, a·0.2),
   Generic3 = uv, Generic6 = mesh xy, Generic13 = clip, Generic15 = world.

**The FS (378)** **C** for the inputs, the rest in the IR print: colour = the ramp texture at (0, f) with f from the
radial distance; alpha = Generic2.w · Noise_Cloud_02_Fi.a (uv·(2, 1.2) + scroll) · f³ · soft depth (saturate(|Δdepth|·5))
· Generic0.x · position.w; then the fog / inscatter / volume terms from c15 and the 3D textures; out alpha forced to 1
when |a - 1| < 1e-6. Port it from `work/handover/vfx_ir/static_s_378_fragment.ir.c` (332 lines).

**A zoo implementation** fills one record per emitter in closed form: position 0, velocity 0, scale = Glow_Outside
(1, 1, 1) / Glow_Inside (0.2, 0.2, 0.2) (channel at storage +0x140, kind 0x1b), rotation 0, randoms (any; the
capture's for a match), birth 0, life 0x10000000, +0xf0 1; s15 zeros; s11.t = the time; no compute dispatch needed.

## 6. Randomness, reproduced on the Sage capture (slice 8)

**The emitter's random values come from a TinyMT seeded from the system TinyMT, and the Sage capture's values are
reproduced exactly.** **C** (numeric match, below); since slice 11 every draw's consumer is known from the code
(section 3a, "The TinyMT draw order").

- System TinyMT: `nn::util::TinyMt::Initialize(0x12345678)` at `vfx3_pools_create`. In the Sage run its **draw 7
  (0-based) = 0x9710aac8 = Glow_Outside's seed** and **draw 8 = 0xf7c38fb8 = Glow_Inside's seed** (RandomType 0: a u32
  from the system TinyMT; Glow's RandomType channel is not named, but the match shows type 0). Draws 0-6 went to
  earlier creations (**I**: other emitters/esets created before, e.g. Navi's eset and PointLight).
- Float draw: `vfx_random_f32` (`f_814e6a70`) = (u32 >> 8) / 2^24.
- Glow_Outside's TinyMT(0x9710aac8), draws 0-based:
  - 6-9 = 0.593270, 0.131740, 0.150904, 0.221636 = **s11 +0x60** (the emitter's random float4);
  - 16-19 = 0.312305, 0.862385, 0.448613, 0.941937 = **record +0xdc, +0xe0, +0xe4, +0xe8**
    (`vfx_randomness_particle_values` `f_8127e720`: four draws per new particle, X Y Z W);
  - 0-5 = the EmitterTransform random factors at creation, 10 = the emission batch's rand01, 11-15 =
    EmitterShapePoint (section 3a).
- Glow_Inside's TinyMT(0xf7c38fb8): 6-9 = 0.919771, 0.092269, 0.492367, 0.538029 = s9 +0x60; **22-25** = 0.763928,
  0.663031, 0.139968, 0.717298 = the record's. The six extra draws are `EmitterTransform/IsRandomWidthUpdateEnabled`
  (true on Glow_Inside only): the transform factors are drawn again at each emission (section 3a). **C**
- **For the zoo:** a fixed per-emitter seed is faithful as long as the per-emitter draw sequence is replayed (same
  draws, same order). To match the Sage frame, use seeds 0x9710aac8 / 0xf7c38fb8 and the draw indices above, or the
  values directly. The system-TinyMT order (which draw an emitter gets) depends on every earlier creation in the
  session; reproducing it in general needs a log of `vfx_random_property_init`'s seed per emitter (or of the creation
  order), not static data.
- Tools: `work/handover/tools/vfx_tinymt.py <seed hex> <n>` (prints draws as floats), `vfx_tinymt_seed.c` (OpenMP brute
  force over all 2^32 seeds for two consecutive floats given as hex bits, within the first 64 draws; 2 min on 16
  threads) — run it as `tmseed <A hex> <B hex> 8` (the third argument is the float conversion: 8 = `(u32 >> 8) /
  2^24`, the game's; 9, 32, 33 are alternatives; without it the program crashes), `vfx_tinymt_sys.c` (finds a value's draw index in the system stream from 0x12345678).
- **Channel sets on the emitter** (`EmitterResData` +0x18 and +0x28, ChannelResData like the main list) **C**:
  +0x18 = the **emitter-instance channels** (s11: 6 float4 at 0x00-0x50, 4 floats 0x60-0x6c, `BasicChannels/Time` at
  0x70), +0x28 = the **particle channels** (the record layout: 8 float4 at 0x00-0x70, 6 float3 at 0x80-0xd0, floats
  0xdc-0xf0, int 0xf4). Their kinds are the constants' defaults. Names: only `BasicChannels/Time` (the exe's
  `BasicChannels/ParticlePosition` etc. do not match these hashes with `<emitter>/` as prefix; not resolved).

## 7. Navi's sparkle: `Npc_Navi_Trail_00/FairyDust_Follow_00` (draw variation 375, compute 274) **C** for the code

The Sage capture's draw 1355 (`93dc0d46`, full res rt 50, additive, cull 2, 4 vertices, non-indexed). Prints:
`work/handover/vfx_ir/static_s_375_{vertex,fragment}.{ir,flat}.c`, `static_c_274_compute.{ir,flat}.c`. It is **one
endless camera-facing quad on Navi with procedural twinkling stars drawn in screen space inside a soft disc**, not a
trail of particles: the eset emits one particle (one-time, interval 10, infinite lifespan; section 3a).

**Record (stride 0x120, `NnVfx3ParticleChannel` s10; captured values of record 0):**

| Offset | Field | Value |
|---|---|---|
| +0x10..+0x3f | `EmitterMatrixPerParticle0-2`: the emitter's 3x4 at birth, row-major with the translation in .w | rows (0.9997, 0.0029, -0.025, 0.501) … |
| +0x80 / +0x90 / +0xa0 | position / velocity / position delta | 0 / 0 / (0, 1e-6, 0) |
| +0xe0 | float3 scale (`ParticleScale`) | (0.13, 0.13, 0.13) |
| +0xf0 | float3 rotation, radians | 0 |
| +0xfc..+0x108 | `ParticleRandomValueX..W` | 0.586793, 0.307643, 0.0418515, 0.744575 |
| +0x10c | birth | 0 |
| +0x110 | `RandomMomentum` (velocity scale) | 1 |
| +0x114 | s32 life | 0x10000000 |

s9 (`NnVfx3EmitterInstanceChannel`, 0x80): +0x6c..+0x78 `EmitterRandomValueX..W` (0.633209, 0.867267, 0.0940468,
0.0545471), **+0x7c the time** (1199.07; the Glow emitters' is 1204.07: this eset was created 5 frames later). c14 as
the Glow's (emitter matrix, the same translation (0.554, 101.29, -0.148)) with +0x14c 1, +0x15c 1, +0x16c 1198.07 =
t - 1. Bindings: VS c13/c14, s9 (instance), s10 (records), s15 (live list); FS c12 (camera), c13, c15 (Env), s9-s10,
textures c2+0x40, c2+0x48, and the fog/inscatter set c2+0x80/0x90/0x98/0xd8 as the Glow. **No depth texture** (no soft
particle term).

**Textures:** c2+0x40 = `NnVfx3SamplerTexture0` = `Glow_Sphere_03_Fi` (the disc mask), c2+0x48 = the renderer's
Texture3 (a distortion map). The file names `Noise_Perlin_Distrotion_03_Dst` for Texture3, but the **capture bound
`Noise_Abstract_FlowMap_00_Dst`** at c2+0x48 (same size and kind, both `_Dst`). Not resolved: either a stale handle or
another eset's copy of this code; use the capture's texture to match the frame. **open**

### VS (375)

1. `idx = s15[instance·16]`, `rec = s10 + idx·0x120`; Generic4.x = idx (the FS reads the record too).
2. `age = s9.t - c14[+0x14c] - rec.birth` (Generic10.x). Culled (position (0, 0, 5·far)) if birth < 0, `s9.t -
   c14[+0x14c] < birth`, or age > float(life).
3. **Centre** `C = R_birth · rec.position + c14 translation` (R = the 3x3 of record +0x10..+0x3f, the translation from
   c14 +0x30/+0x34/+0x38: ParticleFollowType 2 = follow the emitter's position, keep the birth rotation). Generic8 = C.
4. `d = C - eye` (c13 +0x00); culled if `dot(d, c13 +0x10) <= 0`; `n = d / |d|`; the quad is pushed **0.06 units away
   from the eye** (`C' = C + 0.06·n`; culled again if behind), and grown by `g = |d + 0.06·n| / |d|` to keep its
   screen size.
5. Billboard basis: `F = normalize(eye - C)`, `U` = c13 (+0x44, +0x54, +0x64) (the camera up: the view matrix's second
   row, the matrix being column-major at +0x40), `Rt = normalize(cross(U, F))`, `Up = cross(F, Rt)`.
6. Corner from the vertex id: `cx = vid&1 ? +0.5 : -0.5`, `cy = vid&2 ? +0.5 : -0.5`; size `qx = g · scale.x · c14[+0x160]
   · c14[+0x140] · cx`, `qy = g · scale.y · c14[+0x164] · c14[+0x144] · cy`.
7. Rotation: angles `a = rot.x · sx`, `b = rot.y · sy`, `c = rot.z · sz` with `s_i = +1` if `int(r_i·10000 - 5000)` is
   even else -1 (`r` = randoms +0xfc, +0x100, +0x104: a random spin sign per axis). The local corner `(qx, qy)` maps to
   `qx·(cb·cc·Rt + (ca·cb·sc + sa·sb)·Up + (sa·cb·sc - ca·sb)·F) + qy·(-sc·Rt + ca·cc·Up + sa·cc·F)` (ca = cos a, …).
   Navi: rotation 0, so the plain billboard.
8. `P = C' + that`; Generic17 = P; clip = c13 proj (+0x80, column-major 4x4) · c13 view (+0x40, column-major 4x4) · P
   = Position = Generic15.
9. Generic12 = uv = (`vid&1 ? 1 : 0`, `vid&2 ? 0 : 1`); Generic14 = uv - (fract(sin(r0·666.666)·444.444)·2 - 1,
   fract(sin(r1·555.555)·555.555)·2 - 1) (the distortion lookup, per-particle offset); Generic2.w = Generic11.w = c14
   +0x17c (colour alpha); Generic9.x = c14 +0x1a4.

### FS (375)

All in screen space around the projected centre; `r0..r3` = the record's randoms +0xfc..+0x108.

1. `s = saturate(-10 · view_z(C))²` (view z from c13 +0x48/+0x58/+0x68/+0x78; 1 beyond 0.1 units).
2. `P = ((frag_ndc.x - C_ndc.x)·0.5·1.7777778, (C_ndc.y - frag_ndc.y)·0.5)` with C projected by c13's view-projection
   (+0xc0) (the aspect 16/9 is a literal).
3. Mask `m = Glow_Sphere_03_Fi(uv).a · Generic2.w`; distortion `D = 3 · tex(c2+0x48, Generic14).xy`.
4. **Two star layers**, A (rotation `2π·r2`, cell scale `300·s`) and B (rotation `2π·r3`, scale `500·s`). For a layer
   with angle θ and scale k:
   - `u = (P.x·sinθ + P.y·cosθ)·k`, row = ceil(u), `h = fract(sin(row·91.2228)·43758.547)`;
     `v = (P.x·cosθ - P.y·sinθ)·k + rX·h` (rX = r0 for A, r1 for B: rows are staggered);
   - per-star values from a hash chain (the print's v33…v61): `x0 = sin((r0·2π + ceil(v)·1.7 - row·0.01) mod 2π) ·
     10000` (r0 for both layers), then `y_k = 1 - fract(x_k)`, `x_(k+1) = 100.3·y_k`: **y0** twinkle phase, **y1**
     presence, **y2** hue, **y3** size;
   - star size `w = 1/(0.5·y3² + 0.5)`; local coordinates `(fract(u)·2 - 1, fract(v)·2 - 1)·w + D.yx`; distance `ρ`;
   - twinkle: `τ = |fract(age/60 + y0)·2 - 1|`, `tw = 0.01·(1 - τ) / (1 - 0.99·(1 - τ)²)` (1 at τ = 0, a sharp pulse
     once per 60 frames, each star with its own phase);
   - presence: `saturate((y1 - (1 - 1.1·m))·10)` (stars appear where the mask is strong; the 10 is
     1 / (1.1 - 1.1m - (1 - 1.1m)) = 1 / 0.1);
   - layer A intensity `IA = (1 - saturate(6ρ - 5))⁶ / (2 - saturate(1.2ρ)²) · tw² · presence`; layer B
     `IB = (1 - saturate((ρB - 1)/(0.2 - 1.2·min(0, 1 - 2s))))⁶ / (1 + (1 - saturate(ρB)²)·max(0, 1 - 2s)) · tw² ·
     presence` with `ρB = (1.2 - 1.2·min(0, 1 - 2s))·ρ` (s = 1: `ρB = 2.4ρ`, `(1 - saturate((2.4ρ - 1)/1.4))⁶`).
5. **Colour per star**: `q = saturate(y2)`, `T = saturate(age/100)` (0 when age < 0): `rgb(q) = lerp((180 -
   170q, 240 - 220q, 360 - 300q), (40 - 35q, 70 - 60q, 90 - 60q), T)` (unnormalised: blue-white at birth, warmer and
   darker by age 100). Sum `c = rgbA·IA + rgbB·IB`, then `c *= s² · max(IA + IB, 1) · (max3(rgbA) + max3(rgbB)) /
   max(0.27·c.r + 0.55·c.g + 0.1·c.b, 1e-5)` (the hue keeps, the brightness is renormalised).
6. Alpha `α = saturate((IA + IB) · Generic11.w · Generic9.x)`; **discard if α <= 0** (then the output is 1,1,1,1, not
   written).
7. Fog / inscatter / volume terms: the **same tail as the Glow FS 378** (c15 +1504..+1676, c2+0x80/0x90/0x98/0xd8, c12),
   on `c` with Generic17 as the world position. Out alpha = α, forced to 1 when |α - 1| < 1e-6. Port the tail from
   `static_s_375_fragment.ir.c` lines 301-490 (or share the 378 port).

### Compute 274 (the FairyDust update; static compute variation 274)

The same algorithm as compute 6 (section 3) **for stride 0x120** (`EmitterShapePoint` emitters with the 0x120 record:
FairyDust_Follow_00 / NotFollow_00 and others), with its constants as literals:

- thread `i = wg·64 + lid`, `rec = s1 + i·0x120`; the time `t = c14 +0x16c` and the step `= c14 +0x15c` (storage 0
  = the c14 block; compute 6 took the address from c1);
- dead (no write) if birth (+0x10c) < 0, `t < birth`, or `t - birth >= float(life)` (+0x114);
- `d = vel (+0x90) · (RandomMomentum (+0x110) · step)`; position (+0x80) += d; velocity written back; +0x114 =
  int(float(life)) (clamped to s32, NaN → 0);
- **ParticlePositionDelta (+0xa0)** (the earlier "direction" is this channel): `d` itself if `|d| >= 1e-8` (not
  normalised), except when `0 < step·|vel| < 0.001` and `|d| < 0.001`: then `vel·step` (normalised ·1e-6 when
  `|vel·step| < 1e-8`); if `|d| < 1e-8`: keep the old +0xa0 when its length >= 1e-8, else `vel·1e-6/|vel|`, else
  `pos·1e-6/|pos|`, else **(0, 1e-6, 0)** (what both captures show).

## 8. The scenes' fog emitters and the zoo's loader (slice 50)

### The fog pre-pass targets, by what is drawn (sample_hyrulefield_child, I by matching every draw's keys)

[fog.md](fog.md) "The pre-pass pair" once mapped the captured render targets to methods by inference. Matching each draw's code keys and its c14 / record
blocks to the effect files gives this mapping instead (GPU order):

| rt | draws | what |
|---|---|---|
| 40 | 5 | not identified |
| 41 | 3 | ReducePrePass, DrawPass 22: static `Env_Fog_00/01/02/Single_Smoke` (variations 232 / 233 / 234); one attachment; continuous (records 0xc000) |
| 42 | 164 | the FogPrePass pair, method 5 (DrawPass 5): HyruleLakeArea 29, Hyrule_Fog_DeathMountain_00 DP5 6, Hyrule_Fog_Kokiri_00 `Env_Hyrule_Fog_Kokiri_00` 6, ZoraArea_00 main eset 5, DeathMountain_Cloud_Far_00 1, DeathMountain_CloudRed_Far_00 2, static clouds (`Env_Basic_Cloud_Final_00`, `Env_CloudSetSky_00/FarCloud`) 7; 113 not identified |
| 44 | 36 | the pair, method 3 (DrawPass 3): HyruleCastle_00 both esets 9 + 12, `EftLoc_HrlField_Desert_00` (Dynamic banc) `Single_SmokeFar_*` 7, ZoraArea `SubPrt_00` 7, Kokiri `KokiriEntrance` `Single_SmokeR_Center_00` 1; both attachments, blend 6/7, depth test on, write off |
| 4 | | the 128x128 env cube: the DrawPass 5 `_1` variations |

So the brief's "3 fog draws in one target, 36 in the other" read rt 41 as method 5: method 5 has 164 draws (with the
static clouds), method 3 36, the ReducePrePass 3. Hyrule_Fog_DeathMountain_00's DrawPass 3 `SubPrt` emitters are not
drawn at all. sample_kokiri_day rt 44: 13 MidFog draws, all identified (MidFog_02 Front_06 x5, MidFog_01 Front_05,
MidFog_03 Front_06 / 05, MidFog_00 Back_00, MidFog_07 L / R_Front_00, MidFog_06 Front_04 / 05); the files' other
emitters, and all of MidFog_04 / 05, are not drawn. The rule that leaves them out is open (the actor's
GameLifeConditionRef Landmark02km / Landmark200m, the ELink's eset choice, or vfx_draw 0x81270d60's per-emitter culling).

`vfx_draw_by_method` 0x8027bfe0 (`re dec`, the gates C by the listing): fog object +0x1a == 1; view +0x54de bits 0 and 1;
`[[0x84ca2bc8]+0x13ec]` bit a3; `vfx_group_has_emitters(l9+0x1030, 0 or f_8007f690(), 1 << a3)`. Method 0x16 (22) takes
f_8027c320 with `[[view+0x18]+0x68]` and binds u8 = 0x1d; the others `a5[0x10] + idx * 0x53d8 + 0xd60` and u8 = 0x1e. It
builds the view block from `a4[0x18]` (+0x480.. matrices, +0x628.., +0x6a8, +0x6b0..+0x6cc), viewport a6 x a7.

### The Single_Smoke emitters: a closed form

Nearly all the scene fog emitters (Hyrule_Fog_*, MidFog_*, DekuArea_Fog_*) are, like Navi's glow: EmissionTimeBased
one-time, interval 1, duration 1, rate 1 (one particle at emitter time 0, section 3a); ParticleLifetime infinite (the
record's life reads 0x10000000); EmitterShapePoint at radius 0; no IsRandomWidthUpdateEnabled; RandomType 2 with a fixed
RandomSeed (679, 403, 793, 383). The TinyMT draws are then static: 0-5 the transform randoms, 6-9 EmitterRandomValueX..W
(instance +0x60), 10 the batch, 11-15 the point shape, 16-19 ParticleRandomValueX..W (record +0xdc..+0xe8), 20 the next
interval. The pool is 64 records (s10 0x4000 bytes). Exceptions (continuous emitters, not closed form):
Hyrule_MorningFog FarSmoke / NearSmoke (DrawPass 3, rate 8, interval 250, RandomType 0, CircleEvenlyDivided,
GlobalWind), HyruleField_KokiriFog_00 Single_Smoke (DP 3, rate 8, interval 150, CircleVolume, GlobalWind), static's
Env_Fog_00/01/02 Single_Smoke (DP 22), HrlField_Desert_00's Single_SmokeFar_* (RandomType not 2: the system TinyMT).

Verified word for word on HyruleCastle `Single_SmokeR_FrontR_08` (prog 65ab5a3d0eb0ce22, codes 00c772847eb454aa /
6995eed58855cdb8, seed 403; channel names by work/handover/tools/vfx_channel_names.py):
- c14 (EmitterInstanceNativeChannel, 0x1d0): +0x00..+0x3f world = eset x local (column-major; translation (-800.057,
  274.722, -848.276)); +0x40 and +0x80 the eset matrix = the banc SRT (Translate (-0.0569, 249.72, -348.28), Rotate
  (pi, ~0, pi)); +0xc0 and +0x100 the emitter local transform (`EmitterTransform/EmitterTransformPosition` (800, 25,
  500), `.../EmitterTransformRotation` (30, 10, 0) degrees, `.../EmitterTransformScale` 1); +0x140..+0x1af ones but
  +0x14c = 1, +0x15c = 1, +0x16c = t - 1 = 1143.35, +0x1a8 / +0x1ac = 0; +0x1c0 = (-4.83, 0, -2.54) (open).
- instance channel block (s9 here, 0x80): +0x60 = TinyMT(403) draws 6-9 (0.331756, 0.032485, 0.216939, 0.410913);
  +0x70 `BasicChannels/Time` = t = 1144.35; the rest the 0x6f fill.
- record 0 (s10, stride 0x100): +0x10..+0x3f `EmitterMatrixPerParticle0..2` = c14's world, row-major; position,
  velocity 0; +0xa0 `ParticlePositionDelta` (0, 1e-6, 0); +0xc0 scale (1000, 480, 213.333) (a channel value);
  +0xd0 rotation 0; +0xdc..+0xe8 draws 16-19 (0.654016, 0.685067, 0.618701, 0.798447); +0xec `ParticleBirthTime` 0;
  +0xf0 `RandomMomentum` 0.938394 (source open; no effect while the velocity is 0); +0xf4 `ParticleLifespan` 0x10000000.
- Time: the emitter's time at the capture is 1144.35 frames. Plan: t = the zoo's frames since load (the actor is
  created at load). Whether the shaders use the age beyond the 10-frame FadeIn is not checked yet.

Draw bindings of these programs (captured): u13 ViewParam (0x210), u14 c14 (0x1d0); storage s8 / s9 the instance block
(0x80), s9 / s10 the records (stride 0x100), s15 the live list (0x400 / 0xc00); FS u7, u12 (Context), u13; textures
c2+0x40 / +0x48 (the renderer's NnVfx3SamplerTexture0 / 1), the fog and volume textures c2+0x78 / 0x80 / 0x90 / 0x98 /
0xb8 / 0xd8, c2+0xa8 the 960x540 half depth. Mesh streams: a1 (stride 12, 96 B), a2 position (stride 12), a3 (format
0x2e, stride 16), a4 uv (stride 8); 18 indices (the Smoke_Fog_00 mesh) or 4.

### The loader (zoo/render/vfx.{h,cpp}, slice 50)

- `VfxFile::load(romfs, name)`: Effect/<name>.Nin_Ounce_NVN2.vsetb.byml.zs; the BYML (byml.cpp now reads the 0xA1 /
  0xA2 binary nodes: PtclBin), the Textures (guid -> name), the PtclBin's esets, emitters (the three channel lists with
  their constant values, modules, renderers with their variation / texture / mesh tables and render state), the draw and
  compute shader containers (key -> BNSH variation index) and the meshes. A port of tools/dump/ptcl.py; `farmhash64` is
  ptcl.cityhash64, `TinyMt` vfx_tinymt.py.
- `vfx_single_particle(emitter)`: the closed form above (its conditions checked channel by channel; `why` when not).
- `zoo --vfx-dump <file>` prints a file; in scene mode the zoo lists the bancs' EftLoc_* placements (`SceneDesc::effects`)
  with their files' DrawPass 3 / 5 / 22 emitters.
- Checked: render state (8 channels) and the `_0` / `_1` variation indices equal ptcl.py's for all 104 renderers of the
  12 scene fog files and all 1512 of static; the seed-403 draws equal the HF capture's instance +0x60 and record
  +0xdc. The single-particle emitters per sample: HF 82 (DeathMountain 13, LakeArea 29, ZoraArea 12, Kokiri 7,
  HyruleCastle 21), Kokiri 34 (MidFog 18, DekuArea 13, ...), Deku 0.
- Effect file = actor name is not always so: EftLoc_KokiriForest_Fog_01, EftLoc_HyruleField_KokiriFog_01,
  EftLoc_DekunoKiSama_{HoleFx_00, BackFog_00, GohmaRoom_00, B1_FX_00} have no file of their name. The ELink
  (romfs/ELink2/elink2.Product.110.belnk.zs, XLNK, user = actor name) names the esets; no parser yet.

## 9. Which esets are drawn; the single-particle blocks (slice 51)

### The ELink (romfs ELink2/elink2.Product.110.belnk.zs, XLNK; `tools/dump/elink.py`)

**C** from the file, **I** where a field's meaning is read from its values only:
- Header: +0x48 u32 user count (1267), +0x50 u64 the condition table, +0x58 u64 the name table; +0x60 the users' CRC32
  name hashes (sorted), then (8-aligned) their u64 offsets.
- User: +0x08 the call-table count, +0x0c the asset count. Call table entries (0x30): u64 key name, u16 asset id
  (0xffff: a container), u16 flag, s32, s32 parent, u32 guid, u32 key hash, u64 param position, u64 condition (-1
  none). An asset's parameter set is at pos + 0x4640 (**I**); values whose high byte is 1 are name refs.
- The HF fog actors (DeathMountain, HyruleCastle, ZoraArea) are an "Always" container with "Main" -> the main eset and
  "Sub" -> the SubPrt eset under one condition, so both esets are created. Hyrule_Fog_Kokiri_00 calls
  KokiriEntrance_00 and Kokiri_00; MidFog_0N calls Env_KokiriForest_Fog_Mid_0N; HrlField_Desert_00 calls
  Env_HyruleField_Desert_Fog_00. Not ELink users (the actor's ELink name is elsewhere, open): EftLoc_KokiriForest_Fog_01,
  EftLoc_DekunoKiSama_HoleFx_00, EftLoc_HyruleField_KokiriFog_01. The zoo creates every eset of the file (I).

### The draw gates (`vfx_draw` 0x81270d60)

- Per eset: +0x19 bit 0 and +0x1a bit 0 clear, |+0x32c| > eps; then the system callbacks' eset check (list
  sys+0xc58, count +0xc60, vfunc +0xf8, via `f_812ad700`). Per emitter: `emitter+0x28 & mask` (the draw pass's bit),
  the emitter callbacks (+0xc70 / +0xc78, vfunc +0x100, via `f_812ad7a0`), then `f_81261320` (the emitter draw).
- gsys's VfxSystemCallback (vtable 0x84b3ffb8): +0x100 = 0x812bb1a0 returns 1; **+0xf8 = `f_82bf1020`, the eset
  cull**:
  - drawn without a test when the view type ([view+0xbc] - 4) is 4, 5, 16 or 25, [a1+0x380]+0xb bit 2 is set,
    eset +0xb4 != 1, or the debug bit g_84e41668+0x300 bit 2;
  - eset +0xb4 = !`BoundingSphereInfo/IsBoundingDisabled` (`vfx_eset_init` 0x8126f660, 0x8126fc24..0x8126fcd0; a
    missing channel clears it); radius [+0x108] = `BoundingSphereInfo/BoundingRadius` (0: the global
    [g_84eb3030]+0x13c), offset [+0x110] = `BoundingOffset`; both times max(eset scale +0x300..+0x308);
  - center = eset matrix (+0x270..+0x2a8) x the scaled offset, into view space (view +0x108..); culled when
    -z < near(+0x1c8) - r, far(+0x1cc) < -z - r, or max over the four planes (view +0x08..+0x44) of n.p - d >= r;
  - then, only when eset +0xb0 == 1, an occlusion grid test (writer of +0xb0 not found); views with +0xa8 != -1 add
    clip planes (+0x494).
- The eset channels (EmitterSetResData +0x18) are hashed **without** the eset's name: FarmHash64("BoundingSphereInfo/
  BoundingRadius").
- Bounds (radius / offset): DeathMountain SubPrt 600 / 0, main 495 / (0, -250, 0); ZoraArea main 400 / 0, SubPrt 500 /
  (0, 0, 250); HyruleCastle main 550 / 0 (SortingOffset -1000), SubPrt 600 / 0.
- Result with the samples' cameras (zoo `vfx_eset_in_view`; the side planes are the symmetric frustum's from fovy and
  aspect, **I**: the planes' writer is not traced) **matches every capture checked**: HF DeathMountain SubPrt culled
  (a plane at 706 > 600), ZoraArea SubPrt, HyruleCastle main and SubPrt, KokiriEntrance drawn; Kokiri MidFog_04 and
  MidFog_05 culled (the rest of MidFog / DekuArea drawn).
- Open: the DrawPass 5 esets DeathMountain main and ZoraArea main fail this test with the main camera yet are drawn in
  rt 42: the DrawPass 5 pass's view is (I) one of the exempt view types, or another camera; not traced.

### RandomMomentum

`Vfx2Physics`' particle init 0x81281db0 writes the record's `RandomMomentum` = R + 1 - 2 R u, R = the emitter
channel `RandomMomentum/RandomMomentum` (read into module +0x4c by 0x81281620), u = `ParticleRandomValueX` (**I**:
the float at [info+0x28]+0x18; equal to the capture on seed 403 (0.938394) and seed 793 (1.08765)).

### The per-draw blocks (`vfx_single_particle_blocks`, checked with work/handover/tools/vfx_blocks_cmp.py)

`zoo --scene S --vfx-blocks FILE` writes the blocks of the drawn esets' single-particle DrawPass 3 emitters; the tool
matches each to the captured draw by its world translation and compares c14, the instance block and record 0.
HF: 29 emitters matched (ZoraArea SubPrt 7, KokiriEntrance 1, HyruleCastle 10 + 11). Since slice 52 **all 29 are
equal word for word** (c14 0x1d0, the instance block 0x80, record 0 0x100). The slice 51 differences and their code:
- **The local transform and its sin / cos** (`vfx_emitter_calc` 0x8125f8a0..0x8125fad8, read term by term): the angle
  is fmadd(random e+0x548.., range [e+0x540], base [e+0x538]) and the position fmadd(e+0x568.., [e+0x560], [e+0x558]);
  scale [e+0x530]. Columns stored at e+0xa80 / +0xa90 / +0xaa0 and the position at +0xab0 (R = Rz Ry Rx, **C**):
  c0 = (cz cy, sz cy, -sy) sx_, c1 = ((sy cz) sx - sz cx, (sy sz) sx + cz cx, cy sx) sy_, c2 = ((sy cz) cx + sz sx,
  (sy sz) cx - cz sx, cy cx) sz_, each product in the lanes' order (the sign vectors g_83ca33e0 (-1, 0), g_83ca3138
  (1, 0), g_83e3ff70 (-1, 1, 0, 0), g_83e412b0 (1, -1, 0, 0)). The sin / cos is the game's SIMD polynomial: radians
  = deg x 0x3c8efa35; k = rint(a x 0x3e22f983); y = fma(-0x40c90fdb, k, a); folded into +-pi/2 (0x3fc90fdb /
  0x40490fdb, the cos sign flipped on a fold); sin = y p(y^2), cos = +-q(y^2), p and q Horner fma chains over the
  tables 0x85b7116c (0x32d46a65, 0x36391b32, 0x39500fbd, 0x3c088896, 0x3e2aaaab) and 0x85b71180 (0x348cb96f,
  0x37cfc9cf, 0x3ab60a5d, 0x3d2aaaa8, 0x3f000000). The world (c14 +0x00, `vfx_particle_stream_write` 0x81260d5c..):
  column j = fma(E2, L2j, fma(E1, L1j, E0 L0j)), translation E3 + that. Zoo: `game_sincos`, `game_local`.
- **c14 +0x140..+0x148 = eset +0x2b0** (0x81260df8), written by the eset's matrix setter **`f_8012ba70`**: it stores the
  3x4 at eset +0x70, the column lengths fsqrt((x^2 + z^2) + (y^2 + 0)) at +0x2b0, and the columns times
  frsqrte(s) with two frsqrts steps (0 when s = 0) at +0x270 / +0x280 / +0x290 (c14 +0x80), the translation at +0x2a0.
  The 0x3f7fffff lengths are those of the rotated HF placements. Zoo: `eset_set_matrix` with an ARM FRSQRTE model
  (`arm_frsqrte`, the ARMv8 RecipSqrtEstimate).
- **record +0xc0..+0xc8, the particle scale** (`Vfx2ParticleRenderer/ParticleScale/ParticleScale`): the renderer
  instance's particle init **`f_81291250`** (Vfx2ParticleRenderer instance vtable slot +0x380, 0x84895fa0, called
  by `vfx_particle_init_callbacks` at 0x81261e04 over the renderer list e+0x50; the module list e+0x38 goes through
  slot +0x358 at 0x81261da4). The slot setup `f_81290f40` caches the main channels
  `ParticleScaleBasic/ParticleScaleBaseValue` (B) and `ParticleScaleBasic/ParticleScaleRandomness` (K, percent) and
  `ParticleRotation/ParticleInitialRotation`. At 0x812912ac..0x81291368: s_i = (B_i x eset +0x2f0_i) x fma(-r_i,
  K_i / 100, 1), r = `ParticleRandomValueX/Y/Z` ([info+0x28]+0x18..+0x20), all X when the three K agree within
  1.1920929e-7. eset +0x2f0 = (1, 1, 1) from `f_8126f440` (0x8126f524; no other writer in the Vfx3 code). The full xyz
  (FrontR_05 (320, 384, 170.667)); slice 51's "z stays 1" was a misreading.
- **c14 +0x1c0 = [sys+0xea0]** (`f_812ac530`), set by `f_812ac520` whose only caller is `f_832c4c40` (0x832c7234):
  the world manager's wind object [[[g_84c9e898]]+0x578], vfunc +0x100 (a direction) x vfunc +0xf8 (a speed). The
  zoo keeps the captured value as a STOPGAP naming that writer (the wind state is not modelled).
- The rest of c14, from `vfx_particle_stream_write` 0x81260600 (block a0+0x508 + a0+0x520 x idx when a0+0x4f0 == 1):
  header 0x140 zero, +0x140..+0x1a0 ones, +0x14c = e+0xe4, +0x15c = e+0xdc, +0x16c = e+0xe0, +0x1a0 / +0x1a4 =
  e+0xd4 / +0xd8, +0x1a8 = 0; +0x40 = eset +0x70 (w = 1); +0x150 = the emitter scale [e+0x530]; +0x160 = eset +0x300;
  +0x170 = `f_805ea910` (eset +0x320 / +0x328); +0x1b0 = `f_812710b0` (eset +0x330 / +0x338).
Desert (`Env_HyruleField_Desert_Fog_00`, 7 emitters): RandomType is not 2, so its values come from the system TinyMT,
whose seeding / creation order is not traced: left out.

### Draw order (HF rt 44, 36 draws)

17 indexed (HyruleCastle main x 10, Desert x 7), 18 quads (ZoraArea SubPrt x 7, HyruleCastle SubPrt x 11), 1 indexed
(KokiriEntrance). The list is the per-view list a0+0x50 iterated by `vfx_draw_method` 0x8027c880; its builder / sort
(SortingOffset) is not traced.

### The GPU draw: what is read and traced so far (slice 53; the draw itself is not done)

- **The draw container.** `bnsh_variation_stages` (zoo/render/bfsha.cpp) reads the PtclBin's bare BNSH: `grsc` at
  0x60, variation `start + 0x40·v + 0x10` -> the program, its 11 stage slots at +8. `VfxFile::draw_stages(v)`.
  Checked: `zoo --vfx-dump EftLoc_Hyrule_Fog_HyruleCastle_00` gives FrontR_08 -> variation 1, vs `00c772847eb454aa`,
  fs `6995eed58855cdb8`, the HF capture's codes for prog 65ab5a3d (rt 44).
- **Vertex inputs.** `bnsh_vertex_inputs(v)`: the program's reflection (+0x78), vertex record, input dictionary and
  location array (+0x38). Variation 1: Uv0 4, Binormal0 0, Tangent0 3, Normal0 1, Position0 2. The capture binds
  generic 2 (fmt 0x22, stride 12) and 4 (fmt 0x16, stride 8): the shader reads only those two.
- **The static mesh.** `VfxFile::mesh(guid)`: record 0x38, +0x28 -> {name, +0x10 u32 vertices, u32 indices,
  +0x18 the stream table (0x10 each: name, u32 code), +0x20 count, stride 0x10, +0x28 u32 indices, +0x30 count, 4}.
  The streams' floats follow the indices in the table's order (I: Smoke_Fog_00, 8 vertices / 18 indices, sizes agree
  with the capture's index count 18 and stream strides).
- **Slots (variation 1 reflection; bank = location + 3).** Uniform blocks: Env 12, NnVfx3ViewParam 10,
  NnVfx3EmitterInstanceNativeChannel 11, NnVfx3CustomShaderConstantBuffer3 4, Context 9. VS storage:
  ParticleChannel 10, ParticleContext 15, EmitterInstanceChannel 9. Samplers (fs): Texture0 4, Texture1 5,
  cGSysCubeEnvMap 11, cSkyInScatter 12, 3D samplers 0..3 at 15 (AddA), 14 (MulA), 23 (ShadowA), 19, the depth
  buffer 17 (the 960x540 D32F half depth), CustomShaderTexture11 24 (" Depth For FogPrePass "); vs Sampler2 23.
- **Render state** (capture, rt 44): blend 0 = SRC_ALPHA / ONE_MINUS_SRC_ALPHA (alpha ONE, ONE_MINUS_SRC_ALPHA),
  cull = surface 2 (front), depth test LEQUAL on, write off, viewport 960x540 flipped.
- **c13 NnVfx3ViewParam (traced, C).** `draw_method_dispatch` 0x8027c9e0 clears the 0x1c8 tail, sets the defaults
  (+0x20 = 0.1, 1000; +0x30 = pi/2, pi/2, 0, 0.001), then calls `f_8027d040` (0x8027cc1c) with the view rows, the
  projection (info +0x30), the viewport (`max(int(info+0x7c / +0x80), 1)`) and near / far (info +0x84 / +0x88).
  `f_8027d040` writes: +0x00 eye (inverse view translation), +0x10 normalize(-view z column) (frsqrte + 2 frsqrts,
  0 for length 0), +0x20 near / far, +0x28 viewport ints, +0x38 w / h, +0x40 view, +0x80 projection, +0xc0
  view-projection, +0x100 inverse view, +0x140 inverse projection, +0x180 inverse view-projection (SIMD frecpe /
  frecps), +0x1c0 the view rotation (`f_814e6be0` for the 4x4s). Then `f_8027cde0` (0x8027cc30): +0x30 =
  `[[sys+0x1030]+0x22d0]` (writer not traced; HF 1.57), +0x34 = info +0x90 (fovy, camera +0x6b0), and +0x200 =
  `f_812bb500(out, 0x200)` (a hash of the block). The info struct: `vfx_draw_by_method` 0x8027bfe0 from the camera
  (+0x480 view rows, +0x628 projection, +0x6a8 near / far, +0x6b0 fovy).
- **NnVfx3CustomShaderConstantBuffer0..4** names are bound by `f_801a2530` (called from
  `vfx_particle_renderer_res_init` 0x8128e0c0 and three sibling renderer inits); the u7 block's writer is not traced.
- **The draw-list builder** for `vfx_draw_method`'s per-core list: probably `f_8027ce80` (called per method from
  `draw_method_dispatch`), not read yet. Sampler state: `vfx_particle_renderer_res_init` reads `%s/WrapTypeU`,
  `/WrapTypeV`, `/WrapTypeW`, `/FilterType` (0x8128e9f4..0x8128eb2c) into the sampler record +0x10..+0x12 with the
  map `0x03020001 >> (8·v)` for v < 4.

## 10. The DrawPass 3 draw: list order, view block, sampler state (slice 54)

**C** means read in the code; **I** means inferred.

- **Draw list (C).** f_8027ce80 (vfx_draw_list_build) is called from draw_method_dispatch at 0x8027cc74 / 0x8027cca8,
  with x4 = {c13 at sp+0x20, info}.
  - Entry gates: eset+0x18 == 1; eset+0x1a bit 0 clear; (eset+0x30 & a3) && (eset+0x38 & a2);
    f_81271130(eset) == -1.
  - Key (0x8027cef4..0x8027cf30): (c13+0x60, +0x64, +0x68, 0) · eset+0xa0, plus c13+0x6c, plus [eset+0x50] (the
    SortingOffset channel pointer, 0 when null), plus eset+0x28; then key = min(key, 0). If a0+0x930 is set, a callback
    computes the key instead.
  - Entries are 16 bytes {eset, key, 0}, in [a0+0x50] + core*0x18 (f_812b9c10).
  - f_8027ce10 (vfx_draw_list_sort) sorts them with std::sort (f_812afcc0, introsort; not stable, and n <= 5 uses
    sorting networks). f_8027cdc0 (vfx_draw_list_reset) resets the end pointer.
  - SortingOffset on HF: HC main -1000, Desert -1000, DeathMountain Cloud MidRange Grave -2500, the rest 0.
  - **Open:** what eset+0xa0 holds (as the translation, HF's order would contradict the capture), what writes eset+0x28,
    and the tie order (the zoo uses the capture's order as a stopgap).
- **c13 NnVfx3ViewParam (C for the layout, checked against the HF capture).** The layout, column-major:
  - +0x00 eye; +0x10 normalize(-view row 2); +0x20 near, far; +0x28 / +0x2c u32 width / height.
  - +0x30 [[sys+0x1030]+0x22d0] (1.57; writer not traced); +0x34 fovy; +0x38 aspect; +0x3c 0.001.
  - Matrices: +0x40 V, +0x80 P, +0xc0 PV, +0x100 V^-1, +0x140 P^-1, +0x180 (PV)^-1, +0x1c0 the rotation of V^-1.
  - +0x200 util_hash64_block(c13, 0x200).
  - Built by vfx_view_param_build (f_8027d040) and vfx_view_param_finish (f_8027cde0).
- **Sampler state (C, vfx_particle_renderer_res_init).**
  - Prefix: the sampler name + 0xd, i.e. past "NnVfx3Sampler" (0x8128e9e8).
  - WrapTypeU/V/W: v < 4 maps to (0x03020001 >> 8v) & 0xff, stored at record +0x10 / +0x11 / +0x12
    (0x8128ea54..0x8128eac8).
  - FilterType: 0 maps to 0x2a, 1 to 0x15, anything else to 0; stored as a halfword at +0x16 (0x8128eb6c..0x8128eb8c).
  - Defaults come from gfx_sampler_info_default (f_812bd1d0): 02 02 02 00 00 01 2a, lod -1000..1000.
  - The meaning of the nn::gfx address-mode values is I.
- **Mesh record (C, from the file).** +0x08 points at the pooled GUID string that the renderers' ParticleMesh value names.
- **u7 NnVfx3CustomShaderConstantBuffer3:** the slot names come from f_801a2530 (vfx_custom_shader_slot_names). The
  writer of its contents is not traced; the zoo uses the HF capture's 0x200 bytes (zoo/render/vfx_stopgap.h).

- **The SubPrt quads (slice 56, zoo.md "Slice 56").** In the HF capture the 18 SubPrt draws write no pixel:
  - HyruleCastle SubPrt: every corner has w < 0 (behind the camera).
  - Zora SubPrt: left of the screen, except 137 px of Mid_50. The game's pre-pass images are untouched there (texdump
    #4211 / #4213).
  - Checked by running each draw's VS on the capture's blocks.
  - The topology is consistent with the capture. It is a strip of 4 vertex-id corners (bit 0 / bit 1, ±0.5) with (**I**)
    one instance per live-list entry (e+0xd0), the same as Navi's. The zoo draws one instance, and the live list holds
    index 0 for these single-particle emitters.
  - The HF river spray is DrawPass 5 (vfx-sim.md 1), not these draws.

## Not done / next

- Done in slice 10: where the render-state channels sit, and the DrawPass values and `_1` rule (section 2).
- Done in slice 11: the CPU emission (section 3a: schedule, slot allocation, live list, death, every TinyMT draw's
  consumer), the channel names the executable holds, Navi's sparkle (section 7).
- Channel names: the shader-only 90 % stay unnamed (not shipped); the evaluator kinds 0x33-0x7c (unused by the files).
- Emission, still open: the modules not in Navi's emitters (other shapes' +0x3c0 / +0x3b0 draw counts, Spin,
  GpuNoise, EmissionDistanceBased in detail), the CPU-emitter path (`e+0x20 == 1`, `f_8125ff80`), the emitter's end
  (`e+0xec`, `f_81260460`) and the eset-level scales (`f_81270fe0` rate, `f_81270ff0` interval, `f_81271000` life).
- Sparkle (section 7): which texture the game really binds at c2+0x48 (the file says
  `Noise_Perlin_Distrotion_03_Dst`, the capture `Noise_Abstract_FlowMap_00_Dst`).
- s11 `BasicChannels/Time` vs c14 +0x14c / +0x15c / +0x16c: (1, 1, t - 1) in both captures; **I** +0x15c is the step
  and +0x16c the time at the start of the frame (the compute's t).
- Light renderer (PointLight): what it writes and where it enters the scene pass: not started. Its `_0` value
  (a6ee70e22f3871b3) is not a key of static's draw container.
- Half-res composite: settle by logging, per drawlog "rt N", the colour attachment's image id (`#N`) as the sampled
  textures are printed; if rt 42's colour is #2092, dof_final's sampling of #2092 is the composite.
- c14 +0x1c0 meaning (s11 +0x60 is `Randomness/EmitterRandomValueX..W`).
- The rt42 / rt47 images (confirm the half-res composite).
- What the job runner passes as the step.
- Slice 50 (section 8): the draw of the Single_Smoke emitters (stage b), the ELink2 parser (eset choice, effect file
  per actor), the rule that leaves some emitters undrawn, c14 +0x1c0, RandomMomentum, the 113 unidentified rt 42 draws.
- Slice 51 (section 9): the particle scale's writer (record +0xc0 from main +0x140), c14 +0x1c0, the local Euler
  order, the DrawPass 5 view, the occlusion test (+0xb0), the draw list's sort, the Desert system TinyMT; the GPU draw
  itself (stage b's programs, textures, meshes) not started.
- Slice 52 (section 9): done: the particle scale (`f_81291250`), the eset column lengths / normalised matrix
  (`f_8012ba70`), the sin / cos and Euler term by term; the 29 HF blocks equal. Open: c14 +0x1c0 (the wind object's
  state, `f_832c4c40`); the GPU draw (programs from the PtclBin's BNSH, c13 ViewParam, textures, meshes, the draw
  list's sort) still not started.
