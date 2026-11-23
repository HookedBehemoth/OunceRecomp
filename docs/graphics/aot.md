# AoT and patch capabilities

## Scope of patches under the single-recording architecture

Because command recording stays at the NVN proc table and the scene/UI renderers stay in guest code, OoT needs **far fewer** game patches than a scene-renderer rewrite or the `claims` system:

- **Memory allocation seam:** Hook `ubo_heap_block_alloc` (`0x8005e7c0`) for slab isolation (`0x24` CPU-cached vs `0x22` CPU-uncached) and the few static in-place pool loaders (`gfx_memory_pool_init`). Retire the 400-line per-caller `pools.c` claim table, `nvn_claim_write` instruction hooks, `cull_lists.c` reset/grass-cut `PATCH_NOP`s, `depth_grid.c` staging workarounds, and `gpu_readers.c` where coherent `HOST_CACHED` memory replaces them.
- **Image/target seam:** Keep clean hooks at `agl::TextureDataMgr`, BNTX/glyph/terrain uploads, and DTA render-target allocation so the host owns all `VkImage`s.
- **Render-job secondary compatibility:** Keep the minimal pass-key format and job-sync hooks required by Vulkan secondary command buffers.
- **Hot bidirectional class exceptions:** Whole-function replacement only for bandwidth-hot bidirectional classes (such as `Vfx3` GPU particle records) where keeping the GPU payload in `DEVICE_LOCAL` VRAM matters for frame time.

## Validation and strictness

- Existing `PATCH_FUNC`, `PATCH_AT`, and `PATCH_NOP` checks remain the mechanism for verifying instruction words against the exact game build.
- The executable and `ounce_renderer.so` are built and deployed together with no runtime API version negotiation.
- **Fatal on stub:** Any stubbed proc, unclassified memory flag, unimplemented command, or unmigrated path reached at runtime calls `hos_fatal` immediately — no silent fallback and no dead-code tolerance.
- After deleting `claims` and `NOP_*` record/decode paths, audit the build so no legacy `nvn_claim_*`, `nvn_list_*`, or `NOP_*` code remains reachable.
