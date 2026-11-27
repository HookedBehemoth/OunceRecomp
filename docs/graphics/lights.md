# Local lights (slice 39, stopped early: the user moved priorities to foliage and volumetric fog)

C = traced in code or read byte for byte from the files and the captures. I = inferred. U = untraced.
No zoo code changed in this slice. Labels: bake_light_resource_request, bake_light_resource_ctor,
bake_light_cube_draw, scene_listener_draw, view_frustum_cluster_dispatch (games/oot/labels.txt).

## 1. The bake light files: `Bake/Light/<map>.bklight.zs` (C)

- **Loader:** `f_80845540+0x6cc` formats `"Bake/Light/%s.bklight"` with the map name and calls
  `bake_light_resource_request` (0x82d03180) on `[[[g_84c9e740]+0x1e8]+0xc70]` ("Game.Bake.LightResourceMgr").
  - The manager's state word +0x28 is 1 while it loads and 2 when it is ready. `bake_light_cube_draw` draws only at 2.
  - The resource class is registered under the extension "bklight" (f_80b15d80+0x144, factory vtable 0x84c79938).
    The factory's slot 7 (f_80b17630) makes a 0x50-byte object; `bake_light_resource_ctor` (0x80b176e0) sets its
    vtable 0x84c799d8.
  - U: the parser itself (the vtable slots read did not lead to it). The record layouts below come from the file and
    from the draw code that reads +0x20/+0x28.
- **Compression:** zstd with the romfs dictionaries (`tools/dump/zs.py`; plain `zstd -d` fails with a dictionary
  mismatch).
- **Layout** (C: the sizes add up exactly for KokiriForest_Child, 7932 bytes):

| Offset | Contents |
|---|---|
| +0x00 | "BKLT" |
| +0x04 | u32 version = 1 |
| +0x08 | u32 count of points P |
| +0x0c | u32 count of spots S |
| +0x10 | u32 count of area lights A |
| +0x14 | P × 28 bytes: float3 position, float3 colour (intensity), float radius |
| then | S × 52 bytes: float3 position, float3 direction, float3 colour, outer angle (deg), inner angle (deg), 1.0, 0.01 or 0.1 (I for the last three) |
| then | A × 60 bytes: float3 position, float3 normal, float3 tangent, float3 colour, width, height, 1.0 (I for the names) |

- The counts: Kokiri child 144 / 10 / 56. Kokiri's spot 9 is at (-66.0, 108.7, -62.7), straight down, colour
  (4000, 4000, 2164), 80° / 20°.
- **Readers:**
  - `bake_light_cube_draw` (section 4) reads the point list (+0x20 count, +0x28 records, 28-byte stride, C).
  - U whether any per-frame light list reads these files. The material FS's records come from the agl EnvObj system
    (section 2), not from bklight.

## 2. The per-frame light list (C for the structure, U for the CPU writers)

### The GPU side

- **The cluster assignment is a GPU compute:** agl_common `view_frustum_cluster` (sharcb, three variations by
  SHADER_TYPE).
  - Var 0 = `138596a0ca6720c8`, 1x1x1. It clears AglTempSSBO (0x40 bytes, the atomic list allocator).
  - Var 1 = `4f38333932b6953e`, without occlusion depth.
  - Var 2 = `7984161db3e053b5`, with AglOcclusionDepthData.
- **The dispatcher:** `view_frustum_cluster_dispatch` 0x80295f30, called by pass_compute_242 (pass_scene_pipeline),
  pass_snapshot and pass_env_cube_capture_face.
  - First var 0 (one group), then a barrier when +0x578 is set.
  - Then var 2 with (sizeX·sizeY·sizeZ + 95) / 96 groups, var 1 when there is no occlusion object (+0x5e8 = 0).
  - Bindings (C, by the slot names the program setup gives, heap_graphics_rest's case 0x80b76978): the UBO +0x430,
    ClusterData [+0x420], EnvObjBoundingData [+0x428], EnvObjIndex +0x4b8, the temp counter +0x548, the occlusion
    depth from [+0x5e8] + 0x2bb0 + 0x90 · byte +0x13. (Corrected 2026-11-27: this line had +0x420 / +0x428 / +0x4b8 as
    bounding / index / cluster data.)
- **Every sample runs var 0 and then var 2 with 504 groups** (drawlog `dispatch lr 0x80665580`, and the blockdump holds
  every input):

| Binding | sample_kokiri_day |
|---|---|
| s0 occlusion depth | 0x124c40000, 0x3980 bytes |
| s1 ClusterData | **0x124e70000 = gsys_view_proj_data (vpd)**, 0x980000 bytes |
| s2 EnvObjBoundingData | 0x1265c4000, 0x14000 bytes |
| s3 EnvObjIndex | 0x124e60000, 0x1000 bytes |
| s4 temp | 0x120681ec0, 0x40 bytes |
| u0 cViewFrustumClusterHeader | 0x124c30f00, 0x100 bytes |

- **The UBO in Kokiri** (reflection names from the sharcb):

| Field | Value |
|---|---|
| mSizeY | 18 |
| mSizeXY | 576 |
| mListHead | 0 |
| mListDataSize | 4 |
| mElementHead | 0x2f400 |
| mSizeX | 32 |
| mSizeZ | 84 |
| mListTypeMax | 2 |
| 1/sizeX, 1/sizeY | as stored |
| near (+0x38; the 0.1 read at +0x34 was misplaced: +0x34 is 1 + 2t / sizeY, view_frustum_cluster_header_write 0x800759b0) | 0.1 |
| cViewMatrix | +0x90 |
| cEnvObjNumArray (+0xc0) | (4, 1, 0x22, 0) |

  So 32 × 18 × 84 = 48384 clusters of 4 words each, then the element list from word 0x2f400.
- **EnvObjBoundingData:** 80-byte records with a u32 kind (1 sphere, 2 cone), -1, then the bounds.
  - Kokiri's first record is a cone from (-51.9, 100.3, -62.8) to (-51.9, 120, -62.8), direction (0, -1, 0),
    cos / sin (0.9744, 0.225).
- **EnvObjIndex:** u32 indices (Kokiri: 2, 3, 4, 5, 12, 13, 14, 15, 16).
- **gsys_env_obj_data (eod):** a 16-byte header (count, 0, capacity 0x400, 0), then 96-byte records.
  - Kokiri has 8 records:
    - 3 of type 1 (spot): colour, position + cos, an axis, direction, 0xff/0xfe, and a radius / index;
    - 2 of type 100 (point: colour, position, radius 20);
    - 2 of type 102 and 1 of type 202 (other env objects; I: the projectors of EnvObjMgrParam).
  - Record 0 is the spot at (-51.9, 120, -62.8): colour (463, 382, 326), +0x54 = 7.5.
- **The light sources (I/U):**
  - The agl EnvObj system: `agl/EnvObjMgrParam/<map>.bgyml` lists directional lights and projectors.
  - game::gfx LocationalLight:
    - `System/GameGraphics/LocationalLightScenePlacement/<map>.bgyml`: Kokiri's is empty. Deku's has one volume-fog
      spot, "01_As_Sunlight_Volumefog" at (0.11, 149.9, -0.78).
    - Actor light rigs: the LocationalLightRig*Setting files.
  - The CPU writers (C, 2026-11-27): env_light_gather 0x80366e00 / env_light_gather_one 0x80366a20 (the eod and
    bounding records, the index lists and counters, the depth range), view_frustum_cluster_frame_begin 0x80365cf0,
    ubo_view_small_block_write 0x80075d40 with view_frustum_cluster_header_write 0x800759b0 (the UBO; ported:
    hr/port/render/view_frustum_cluster_header.h). The light classes' record writers (their vfunc +0x60) are not
    traced (U).

### What the material FS reads (C: the IR of model_opaque_db42548a_fs, work/handover/shadow_ir)

- The cluster word is ((cz · c3[0x944]) + cy · c3[0x954] + cx) · c3[0x94c] + c3[0x948], with:
  - cx clamped to c3[0x954] - 1;
  - cy clamped to c3[0x940] - 1;
  - cz = log-depth slice (c3 0x96c / 0x970), clamped to c3[0x958] - 1.
- The FS reads vpd[w] (count) and vpd[w + 1] (start). Light i (1..min(count, env 0x710)) is
  vpd[start - 1 + i + c3[0x950]]. Its record is eod +16 + 96 · index (the type at +0, more at +4, +32 ...).
- **The main view's c3 cluster header is the default in every sample** (C: blockdump, the most-bound c3 of
  sample_kokiri_day, sample_dekutree and sample_hyrulefield_child):
  - 0x940..0x95c = (1, 1, 0, 0, 0, 1, 1, 0), 0x978 = 0.1;
  - so listDataSize = 0 and elementHead = 0, while the compute's UBO has 4 and 0x2f400.
- **Corrected 2026-11-27 (C):** the GPU-visible default is not the game's rule. f_803637c0 (calc bit 3) writes the
  default through ubo_model_scene_view_write (0x803651f4), then ubo_view_camera_write (layer step 1) copies the cluster
  header [view+0x2d8]+0x390 into the same copy (0x806dcf00..0x806dcf18); both run under the same gate (h[V+0x54dc]
  bit 0, f_803637c0 0x80363a48). The captured default came from the comparator reading the draws' blocks at the list's
  replay, before layer step 1 had written the copy (blocks-camera.md, "Captures and the frame's c3"). Read at the
  submission, the drawn m21 is the cluster header (Kokiri p1100, run m21lag0b). The table below is what that early
  read gave.
- **Consequence (C, from the captured vpd and eod):** every pixel reads cluster 0's type-0 count and start. It then
  reads its "indices" from the cluster-header region of vpd (no element-head offset):

| Sample | vpd[0], vpd[1] | index read | eod record |
|---|---|---|---|
| kokiri_day | 1, 0x1ebe | vpd[0x1ebe] = 0 | record 0, the spot (radius 7.5): at most a local effect near (-51.9, 120, -62.8) |
| dekutree | 1, 0x2fd | vpd[0x2fd] = 0x3c6 = 966 | record 966, past the 8 in use: all zeros, type 0, colour 0 → no contribution |
| hyrulefield_child | 0, - | | no local light |

- vpd[1] is the cluster's start from the GPU's atomic allocator, so the index the FS reads depends on the GPU's
  atomic order. It is **nondeterministic in the game itself**.
- U: who writes c3 0x940..0x97c, and why the main view keeps the default header. The next step is to trace the
  writer (`re field 0x954` stores, the gsys context update) and its condition, before deciding whether the zoo should
  reproduce the read.

## 3. Light visibility (#245), the shadow prepass light buffer, local shadows (U: not reached)

- `light_visibility_pass` 0x80658660 and `render_light_visibility_readback` 0x80354060 (labels) work on lights with a
  counter block (light +0x720, +0x5f8 bit 14).
  - Not read this slice. U whether the material FS reads their output: the FS IR's storages are vpd, eod and
    user1/user2 only.
- Local shadows (`pass_local_shadow` etc.) are L-size and not started. Kokiri draws them (s30 p1500: 18 draws into
  1024×1024 and 1 into 1920×1080, frame-passes.md M27d). Dekutree draws 4 × 256² maps (s28): U which light they belong to.

## 4. The bake lights in the env cube faces (C for the draw, U for the gate's writer)

- `pass_env_cube_capture_face` phase 2 calls the scene listener with phase word 2.
  `scene_listener_draw` (0x80279e10) then calls `bake_light_cube_draw` (0x8098bff0), with:
  - x0 = [scene+0xb10], gated by its byte +0x11 bit 1;
  - the face view; s0 = [scene+0xdb0].
- `bake_light_cube_draw`:
  - It waits for the LightResourceMgr state 2 and takes the resource (f_801b1a30).
  - **Points** (list +0x20/+0x28, 28-byte records) need [obj+0x10] bit 0 and a count ≥ 1. The program is
    [[obj+8]+8]+0x10 (LIGHT_TYPE 0).
  - Each point is culled against the face's near / far (+0x1c8 / +0x1cc, minus the clamped radius) and the four side
    planes.
  - The radius is clamped between f_831b08a0 and f_831b0900 of [[obj+0x28]+0x150].
  - The distance fades need obj+0x11 bit 2: bit 3 a near fade (obj+0x14, scale 1/(+0x18 - +0x14)), bit 4 a far fade
    (obj+0x1c..+0x20).
  - When arg4 bit 0 is set, the colour is normalised by its dot with g_83e60f28 / g_83e61114 / g_83e60c68 (I: a
    luminance).
  - The 0x40-byte ObjectUBO: the world matrix (scale = 2 × radius, translation = position) and the colour × the
    fade × f_831b0840 × s0.
  - Then come a 0x50-byte spot loop (cos of the angles, program +0x20) and a third loop (program x25), not read in
    detail.
  - Deku draws 156, Kokiri 6 ([ambient-probe.md](ambient-probe.md) "Passes the zoo does not draw"): these are the file's points after the cull.
- **They share the bklight data, not the per-frame light list.** This is the zoo's next implementable item: a loader
  for the file (section 1) plus this draw in the env cube's phase 2, with the bake_light_resource programs
  ([ambient-probe.md](ambient-probe.md) "Passes the zoo does not draw").

## Next

1. Trace the c3 0x940 header writer and its condition (section 2).
2. Implement the bklight loader and the phase-2 draw (section 4). The draw's three loops are traced well enough to
   start; the spot and area loops need reading.
3. If the header turns out to be the default by code, the material FS's local lights reduce to the table above.
   Reproducing them needs the compute and the eod writer, and the result is nondeterministic in the game.
