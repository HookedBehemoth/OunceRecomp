# Implementation progress

## Current stage

Stage 1: host graphics ABI and the runtime-to-renderer ownership seam are complete. Real OoT resource/UI decoding has not started.

## Completed

- Migration architecture and subsystem ownership mapped.
- OoT GPU memory, texture, UI and scene replacement boundaries identified.
- Documentation structure created.
- `graphics_host_api.h` defines host handles, buffers, textures, uploads and semantic UI batches.
- Runtime forwarding validates the complete API and has no NVN/list fallback.
- Renderer export installs the host table at load time.
- Runtime/renderer version negotiation and bumps were removed.
- A game-free C harness validates forwarding and UI batch accounting.
- OoT has a strict host-UI replacement seam; incomplete decoding stops instead of falling back.

## Tests

- `cargo test -p ounce-tests host_gfx_api`
- `cargo test -p ounce-tests strict_known_list`
- `ounce/target/release/ounce-lift scan --game games/oot`
- `python -I tools/re/labels.py --game games/oot check`
- `ounce build oot`
- `ounce test oot` (`kokiri` and `kokiri_outdoor`: PASS)

## Next

- Decode the first real `ui_layer_draw` pane batch.
- Implement host UI item rendering and glyph atlas uploads.
- Add host buffer/texture allocation behind the ABI.

## Legacy paths removed

- Renderer/runtime API version checks and bumps.

No OoT NVN command path has been removed yet. The new seam is intentionally strict and incomplete until the next UI stage.
