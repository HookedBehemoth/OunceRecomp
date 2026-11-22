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

## Pane renderers

`ui_layer_draw` walks the layout's draw list (`f_81558540`) and calls `ui_pane_draw_dispatch` (`f_8154abb0`) for each
pane. The dispatch calls the renderer object at pane + 8 through its vtable slot +0x28. `ui_pane_build` makes that object
from the pane kind (pane +0xa8 bits 22..25) and stores the vtable whose GOT entry is listed below, plus 0x10:

| Kind | GOT entry | Draw | Host item |
|---|---|---|---|
| 0 | `0x84cb7100` | empty | none |
| 1 | `0x84cb7120` | `ui_picture_draw` (`f_81550720`): material, a mask quad when the mask object's +0xd0 bit 6 is set, then one quad | `HOST_GFX_UI_TEXTURE` |
| 2 | `0x84cb7128` | `ui_text_draw` (`f_8155cd80`): material, then one instanced draw per font sheet | `HOST_GFX_UI_GLYPH_RUN` |
| 3, 4, 6, 7 | `0x84cb70a0`, `0x84cb7110`, `0x84cb7118`, `0x84cb7108` | empty | none |
| 5 | `0x84cb70b0` | `ui_capture_draw` (`f_8154ee50`): material, then one quad over a captured texture | `HOST_GFX_UI_CAPTURE` |

Every quad uses the layout's shared index buffer (resources +0x8f0, primitive +0x900, index count +0x8fc) through
`draw_elements_instanced` (`f_8008f840`). Positions come from a 0x90-byte vertex constant buffer bound by
`ui_material_setup` (`f_8150a630`) at vertex slot 0, not from vertex data.

`ui_material_setup` reads the material at renderer + 0x30:

- +0x58 bit 14 enables the material. Without it, no binding is made.
- Bits 15..17 hold the texture map count (0..7). Bits 5..6 hold the blend preset (`ui_material_blend`, `f_8150b6e0`). The
  preset selects the blend state at resources + 0x140 + preset * 0x30.
- +0x30 points to the maps, 0x50 bytes apart. Each map's texture descriptor is at +0x48; -1 selects the layout default
  (resources + 0xa90). Bytes +0x5c.. select the map's sampler from the table at resources + 0x1d0.

The text draw reads the text box at renderer + 8:

- If +0x17c bit 2 is set, the box is hidden unless `f_8152d970` makes an exception.
- The font is at +0xe8, and its vtable slot +0xe0 returns the sheet count.
- Per sheet, the glyph count is the u16 at [+0x248], and the texture is at [+0x110] (-1 means none).
- `ui_text_instance_count` (`f_8152c510`) turns a glyph count into the instance count. It doubles the count for one
  +0x17c mode and adds the count again when bit 4 is set.
- The glyph instances are the vertex buffer at +0x118 (+0x120 bytes).

The host seam classifies panes by these vtables and decodes materials and glyph sheets as above. The glyph counts are
filled at `0x8155ce9c`, after the draw's own font call, because a PATCH_FUNC cannot make a computed guest call.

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
