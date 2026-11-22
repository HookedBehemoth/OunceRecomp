# Architecture

## Direction

OoT logic remains guest code. The host owns graphics resources and GPU work. Guest engine functions hand semantic data to host APIs; they do not produce NVN command records for migrated subsystems.

The host renderer has three layers:

1. Runtime replacement seams in `games/oot/patches` and `runtime`.
2. A C host graphics ABI in `renderer/api/graphics_host_api.h`.
3. Vulkan resource, UI, scene, frame and readback implementations in `renderer`.

## Rules

- One graphics path per migrated subsystem. No translated-command fallback.
- Host handles are renderer identities; guest addresses and NVN objects are compatibility data only.
- A frame's CPU work is captured by value or copied into host-owned frame storage before submission.
- Guest code may retain gameplay, animation, layout, culling inputs and pass selection.
- GPU memory allocation, texture creation, draw emission, synchronization and presentation belong to the host.
- Reaching an old path for a migrated subsystem is a strict error in diagnostics and a stop in production validation runs.

## Initial placement

- UI: replace `ui_layer_draw` and its glyph/target paths first.
- Scene: extract host batches at model/material draw boundaries, then replace pass orchestration.
- Resources: new host allocation and lifetime APIs run before either renderer emits GPU work.
- Frame: host submission/present replaces NVN queues only after all scene/UI work is on host APIs.
