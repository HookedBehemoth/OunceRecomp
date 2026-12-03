# Local lights: what is not in libs

Cluster code is in [gsys: lights](../../libs/docs/gsys-lights.md). This page keeps the bake light file, the GPU data seen
in captures and open questions. C = traced or read; I = inferred; U = unknown.

## 1. The bake light files: `Bake/Light/<map>.bklight.zs`

`f_80845540` formats the name and calls `bake_light_resource_request` 0x82d03180 (state word +0x28: 1 loading, 2 ready).
Compression is zstd with the romfs dictionaries (`tools/dump/zs.py`). Layout (C: sizes add up for KokiriForest_Child,
7932 bytes):

| Offset | Contents |
|---|---|
| +0x00 | "BKLT", +4 version 1, +8 points P, +0xc spots S, +0x10 area lights A |
| +0x14 | P × 28: position, colour, radius |
| then | S × 52: position, direction, colour, outer and inner angle (degrees), 1.0, 0.01 or 0.1 (I for the last) |
| then | A × 60: position, normal, tangent, colour, width, height, 1.0 (I) |

Kokiri child has 144 / 10 / 56. Spot 9: (−66.0, 108.7, −62.7), straight down, (4000, 4000, 2164), 80° / 20°. The parser is
U. Only `bake_light_cube_draw` (libs: `BakeLightDraw::Draw`) is known to read it.

## 2. The per-frame light list

Compute (agl_common `view_frustum_cluster`): variation 0 `138596a0ca6720c8` clears the 0x40-byte counter; 1
`4f38333932b6953e` without occlusion; 2 `7984161db3e053b5` with it. Every sample runs 0 then 2 with 504 groups.

| Binding | sample_kokiri_day |
|---|---|
| s0 occlusion depth | 0x3980 bytes |
| s1 ClusterData | `gsys_view_proj_data`, 0x980000 bytes |
| s2 EnvObjBoundingData | 0x14000 bytes: 80-byte records, kind 1 sphere, 2 cone |
| s3 EnvObjIndex | 0x1000 bytes: u32 indices (Kokiri 2, 3, 4, 5, 12–16) |
| s4 counter; u0 header | 0x40; 0x100 bytes |

Header (Kokiri): 32 × 18 × 84 = 48384 clusters of 4 words, list size 4, element head 0x2f400, list types 2, near 0.1 at
+0x38. `gsys_env_obj_data`: 16-byte header (count, capacity 0x400), then 96-byte records. Kokiri has 8: 3 spots (type 1),
2 points (100), 2 of type 102, 1 of 202 (I: projectors). Record 0: the spot at (−51.9, 120, −62.8), colour
(463, 382, 326), radius 7.5 at +0x54. Sources: `agl/EnvObjMgrParam/<map>.bgyml`, LocationalLightScenePlacement (Deku: one
volume-fog spot at (0.11, 149.9, −0.78)), and the LocationalLightRig files.

**What a material reads:** cluster word = ((cz · c3[0x944]) + cy · c3[0x954] + cx) · c3[0x94c] + c3[0x948]; then
`vpd[w]` count, `vpd[w + 1]` start; light i is `vpd[start − 1 + i + c3[0x950]]`, record at eod +16 + 96·index; the count is
limited by env 0x710.

A capture's c3 header may be the default (1 × 1 × 1 cluster), because it was read before the engine copied the cluster
header (`ubo_view_camera_write` 0x806dcf00..0x806dcf18). Read at submission it is the cluster's
([blocks-camera](blocks-camera.md), "Captures and the frame's c3"). With the default header the index read depends on the
GPU's order, so it is not repeatable.

## 3. Light visibility, local shadows

`light_visibility_pass` 0x80658660 and `render_light_visibility_readback` 0x80354060 use a counter block (light +0x720,
+0x5f8 bit 14). Not read. Local shadow maps are in [gsys: shadows](../../libs/docs/gsys-shadows.md).

## 4. The bake lights in the env cube faces

`scene_listener_draw` 0x80279e10 (phase 2) calls `bake_light_cube_draw` 0x8098bff0 with `[scene+0xb10]` when its byte
+0x11 bit 1 is set. It waits for state 2. Points need `[obj+0x10]` bit 0.

- Each point is culled by near / far (+0x1c8, +0x1cc, less the clamped radius) and four side planes.
- The radius is clamped between `f_831b08a0` and `f_831b0900`.
- obj+0x11 bit 2 turns on fades: bit 3 near (+0x14, +0x18), bit 4 far (+0x1c..+0x20).
- With arg4 bit 0 the colour is divided by its luminance (I). The 0x40-byte block: world matrix (2 × radius,
  translation), colour × fade × `f_831b0840` × scene+0xdb0.
- Then a spot loop (0x50 bytes, program +0x20) and an area loop, not read in detail.

## Open questions

- The bklight parser, the light classes' record writers (virtual +0x60), and the gate's writer.
- Whether the material shader reads the light visibility result (its storages are vpd, eod and two user buffers only).
