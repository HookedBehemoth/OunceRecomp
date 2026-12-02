# OoT graphics architecture plan

This directory describes how OoT runs directly on platform-agnostic Vulkan (AMD, NVIDIA, Intel; Linux and Windows) without unified-memory `claims` hacks and without a record-then-decode command layer.

- **Keep the scene renderer, UI renderer, and original shaders.** Guest code keeps `pass_scene_pipeline`, `ui_layer_draw`, render jobs, and shader logic; shaders continue to be recompiled from Ampere to SPIR-V (and the translator may evolve, e.g. descriptor heaps).
- **One recording, submitted in game order.** Command calls from the NVN proc table record directly into Vulkan command buffers once — no `REC()`/`NOP_*` byte-stream encoding and decoding, no second UI pass recorder, and no command reordering.
- **Eliminate unified-memory `claims` at the allocation bottleneck.** Textures and render targets become host-owned `VkImage`s; buffer memory is backed structurally by `DEVICE_LOCAL` VRAM (with automatic dirty-page sync for CPU-written buffers) and `HOST_VISIBLE | HOST_COHERENT | HOST_CACHED` memory for small bidirectional CPU/GPU buffers.
- **Fatal on every stub.** During implementation, every stubbed or unimplemented entry point, opcode, or pool class calls `hos_fatal` immediately. No silent skips and no legacy fallback.

- [Reference of the rebuilt engine code](../../libs/docs/README.md)
- [Shadows that are not in libs](shadows.md), [the post chain that is not in libs](post-chain.md)
- [Architecture](architecture.md)
- [GPU memory and buffers](memory.md)
- [Textures and render targets](textures.md)
- [Scene and pre-recorded lists](scene.md)
- [Pre-actor placements](pre-actor.md)
- [UI renderer](ui.md)
- [Submission, synchronization and present](frame.md)
- [Frame passes the zoo does not reproduce](frame-passes.md)
- [Where our renderer hooks into the game](seam/README.md)
- [Responsibility: ours or handed over by the game](responsibility.md)
- [hr in the game process](hr-in-process.md)
- [Zoo inputs: every hard-coded value and its game source](zoo-inputs.md)
- [Open RE work by topic](open-work.md)
- [Open run requests, grouped into game runs](run-requests.md)
- [AoT and patch capabilities](aot.md)
- [Migration and validation](migration.md)
- [Implementation progress](progress.md)
