# Implementation progress

## Current stage

Stage 2 is in progress: the host ABI and runtime seam are complete, and OoT pane leaves are decoded into semantic UI items observed around `ui_layer_draw`. The legacy renderer still executes; wholesale UI ownership is not yet claimed.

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
- Pure pane decode coverage checks visibility, geometry, type and text identity.
- The renderer aggregates batch/item counts every 1,000 submissions.

## Tests

- `cargo test -p ounce-tests host_gfx_api`
- `cargo test -p ounce-tests strict_known_list`
- `ounce/target/release/ounce-lift scan --game games/oot`
- `python -I tools/re/labels.py --game games/oot check`
- `ounce build oot`
- `ounce test oot` (`kokiri` and `kokiri_outdoor`: PASS)

## Next

- Diagnose the 0/1-item batch distribution across the worker-threaded UI path.
- Resolve target size/identity for each layer.
- Replace pane renderer leaf dispatch once all item classes are decoded.
- Implement host UI item rendering and glyph atlas uploads.
- Add host buffer/texture allocation behind the ABI.

## Legacy paths removed

- Renderer/runtime API version checks and bumps.

No OoT NVN command path has been removed yet. The new seam is intentionally strict and incomplete until the next UI stage.
