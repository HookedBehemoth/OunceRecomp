# Pass manifest tool

`tools/dump/pass_manifest.py` lists what each program reads and joins it with one captured frame. Other tools use its
reflection index and code keys (`program_select.py`, `ptcl.py`, `sharcb.py`). The binding conventions it checked
(uniform block at location L = c(3+L), sampler at location L = texture word c2 + 0x20 + 8L, storage buffer at
location L = the driver bank's slot L) are in the zoo's binder (`hr/renderer.cpp`, `hr/translate.h`).

The output is in `work/graphics/manifest/` (not in git).

## Run it

```sh
work/venv/bin/python -I tools/dump/pass_manifest.py reflect work/dump/romfs          # 40 s; work/graphics/manifest/reflect/
ounce/target/release/ounce run oot --headless --exclusive --seconds 40 --name manifest \
  --set fs.overlay=$HOME/.local/share/ounce/oot/golden/kokiri_outdoor/overlay \
  --set debug.drawlog=1500 --set debug.pstats=1500
work/venv/bin/python -I tools/dump/pass_manifest.py join work/oot/runs/manifest     # manifest.json + Markdown summary
```

- `reflect` reads every BFSHA v9 shading model (`romfs/Shader/{Model,Foliage,TerrainGround,SceneMaterial}`, the
  ApplicationPackage's four `.bfsha`, `Layout2Shader/MergeShader`) through `tools/dump/bfsha.py`
  `ShadingModel.reflection()`. Each program's location tables have one i32 per stage, in NVN stage order: (vertex,
  fragment) or (fragment, task, mesh).
- `cbuf_usage` scans each stage binary for constant-buffer reads (LDC, ULDC, the ALU RegCbuf / CbufReg forms; decoding
  after `third_party/eden/shader_recompiler/frontend/ampere`). Per bank it records the end of the constant-offset reads
  and whether any read is indexed.
- Stage keys are code keys: FNV-1a over the 0xd8 control bytes, then the code.
- `join` groups the run's commands by (list kind, list lr, pass, target), orders them by GPU time and matches programs
  by code key. `manifest.json` has `passes`, `programs` (per stage and slot: block name, declared size, member count,
  `read_end`, `indexed`, samplers, storage buffers, what the draw log bound), `slot_check` and
  `reads_past_declared_size`.

## What archive reflection does not give

- Block member names and offsets exist only for `gsys_material` (129 members), `gsys_scene_material` (40), the
  SceneMaterial model's material block, and MergeShader's `opt` and `proceduralshapeshadow`. No member types anywhere.
- Every BNSH reflection record is 0x40 zero bytes (stripped).
- The agl / gsys / Terrain-lib `.sharcb` programs and particle BNSH have no BFSHA reflection; read them with
  `tools/dump/sharcb.py`.
- Storage buffers: names only.
- Two blocks are bound larger than declared: `gsys_environment` (1,824 declared, 16,960 bound, mostly indexed) and
  `gsys_skeleton` (48 declared, the 13,440-byte palette bound, always indexed). No archive program reads past its
  declared block at a constant offset.

## The frame's passes

This table is the pass order for the step-by-step verifier. Each row is one pass of present 1500 in the three captures
that log a call chain for every record: `work/oot/runs/seed_kokiri_day` (K), `seed_dekutree` (D) and
`seed_hyrulefield_child` (H). A row's pass is the first function in the record's `bt` chain that owns the work. A
helper such as `pass_draw_inline`, `pass_key_draw` or `pass_rt_setup` is never the owner. Job draws join their
`job call` by `key`. The rows were read from the logs, so they are C unless marked.

How to read the table:

- **List.** W is the worker layer list (step kind 2, `layer_gpu_cull_graphics`). M is the 3D list (`pass_opaque_xlu`
  → `pass_scene_pipeline`, steps 4, 5, 7 and 9). G is the gate tail. The graphics queue runs W, then M, then G
  ([frame-passes.md](frame-passes.md) "Frame structure"). W is recorded after M but submitted before it. Within a
  list, the rows are in recording order.
- **k5.** The rows marked k5 record into an async-compute list at that point. Their GPU order against the graphics
  rows comes from the events in `work/assets/native/engine-frame.md` section 5, not from the row order.
- **Work.** Counts for K / D / H: `d` draws, `j` job draws, `x` dispatches, "—" not in that frame.
- **Targets and reads.** These are image ids (`#id`) from K's drawlog, or from D or H when K has no such pass.
  Reads list only images that a pass renders, copies or clears (written A, C, L or S), not asset textures.
- **Zoo.** "step N" is step N of the header comment of `Renderer::render` in `hr/renderer.cpp`.
  "present" is `Renderer::present`. "—" means the pass is not in the zoo.

| # | List | Pass (owner, address) | Work K / D / H | Programs | Targets | Reads | Zoo |
|---|---|---|---|---|---|---|---|
| 1 | W k5 | `cull_grass_cut_dispatch` 0x80582be0 | 1x / 1x / 1x | `383a5669` (K), `b6122162` | storage | — | — |
| 2 | W k5 | `cull_dispatch_lists` 0x80583e70 | 2x / 2x / 2x | `44511d69`, `4247f1b4` | storage | height map array #1717 | step 2 |
| 3 | W k5 | `vegetation_mesh_placement` 0x808833e0 | 7x / 7x / 9x | `d5a9475f`, `521f8ef5`, … | storage | #1717 | step 2 |
| 4 | W k5 | `cull_dispatch_lists`, second call | 2x / 2x / 2x | `cb2e06dd`, `f0fed2bb` | storage | #1717 | step 2 |
| 5 | W | `pass_occlusion_depth` 0x802ad740 | 1d / 1d / 1d | `d31709d4` | occlusion depth 256×144 #3653 | — | — |
| 6 | W | Occlusion queries, `f_80684a40` | 58d / 11d / 41d | `950563ab` | #3653 | — | — |
| 7 | W | `f_80291fc0` | 1x / 1x / 1x | `6ccba775` | — | — | — |
| 8 | W | 80×45 pair, `f_80292ef0` then `f_80291fc0` | — / 1d + 78d / — | `02887b95`, `0777e778` | c0 #3098, d #3099 (D) | — | — |
| 9 | W | `pass_sky_lut` 0x802a1ab0 | 2d / 2d / 2d | `37178ba0` | sky LUTs 256×256 #458, #464 | — | step 3 |
| 10 | W | sky_analyze, dispatched at 0x80291768 (`pass_vegetation_compute`) | 1x / 1x / 1x | `499dbfd0` | storage | #458 | step 3 |
| 11 | W | `pass_env_cube_capture_face` 0x80288e50: key jobs, `sky_draw`, vfx (`scene_listener_draw` 0x80279e10), `bake_light_cube_draw` 0x8098bff0 | 73j + 8d / 85j + 37d / 143j + 64d | key jobs; `92d275bc`; `1db60f10`, `b3478a14` | cube face c0 #636, d #3707 | #1717, coarse static shadow #3654, #464 | step 4, partial |
| 12 | W k5 | `view_frustum_cluster_dispatch` 0x80295f30 | 2x / 2x / 2x | `138596a0`, `7984161d` | storage | — | — |
| 13 | W | `pass_env_cubemap` 0x8025fee0 | 16d / 16d / 16d | `1edafd48` | probe cube 128×128×6 #467, mips | raw capture cube #637 | step 4 |
| 14 | M | `water_surface_vfx_draw` | — / 1d / — | `a4183d92` | water sim 256×256 #600 (D) | — | — |
| 15 | M | `pass_depth_probes` 0x802867f0 | 6j + 1d / — / 10j + 1d | `9516beb5`, `9b758a5b` | depth 480×270 #3699, #3700, #3703, #3704; RG32F #3705 | — | — |
| 16 | M | `pass_sky_a` 0x802b8eb0 (vfx draw) | 1d / 3d / — | `156c6f1c` | 512×512 RGBA16F #589 | — | — |
| 17 | M k5 | `vfx_compute_2x1` 0x81260fc0 | 5x / 7x / 1x | `cc627640`, `76b54f5b`, … | storage | #1717, #3705 | — |
| 18 | M k5 | `pass_mip_chain_compute` 0x800672e0 (water surface) | 7x / 7x / 7x | `48590e0b` ×5, `27e4d197`, `2872d992` | 256×256 #600–#604 | #1717 | — |
| 19 | M k5 | `env_cube_exposure_pass` 0x802952b0 | 1x / 1x / 1x | `ab7699ee` | storage | #467 | step 4 |
| 20 | M k5 | `cull_gpu_dispatch` 0x80364080 | 1x / 1x / 1x | `4b03b304` | storage | #3705 | — (CPU bake) |
| 21 | M k5 | `pass_fluid_sim` 0x802adf20 | 7x / 7x / 5x | `6f2a263d`, `0f3a461a`, `45ab4d73`, … | 512×512 #585–#587, #591, #593–#595 | #1717, #589, #599 | — |
| 22 | M k5 | `vfx_compute_2x1`, second batch | 45x / — / 106x | `755a777a`, … | storage | #38 | — |
| 23 | M | `pass_compute_12x1` 0x8067ffb0 | clear + 1x, all three | `f78bce74` | clears scene colour #3570, scene depth #3711 | — | — |
| 24 | M | `job_occlusion_grid_dispatch` 0x8067c310 | 1x / 1x / 1x | `3237af3d` | storage | #3711 | — |
| 25 | M | `pass_opaque` 0x806685b0 (ZPrePass keys 5, 6) | 491j / 243j / 861j | `9516beb5`, … | #3711 (I) | — | step 5 |
| 26 | M | `pass_sun_occlusion_clear` 0x80660190 | 1x / 1x / 1x | `82a3a0b9` | storage | — | step 6 |
| 27 | M | `pass_linear_depth` 0x802a9520 | 1d / 1d / 1d | `cd9a8335` | linear depth R32F #3663 | #3711 | step 7 |
| 28 | M | `pass_half_nld_max` 0x802a48b0 | 2d / 2d / 2d | `f2ba477f`, `a336b54d` | 960×540: half NLD #3584, R16F #3664, depth #3585; 480×270: NLD #3587, depth #3588 | #3711 | step 7 |
| 29 | M | `pass_occlusion_grid_gather` 0x8067d890 | 3x / 3x / 3x | `8df993dd`, `3018813b`, `fd958faa` | storage | #3711, #3664 | — |
| 30 | M k5 | `f_8065e9a0` | — / — / 1x | `ba798e13` | R8 1920×1080 #4341 (H) | depth #4304 (H) | — |
| 31 | M k5 | `pass_ssao_chain` 0x802a0590 | 5x / 5x / 5x | `de8569e5`, `bf75a630`, `171c34b2` | R8 960×540 #3589–#3591 | #3584 | step 8 |
| 32 | M | `pass_closest_surface` 0x80299510 (draws at `f_8029fef0`) | 30d / — / 10d | `3953931c`, `d7203064`, … | 480×270 #3595–#3598, result RGBA32F #3593, depth #3594 | — | step 10, partial |
| 33 | M | `pass_sun_shadow` 0x80668fc0 (keys 1–4) | 109j / — / 376j | key jobs | cascades D16 1600×1600×3 #3599 | — | step 9 |
| 34 | M k5 | `volume_fog_chain_record` 0x802b22a0 | 4x / 4x / 4x | `ee7764a6`, `735456b1`, `27ee9883`, `1e2fcee3` | volumes #606–#615 | #1717, #3593, #3599, #3654, #3705, #582 | step 11 |
| 35 | M k5 | `exposure_pass_sum_c` 0x802b69c0, `_b` 0x80294720, `_a` 0x80293f10 | 3x / 1x / 3x | `aba5e6af`, `435a0138`, `59207944` | storage | c: #3588, #3699, #3700; b: #3663; a: #3599, #3654, #3663 | — |
| 36 | M k5 | `light_visibility_pass` 0x80658660 | 1x / 1x / 1x | `6214a97b`, `612a27de` (D) | storage | #3599, #3654 | — |
| 37 | M | `pass_local_shadow` 0x80255be0, `pass_local_shadow_depth` 0x802640a0 | 1 light, 19d / 4 lights, 25d / 2 lights, 22d | depth draws; resolve `bd776aa6` (K), `a3823aaf` (D), `616e54fd` (H) | depth 1024² #3666; shadow mask RGBA8 #3665 | #3663 | — |
| 38 | M | `sky_draw` 0x802a5e20 | 1d / 1d / 1d | `92d275bc` | clears 480×270 #3668, #3669; draws into #3570 on #3711 | #458 | step 12 |
| 39 | M | `pass_wet_mask` 0x80669b80 | 1d / — / 1d | `8f46e44a` (K), `0df05371` (H) | RGBA8 480×270 #3610 on #3588 | #1717, #3585 | — |
| 40 | M | `pass_deferred_lighting` 0x8066bec0 | 1d / 1d / 1d | `f398b3f8` (K), `dba8de00` (D), `7501e066` (H) | #3665 | fine static shadow #1682, #3654, #3599, #3584, #3663 | step 9, the mask only |
| 41 | M | `pass_deferred_lighting`, second group | — / 3d + 1d / — | `eb4da9fa`, `ac9ead36`, `1a06cf19`; `3a537638` | 960×540 #3062, #3063; #3052 (D) | #3107 (D) | — |
| 42 | M | `pass_fog_prepass_depth` 0x8028a7f0 | 5d / — / 6d | `82d6442d`, `6393d9f1` | FogPrePass depth #3612 | — | step 13, the clear only |
| 43 | M | `pass_skin_shading` 0x8028ca00, blurs at `f_8028fd90` | 9d / 6d / 6d | `493d45d6`, `baa8a431`, `1a291c2d`, `f049ae0c`; `fd111287`, `8a5ced89`, `6bb1b84c` | RGBA8 #3616 on #3581, #3711; 480×270 #3613–#3615 | #3593, #3610, #3665, #467 | — |
| 44 | M | `pass_fog_half_depth` 0x80289590 | 5d / — / 5d | `82d6442d`, `6393d9f1` | depth 960×540 #3617 | — | — |
| 45 | M | `pass_reduce_prepass` 0x8027a310 (vfx) | 6d / — / 3d | `3adaa2cc`, … | RGBA16F 960×540 #3618 on #3617 | #458, #467 | — |
| 46 | M | `pass_fog_water` 0x8028b110, with `pass_fluid_depth` 0x802ad020 and `pass_fluid_fog` 0x80295650 | 16d / 2d / 200d | `7732511a`, `0e5d6287`, `128f711b`, vfx | BeforeWater c0 #3620, AfterWater c1 #3619; fluid depth #3678 | #3593, #3612, #3665, #3705, #1717 | step 13, partial |
| 47 | M | `f_802a81e0` | 1d / 1d / 1d | `d930e2ba`, `b565bc4f` (D) | 120×68 #3621 | #3584, #3593, #3618, #3619 | — |
| 48 | M | `pass_opaque_xlu` 0x80a47660 colour keys (0x14–0x17) | 434j / 227j / 862j | `18852c40`, … | #3570 on #3711 (I) | #1717, #3581, #3593, #3610, #3613, #3663, #3665, #467 | step 12 |
| 49 | M | `pass_scene_dispatch` 0x8065fa70 | 1x / 1x / 1x | `600f56f6` | storage | #3620 | — |
| 50 | M | `f_802a7380` | 1d / 1d / 1d | `1c3387c4` | #3570 on #3711 | #3584, #3593, #3612, #3619, #3620, #3663, #458 | step 13 |
| 51 | M | `f_802ab030`, then occlusion queries `f_80684b20` | 1d + 58d / 1d + 11d / 1d + 41d | `3a537638`, `950563ab` | 480×270 #468 | #3570 | — |
| 52 | M | `pass_half_color` 0x802a3700 | 1d / 1d / 1d | `ba5be890` | 960×540 #3623 | #3570 | step 12 |
| 53 | M | `pass_water_depth_copy` (vfx) | 4d / — / 2d | `eb5d8904`, `3bc546b9`, `b26602e2`, `88d8dec2` | #3623 on #3585 | #3593, #3711, #458, #467 | — |
| 54 | M | `pass_scene_layers_b` 0x80668370 (keys 0x18, 0x19) | 5j / — / 6j | `3fa847b7`, `dbecf016`, … | #3570 (I) | #3593, #3599, #3619, #3623, #3663, #1683 | step 12 |
| 55 | M | `layer_scene_layers` 0x80070350, first job group | 21j / 0j / 20j | `cbb53b25`, `978ec177`, … | #3570 (I) | #3593, #3663, #458 | step 12 |
| 56 | M | `pass_half_color`, second | 1d / — / 1d | `ba5be890` | 960×540 #3627 | #3570 | — |
| 57 | M | `layer_scene_layers`, second job group (key 0x1d by count, I) | 5j / 6j / 15j | `56a351bf`, … | #3570 (I) | #1717, #3569, #3593, #458, #467 | — |
| 58 | M | `pass_vrs_bilateral` 0x802740c0: k5 `f_8067e030`; draw at `f_802757d0` | 2x / 2x / 2x + 1d | `0ba2f076`, `53fcaee4`; `d0cc4f48` | storage; H: #4169 | #3663, #3711 | — |
| 59 | M | `pass_dof` 0x80280270 | 2d / 2d / 2d | `65ecafe5`, `fde3faeb` | 960×540 #3629, #3630; then #3570 | — | present |
| 60 | M | `pass_fog_type3` 0x802a54e0 | 1d / 1d / 1d | `1371acdc` | #3570 on #3711 | #3584, #3618, #3663 | — |
| 61 | M | Vfx at `f_8027c330` (`layer_post_effects`) | 9d / 7d / 7d | `9cc0bbc4`, `3c7a05d5`, … | #3570 on #3711 | #1717, #3593, #458, #467 | — |
| 62 | M | `pass_bloom_detect` 0x8026a9e0, `pass_bloom_blur` 0x80267200 | 16d / 16d / 16d | `3d60e929`; `0ec6887a`, `90fcf91a`, `3fd7fda7`; `327d63b5` | 480×270 #3720 (c1 #3725) down to 30×16, then up | #3570 | present |
| 63 | M | `f_8027f3a0`: `f_809ed4d0`, `f_809d0690` | — / — / 1d + 11d | `e598b4cf`; `ed2f2161`, `85cafcc3`, … | 1×1 #450, #451; #4169 (H) | depth #4304 (H) | — |
| 64 | M | `pass_copy_aa` 0x802abe30 | 1d / 1d / 1d | `e3e07e0e` (hdr_compose) | #3647 | #3570, bloom #3721 | present, the tonemap |
| 65 | M | `smaa_ndsr_blend_dispatch` 0x81503720 | 3x / 3x / 3x | `26fe0c70`, `685adb41`, `e7a39928` | edges #3648, weights #3649, result #649 | #3647 | present, SMAA |
| 66 | G | `pass_final_blit` 0x80285b00 | 1d / 1d / 1d | `3a537638` | window #1 | #649 | present |

`sample_hyrulefield_adult` and `sample_kakariko_child` have no seed capture. Their drawlogs have no call chains, pass
keys, job draws or targets, so their passes match the rows above by program only (I). They also show groups that no
seed capture has:

- Kakariko: 12 draws at 1536×1536 (`9516beb5`, `c93d6772`); two 384×384 groups (`2daa9cb2`, `f17a2a51`, `ca3dd7cf`);
  `c3a485b1` at 1920×1080, twice; 25 draws at 960×540 (`deee85ee`, `02f5be3b`, `f538d8a4`).
- HF adult: a 768×768 group and a 384×384 group (`898e9662`, `2daa9cb2`); `c3a485b1`; 4 draws at 1920×1080
  (`f29cc868`, `fe5f29b9`, `c55feed5`).
- Both: a 64×64 to 1×1 chain (`e41efd2a`, `2cb462b8`; owner U).

A seed capture of each scene would place these groups.

## The pass verifier

`tools/verify/verify.py` compares the zoo with the game one step at a time, in the order of the table above.
`targets` compares the passes' output targets; `inputs` compares what each draw reads.

Capture the game at the sample's present, then run the zoo on the same scene. Make the sample from the same run
(`tools/dump/sample_from_run.py <run>`), so the history words (wind, clocks) match. The HF sample is made from
`verify_hf_batch15`, which also holds the instance cull dumps (`cullwalk/`, `instances.tsv`) the occlusion classes
read. Its present 1500 does not re-render the env cube, so it has no cube face passes (128×128) to compare:

```sh
ounce/target/release/ounce run oot --headless --exclusive --seconds 40 --name verify_hf_batch15 \
  --set fs.overlay=$PWD/work/overlay/sample_hyrulefield_child --set input.fixed_step=60 --set debug.seed=0x5eed \
  --set shot_every=300 --set debug.logpatch=1 --set debug.texdumpprog=27e4d19777b634e0 \
  --set debug.blockdump=1500 --set debug.drawlog=1500 --set debug.texdump=1500 \
  --set debug.dump=1500 --set debug.dumpw=4096 --set debug.dumpraw=1 --set debug.modelwalk=1 \
  --set 'debug.guestlog=[[84c9e740]]+2e8:2,[[84c9e740]]+1e8:8,[[[84c9e740]]+1e8]+d84:16' --set 'debug.watch=$bakew+28:4'
build/zoo/zoo/zoo --validate --scene hyrulefield_child --goldens work/zoo/goldens --out <out> --dump-bloom --trace
work/venv/bin/python -I tools/verify/verify.py targets verify_hf_batch15 <out> [--all]
work/venv/bin/python -I tools/verify/verify.py inputs verify_hf_batch15 <out> [--draws] [--pass N] [--words]
```

The blockdump holds each bank as the CPU wrote it at the draw. The camera block c3 is not what the game's GPU
read: the blockdump reads it at the list's replay, before the frame's later writers (B693, layer step 1) (`blocks-camera.md`, "Captures and the frame's c3"). hr.compare reads it at the submission.
Treat a difference in c3's per-frame words (the clocks, the cloud shadow projection, the light grid) between the
game's targets and the zoo as possible capture timing, not a zoo error. To see the bytes a draw actually read, use
`debug.ubopeek=<fs key>@<x>:<y>:<z>`.

Use the overlay and settings the zoo's sample was captured with. For Kokiri and Deku, use the seeded samples: capture
`verify_seed_kokiri_day` / `verify_seed_dekutree` and run the zoo with `--scene seed_kokiri_day` / `seed_dekutree`.

Each present logs "job lists never called" for any render-job list with draws that no list called. In a capture frame
the line must be absent, or the game's targets lack those draws. It is logged only in the first frames after a scene
loads, for one key.

- **Game side.** `debug.dumpraw` writes each dumped target's texels losslessly (`.f32`, `.u32` or `.s32`) next to its
  PNG. `dump_<present>/index.tsv` gives each item's list serial (`ls`), render-target setting, program and
  attachment. The draw log and `blockdump.tsv` carry `ls` and `dn` (the draw's number in its list), which join them.
  A `verify exec` line maps each job to the list and pass that ran it.
- **Zoo side.** `--trace` writes the second frame's draws and dispatches: `trace.tsv` (pass, code keys, blocks,
  handles), `trace.bin` (block bytes) and `trace_names.tsv` (image ids by asset or member name).
- **`targets`** reads `tools/verify/targets.json`: one row per zoo target, with its pass-table row and a selector for
  the game's dump item. Per target it prints the max and mean error and the pixels beyond the format's rounding. It
  stops at the first target that diverges, unless `--all` is given.
- **`inputs`** aligns the zoo's passes with the game's by size and order, keeping the alignment that shares the most
  draws. Within a pass it matches draws by code keys and world position (c4, within 1 cm). It compares only the words
  each stage reads: `work/shaders/cbufreads` (built by `tools/shaders/build.sh`) lists them from the shader seed, cached
  in `work/verify/reads.txt`. It prints runs of wrong words (stage, bank, offsets, draws, game vs zoo, STOPGAP id from
  `tools/verify/stopgaps.json`) and the textures bound differently. Words within 2^-16 relative are counted as float
  noise and not listed.

- **The cull classes** (`inputs`, when the run has `debug.modelwalk`'s `cullwalk/`). The verifier puts each zoo
  draw that has no game draw at its world into a class, so a draw the game occlusion-culled is not counted as a
  mismatch. hr does its own occlusion culling, and drawing more than the game there is correct. The classes come
  from the game's instanced placements: the model walk's instance lines (I, +0x86, the translation, the sphere) and
  `cullwalk/` (the cull view `list0_view0.bin`, its camera record `camera_<[view+0x18]>.bin`, the per-view records in
  `instances.tsv`). They follow `shadows.md` "Recipe: the per-view instance cull" for the main view:
  - `draw bit`: +0x86 bit 0 is clear.
  - `near`: r − v.z < near.
  - `side plane`: r ≤ the largest of the 4 planes' n·v − d.

    `near` and `side plane` are computed in float32 in the recipe's order.
  - `occluder`: the placement passes all of the above, but the game did not draw it.
  - No instance of the draw's model lies within 1 cm of its world. The class says what the walk covers, because the
    walk lists only the models of the pre-actor cull lists:
    - `no instance at its world`: the model has instance lines, none at this world. The game did not display that
      placement.
    - `walk model, no instance lines`: the walk lists the model without instance lines. This is a type with one
      displayed placement.
    - `terrain, not walked`: a terrain draw.
    - `model not in the walk`: real actors and models that are not instanced.

  The join takes the instance of the draw's model whose translation is within 1 cm of the draw's world. Only
  `occluder` in the main view's passes (the size of the game pass with the most draws) is accepted. Every other
  class, and every class in the other passes, stays a mismatch: the cascades keep their bits when the occluder culls
  the main view (step 8).

  As a self-check, a record whose v.z equals the computed one was written by this cull of this camera. Such a record
  must have the main bits only when the computed class is in view; a contradiction stops the verifier. The view bit
  `[I+0x70]` is not dumped. A current record shows that the instance reached step 4, so for the `occluder` class
  both bits were set.

  In `verify_hf_batch15`, 865 of the 949 records are current and none contradicts the computed class. The other 84
  include 6 instances without a record and every instance of 28 models whose records were not written by this cull
  (their v.z does not fit this camera, and their visible lists disagree with them; which cull wrote them is open). For those, the class rests on the
  computed test alone.

  With hr's per-instance cull of the main view (`hr/renderer.cpp`, the pre-actor instances), the zoo's frame on
  `verify_hf_batch15` has no `near` or `side plane` draws left in the main view (before: 258 and 726). Its `occluder`
  draws (110, 52 placements) stay accepted. Two FlagEmblem_A_01 placements stay as `draw bit`
  (`STOPGAP(preactor-slot-state)`), and the 1773 matched draws are unchanged.

  With the precomputed culling gate (`hr/map.cpp`, pre-actor.md "Recipe: precomputed culling"), the zoo hides 392 of
  the 1467 displayed HF pre-actor placements (6 active boxes). `no instance at its world` goes from 238 main and 17
  other draws to 0. Mismatches go from 4857 of 4967 to 4211 of 4321, and the HF draws from 8944 to 8215. Matched draws
  go from 1773 to 1768: the gate hides two placements that the game draws (Land_HrlField_Torch_A_01 `0xd5dabcfbe6d9f638`
  and Land_LakeHrl_HouseOutside_A_01 `0x719631a8f17955f3`), both in all six active lists. Neither has an instance line
  in the walk.

  With the real-actor bypass (pre-actor.md "Real actors are not gated by their own Hash"), 52 HF placements pass the
  presence judge and skip the gate; matched draws go to 1770 (the torch `0xd5dabcfbe6d9f638` is back) and mismatches
  are 4219 of 4329. The house is not a gate error: the game's 26 draws at that world carry the bake word of
  Land_LakeHrl_HouseOutside_A_04 `0xdb26d4d3541ac4e5` (G1_1_2), the placement that shares _A_01's world.

  With the streamed bake files and their slots (`hr/bake.cpp`, light-probes.md), the c4 +0x84 / +0x88 words of the
  matched draws all equal the game's (before: 1284 wrong draw-words in 106 runs), so `--isolate` writes them too.

Limits:

- The zoo's dispatches are traced without their uniform bytes, so their words are not compared.
- Compute outputs (SMAA, the fog volumes) are not dumped on the game side.
- The zoo issues about ten times the game's draws (the game culls), so most zoo draws have no game partner.

`debug.guestlog=<expr>[:<bytes>],...` logs guest memory at the dump's present. An expression is a hex address or
`[<expr>]` (the qword at it), followed by `+hex` / `-hex` terms. A static-image address is given in `labels.txt`'s
layout. For example, `[84c9e740]+2e0:16` logs 16 bytes at 0x2e0 into the object `g_84c9e740` points to.

`debug.watch=<expr>[:<bytes>],...` takes the same expressions (default 4 bytes) and logs every write that changes
them, from the present the root exists, as `watch: <expr> = <address>: <old> -> <new> by exe+<host pc> (guest lr <lr>
< <f1> < <f2>) on <thread> at present <n>`. `tools/re/samap.py --game oot <offset>` names the host pc's function;
the guest lr and the two frames name the callers. A change logged "by a writer not seen" was made by another thread
while the page was open (runtime/texwatch.c has the details).

`debug.trace=<pc>[:<item>;...],...` logs each entry of a traced guest function: its items (`x0`..`x3`, `w0`..`w3`,
`[xN+hex]` for a u32, `[xN+hex]q` for a u64), x30 and six frames up the x29 chain. Only the pcs that
games/oot/patches/diag_trace.c hooks can be traced; any other pc stops the run. Adding one takes a PATCH_AT line and a
game rebuild.

`debug.modelwalk=1` logs the following at the dump's present (diag_trace.c gives the layouts):
- each model on the render job lists and in the population groups, with each shape's runtime cull sphere;
- the projection-shadow items.

`debug.cullplanes=1` logs the cascades' cull planes from `cull_cpu_shapes`, at the dump's present and at the present
before it.

An expression may start with `$name`, a root a patch sets with `texwatch_root_set`. For example, `$player` is the
player object, which diag_trace.c's 0x832c4e7c site sets, so `debug.watch=$player+31c:12` works.

## Open questions

- Short bindings: the draw log prints each uniform buffer's address but not its bound size, so "bound smaller than
  read" cannot be tested. Program `cac5e39c810dd741` (688 B read, 128 B bound) is not in the Kokiri frame. Testing it
  needs the bound size in the draw log (a renderer change).
