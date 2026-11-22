# Implementation progress

## Current stage

Stage 2 is in progress: the host ABI and runtime seam are complete. OoT panes are classified by their renderer class and decoded into semantic UI items (material maps, blend preset, mask, glyph sheets) observed around `ui_layer_draw`. The legacy renderer still executes; wholesale UI ownership is not yet claimed.

## Completed

- Migration architecture and subsystem ownership mapped.
- OoT GPU memory, texture, UI and scene replacement boundaries identified.
- Documentation structure created.
- `graphics_host_api.h` defines host handles, buffers, textures, uploads and semantic UI batches.
- Runtime forwarding validates the complete API and has no NVN/list fallback.
- Renderer export installs the host table at load time.
- Runtime/renderer version negotiation and bumps were removed.
- A game-free C harness validates forwarding and UI batch accounting.
- `f_8154abb0` pane dispatch is observed into host items without altering the legacy draw.
- `ui_layer_draw` starts/ends semantic batch collection and submits a host-owned snapshot.
- `f_81559630` render-segment calls are counted separately; Kokiri observed 180 during initial UI setup and none in steady play.
- Host reports distinguish pane item counts from transient render segments without retaining source addresses.
- The pane renderer classes are mapped (docs/graphics/ui.md, "Pane renderers"). Only kinds 1 (picture), 2 (text) and 5 (capture) draw. Items are classified by vtable, replacing the guessed "kind 7 = text" decode, and an unknown class is logged.
- Items carry the material's texture map count, first texture descriptor (guest identity until textures are host-owned), blend preset, mask and no-material flags.
- Text items count glyph instances per font sheet. The count is filled at `ui_text_draw` +0x11c, after the game's own font sheet-count call.
- Kokiri steady play: about 4 pictures per non-empty batch, no captures. A text run (9 glyphs) appears only during setup.
- The pause menu (`kokiri_menu`: PLUS, then R through the pages) is the real UI load. It has about 15-22 pictures per
  non-empty batch and text runs averaging about 8 glyphs (10.6k runs, 87.6k glyphs in the 18 s it is open), with no unknown classes and still
  no captures.
- Items carry their quad in layer target space: a 2 x 3 transform from the pane's global matrix moved to the quad's
  centre, the size (with its extension) and the pane's alpha. Pictures matched the guest's own vertex constants in
  72,646 of 72,665 cases over the menu run. The exception is one pane drawn in a capture's space.
- Batches carry the layer's target size from the draw's view object (3840 x 2160 for every layer seen). The renderer
  rejects a batch with items and no size. It counts items whose quad misses the target: about 6% in the menu, from the
  neighbouring pages.
- Pure decode coverage checks class mapping, visibility, geometry, transform, size extension, alpha, material, mask,
  glyph sheets and hidden text boxes.
- The renderer aggregates batch/item counts every 1,000 submissions.

## Tests

- `cargo test -p ounce-tests host_gfx_api`
- `cargo test -p ounce-tests strict_known_list`
- `ounce/target/release/ounce-lift scan --game games/oot`
- `python -I tools/re/labels.py --game games/oot check`
- `ounce build oot`
- `ounce test oot` (`kokiri` and `kokiri_outdoor`: PASS)
- `ounce test oot --name kokiri_menu` (PASS; 2 golden runs recorded with the game still drawing the UI)

## Next

- Resolve each layer's target identity (which render target it draws into).
- Decode the corner colours (`ui_material_constants`, picture `f_8151b620`), material colours and texture coordinates
  from their sources, as the transform is now.
- Decode text placement from the glyph instances (text box + 0x118). A text box's constant matrix is not its pane's.
- Find the panes drawn in a capture's space (+0xa8 bit 26, identity constants).
- Find the path the menu's captured panes take: kind 5 never draws in Kokiri or the menu.
- Decode sampler selection (material +0x5c..) and the blend preset table (resources +0x140).
- Replace pane renderer leaf dispatch once all item classes are decoded.
- Implement host UI item rendering and glyph atlas uploads.
- Add host buffer/texture allocation behind the ABI.

## Legacy paths removed

- Renderer/runtime API version checks and bumps.

No OoT NVN command path has been removed yet. The new seam is intentionally strict and incomplete until the next UI stage.
