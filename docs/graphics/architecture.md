# Architecture

## Direction

OoT logic remains guest code, and so do OoT's shaders. The host replaces the machinery by which the game issues GPU
work: memory, buffers, textures, samplers, render state, bindings, draw recording, synchronization and presentation.
It does not reimplement what the game draws. Each draw the game issues becomes a host draw record that binds the
game's own shader program (translated to SPIR-V by the renderer's existing translator) with host-owned resources. No
NVN command records are produced for migrated subsystems.

The host renderer has three layers:

1. Runtime replacement seams in `games/oot/patches` and `runtime`.
2. A C host graphics ABI in `renderer/api/graphics_host_api.h`.
3. Vulkan resource, draw, frame and readback implementations in `renderer`.

## The draw record

The ABI's unit of work is a draw record, the same for UI and scene work:

- the game's shader program, as a host program handle made from the game's shader code
- render state (blend, depth, raster), as a host state handle made from the game's state description
- uniform and storage data per stage and slot, copied by value or as host buffer ranges
- textures and samplers per stage and slot, as host handles
- vertex and index buffers, as host buffer ranges or bytes
- draw parameters: primitive, counts, base vertex, instances

Records are grouped into passes: a pass names its target and its size, and runs its records in order. The renderer
binds each record exactly as the game's shader expects, so a shader's interface (slots, block layouts, vertex formats)
is the game's, read from the game's binding calls, never redesigned by the host.

## Rules

- One graphics path per migrated subsystem. No translated-command fallback.
- Host handles are renderer identities; guest addresses and NVN objects are compatibility data only.
- The game's shaders are kept. A host shader exists only for host-only work (composition, upscaling, presentation).
- Seams capture what the game binds at its binding calls (the arguments of its program, buffer, texture, sampler,
  state and draw calls), not a reinterpretation of the data the shaders read.
- A frame's CPU work is captured by value or copied into host-owned frame storage before submission.
- Guest code may retain gameplay, animation, layout, constant building, culling inputs and pass selection.
- GPU memory allocation, texture creation, draw emission, synchronization and presentation belong to the host.
- Reaching an old path for a migrated subsystem is a strict error in diagnostics and a stop in production validation runs.

## Initial placement

- UI: record the draws `ui_layer_draw` issues, then stop the NVN calls behind them.
- Scene: record draws at model/material draw boundaries, then replace pass orchestration.
- Resources: host programs, states, samplers, buffers and textures exist before either renderer stops emitting NVN work.
- Frame: host submission/present replaces NVN queues only after all scene/UI work is on host APIs.
