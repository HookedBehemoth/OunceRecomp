# The UI

The UI stays the game's: its layouts, pane drawers, constants and shader choice. Its draws take the same path from NVN to
Vulkan as every other draw. How it meets hr's picture is in [presenting](seam/presenting.md).

- `ui_layer_draw` 0x81557ca0 walks the draw list (`f_81558540`). `ui_pane_draw_dispatch` 0x8154abb0 calls a pane's vtable slot +0x28: kind 1
  `ui_picture_draw` 0x81550720, kind 2 `ui_text_draw` 0x8155cd80, kind 5 `ui_capture_draw` 0x8154ee50. Glyphs: `font_glyph_cell_write_b`.
- Pane shaders read packed handles (`texture_id | (sampler_id << 20)`), so the game's sampler ids must stay.
- Every UI layer seen has a 3840 × 2160 space, origin in the center, Y up.
