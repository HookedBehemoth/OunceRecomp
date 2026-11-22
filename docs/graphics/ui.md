# UI renderer

## Guest/host split

Guest code keeps layouts, pane state, animation, input, localization, text shaping and glyph selection.

Host code owns pane rasterization, clipping, blending, glyph uploads, UI render targets and final composition.

## Primary cut

Replace `ui_layer_draw` with submission of a complete UI batch. A whole pane traversal should produce host draw items, not calls to `nvnCommandBuffer*`.

The item types are initially:

- textured quad
- solid quad
- clipped glyph run
- nested transform group
- offscreen/UI capture

## Related OoT paths

- `pass_ui_layer_b`
- `pass_ui_layer_clear`
- `pass_final_blit`
- `ui2d_canvas_setup`
- `font_glyph_cell_write_b`
- `ui_pane_capture_alloc`
- `ui_serialize_capture`

These paths are removed or retained only as metadata/control glue once host UI ownership is enabled.

## First implementation slice

1. Define host UI batch, quad and layer types.
2. Forward batches through the runtime-to-renderer ABI.
3. Add a strict, game-free harness that counts/latches batches.
4. Decode and submit one real `ui_layer_draw` batch.
5. Implement Vulkan UI draws and composition.
