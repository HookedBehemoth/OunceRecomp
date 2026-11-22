# Implementation progress

## Current stage

The plan keeps the game's shaders and replaces the machinery that issues draws ([Architecture](architecture.md)). The
host ABI carries passes of draw records. Each OoT UI layer is recorded as one pass at the game's binding helpers, with
the game still issuing its NVN calls. Executing records needs host programs, states, samplers and textures (migration
stages 2 and 3).

## Completed

- Migration architecture and subsystem ownership mapped; the plan keeps the game's shaders.
- `graphics_host_api.h` defines host handles, buffers, textures, uploads, and passes of draw records (program, render
  states, uniform/storage blocks and textures per stage and slot, indexed draws) carried by value.
- Runtime forwarding validates the complete API and every record's ranges, with no NVN/list fallback.
- Renderer export installs the host table at load time; runtime/renderer version negotiation was removed.
- The UI pane renderer classes are mapped (docs/graphics/ui.md, "Pane renderers"); an unknown class is logged.
- The UI draws' binding helpers are mapped to their NVN calls, and the UI recorder hooks them: program, polygon and
  blend states, uniform and storage blocks, textures with sampler ids, and indexed draws, recorded only while a UI layer
  draws on the thread. Blocks and indices are copied at their bind.
- Each pass carries the layer's target size from the draw's view object (3840 x 2160 for every layer seen).
- `kokiri_menu`: every UI draw recorded, about 115,000 in 5,000 non-empty passes over 40 s, 27 distinct game programs,
  no incomplete pass. The renderer checks and counts passes and reports draws waiting for host programs.
- Game-free checks cover the API forwarding and validation, the pane classes, the game's enum tables and the recorder
  (bindings, snapshots per draw, copies at bind, errors).
- Earlier semantic decoding (quad placement, alpha, glyph counts) was removed: the game's shaders read the constants as
  the game built them. What it found is kept in ui.md.

## Tests

- `cargo test -p ounce-tests host_gfx_api`
- `cargo test -p ounce-tests oot_host_ui_decode`
- `cargo test -p ounce-tests strict_known_list`
- `ounce/target/release/ounce-lift scan --game games/oot`
- `python -I tools/re/labels.py --game games/oot check`
- `ounce build oot`
- `ounce test oot` (`kokiri` and `kokiri_outdoor`: PASS)
- `ounce test oot --name kokiri_menu` (PASS; 2 golden runs recorded with the game still drawing the UI)

## Next

- Host programs from the game's shader code (the renderer's existing translator), keyed by the game program the UI
  binds; 27 programs cover the menu.
- Host render states from the game's polygon/multisample and blend/channel mask/colour state objects.
- Host samplers and textures for the sampler and texture ids the UI binds, and the glyph atlas.
- Read `f_8155d490` and the counter calls on the mask path (`f_8156a600`, `f_8156a6b0`).
- Resolve each layer's target identity (which render target it draws into).
- Execute UI passes from their records, then stop the NVN calls at the UI helpers.
- Find the path the menu's captured panes take: kind 5 never draws in Kokiri or the menu.

## Legacy paths removed

- Renderer/runtime API version checks and bumps.

No OoT NVN command path has been removed yet. The new seam is intentionally strict and incomplete until the next UI stage.
