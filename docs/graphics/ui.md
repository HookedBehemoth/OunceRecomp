# UI renderer

## Direction

**The UI renderer stays in guest code, and the separate `ui_layer_draw` / `HostGfxPass` seam is retired.**

The earlier UI prototype (`games/oot/patches/oot_host_gfx.c`, `runtime/host_gfx.c`, `renderer/vk_host_gfx.cpp`) hooked `ui_layer_draw` and five binding helpers, copied every block and index buffer by value into a 4 MiB pass buffer, intercepted NVN calls via `host_gfx_ui_active()`, and then re-encoded `HostGfxDraw` back into `NOP_*` structs on the existing Vulkan list. That created a second parallel record-and-decode path while still leaving unmapped direct helper draws and relying on the same underlying memory pools, targets, and Vulkan draw emitter.

Under the single-recording architecture:

- UI layouts, pane renderers (`ui_picture_draw`, `ui_text_draw`, `ui_capture_draw`), constant builders, and shader/texture/blend selection remain in guest code.
- UI draws execute through the **same direct NVN → Vulkan single-pass recorder** as every other draw — no `oot_host_gfx.c` UI pass interception, no `host_gfx_ui_active()` branches in `nvn_native.c`, and no redundant block copying.
- UI textures, font glyph atlas uploads (`font_glyph_cell_write_b`), and UI render targets are owned by the host through the shared texture/target layer ([Textures and render targets](textures.md)).
- UI constant rings are synced automatically through the shared discrete-GPU memory model ([GPU memory and buffers](memory.md)).

## Reference notes (preserved from RE)

For debugging UI passes or glyph uploads:

- `ui_layer_draw` (`0x81557ca0`) walks the layout draw list (`f_81558540`) and dispatches panes via `ui_pane_draw_dispatch` (`0x8154abb0`), vtable slot `+0x28`: kind 1 picture (`ui_picture_draw`, `0x81550720`), kind 2 text (`ui_text_draw`, `0x8155cd80`), kind 5 capture (`ui_capture_draw`, `0x8154ee50`).
- Pane shaders read combined NVN texture+sampler handles (`texture_id | (sampler_id << 20)`), so sampler IDs from the game's sampler pool must remain intact in the shader's texture-handle table.
- Every observed OoT UI layer targets 3840 × 2160 in center-origin, Y-up target space.

## Removal criteria

- Delete the `HostGfxPass` / `host_gfx_ui_*` interception path (`oot_host_gfx.c`, `host_gfx.c`, `vk_host_gfx.cpp` UI draw re-encoding, and `host_gfx_ui_active()` branches in `nvn_native.c`).
- All UI draws (including previously unmapped direct helper draws) execute cleanly through the single direct Vulkan command path with zero suppressed draws.
