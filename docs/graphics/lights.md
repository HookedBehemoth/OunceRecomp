# Local lights: what is not in libs

Clusters, environment objects and bake light draws are code: [gsys: lights](../../libs/docs/gsys-lights.md)
(`agl_ViewFrustumCluster.h`, `gsys_EnvObject.h`, `gsys_BakeLightDraw.cpp`). This page keeps the bake light file, what a
material reads, and open questions. C = traced or read; I = inferred; U = unknown.

## 1. The bake light files: `Bake/Light/<map>.bklight.zs`

`f_80845540` formats the name and calls `bake_light_resource_request` 0x82d03180 (state word +0x28: 1 loading, 2 ready).
Compression is zstd with the romfs dictionaries (`tools/dump/zs.py`). Layout (C: sizes add up for KokiriForest_Child,
7932 bytes):

| Offset | Contents |
|---|---|
| +0x00 | "BKLT", +4 version 1, +8 points P, +0xc spots S, +0x10 area lights A |
| +0x14 | P × 28 (`BakeLightLists::Point`) |
| then | S × 52 (`BakeLightLists::Spot`) |
| then | A × 60 (`BakeLightLists::Area`) |

The records are laid out in `gsys_BakeLightDraw.h`. Kokiri child has 144 / 10 / 56. The parser is U. libs requests the file (`BakeStream::SetUpBakeLights`) and draws it (`BakeLightDraw::Draw`).

## 2. The per-frame light list

Compute (agl_common `view_frustum_cluster`): variation 0 `138596a0ca6720c8` clears the 0x40-byte counter; 1
`4f38333932b6953e` without occlusion; 2 `7984161db3e053b5` with it. Every sample runs 0 then 2 with 504 groups.
`gsys_env_obj_data` is a 16-byte header (count, capacity 0x400), then 96-byte records. Kokiri has 8: 3 spots (type 1),
2 points (100), 2 of type 102, 1 of 202 (I: projectors). Sources: `agl/EnvObjMgrParam/<map>.bgyml`,
LocationalLightScenePlacement (Deku: one volume-fog spot at (0.11, 149.9, −0.78)), and the LocationalLightRig files.

**What a material reads:** cluster word = ((cz · c3[0x944]) + cy · c3[0x954] + cx) · c3[0x94c] + c3[0x948]; then
`vpd[w]` count, `vpd[w + 1]` start; light i is `vpd[start − 1 + i + c3[0x950]]`, record at eod +16 + 96·index; the count is
limited by env 0x710.

A capture's c3 header may be the default (1 × 1 × 1 cluster), because it was read before the engine copied the cluster
header ([blocks-camera](blocks-camera.md), "Captures and the frame's c3"). With the default header the index read depends
on the GPU's order, so it is not repeatable.

## 3. Light visibility

`light_visibility_pass` 0x80658660 (engine code) uses a counter block (light +0x720, +0x5f8 bit 14); not read. The
read-back is `LocalShadowManager::ReadLightVisibility`.

## 4. The bake lights in the env cube faces

`scene_listener_draw` 0x80279e10 (phase 2) calls `bake_light_cube_draw` 0x8098bff0 with `[scene+0xb10]`; the code is
`BakeLightDraw::Draw`. Kokiri draws 6 lights in a face, Deku 156, the Sage Room 1–2.

## Open questions

- The bklight parser, the light classes' record writers (virtual +0x60), and the gate's writer.
- Whether the material shader reads the light visibility result (its storages are vpd, eod and two user buffers only).
