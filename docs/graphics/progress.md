# Implementation progress

## Current stage

The plan keeps the game's shaders and replaces the machinery that issues draws ([Architecture](architecture.md)). The
host ABI carries draw records into the active Vulkan command list. Tracked OoT UI draws execute through this host path;
the matching NVN program, buffer, texture, sampler, state, and draw records are suppressed while a UI layer is active.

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
- UI state binds are copied from NVN's packed blend, color, channel-mask, multisample and polygon values into a host
  `HostGfxRenderStateDesc`; each draw carries a renderer handle, not the guest state object's address. UI texture and
  sampler ids are encoded as handles into the renderer's existing descriptor pools.
- Host programs: the seam makes one wherever the game sets up a program's shaders, and releases it where the game
  finalizes it. The setup paths are `gfx_shader_initialize` (SetShaders, SetShadersExt, or a program builder),
  `shader_program_create`, and the SMAA, NDSR and NDVE builders. The finalizes are 14 sites. A program object (the
  NVN program inside the nn::gfx shader the UI binds) maps to its host program. The renderer keeps each program's stages
  and translates them on first execution; meanwhile the legacy path prefetches the same code. In the menu run 12,477
  programs were made (the runtime's count of setups), 73 were finalized, and every recorded UI draw carried a host
  program.
- Each pass carries the layer's target size from the draw's view object (3840 x 2160 for every layer seen).
- The direct Vulkan renderer resolves each host program, applies the copied polygon, multisample, blend, blend-color,
  and channel-mask state, replays uniform/storage and pool texture/sampler bindings, then records the indexed draw into
  the active list. This streams draws at their original order; layer-end records are retained for validation and stats.
- Native UI draw calls with no mapped host program are suppressed, never sent to NVN. One such direct helper path is
  currently unmapped and gets logged; it is not rendered yet.
- `kokiri_menu`: with PLUS at 11 s, the 20 s run reached 600 presents and passed the golden comparison. Four shots
  were compared (worst image distance 6 at present 840, zero bad shots); the color check's worst difference was 5 of
  144 cells at present 840. The run has no new error-like warnings. The unmapped direct helper draw is suppressed
  without a fatal exit. Present 720's earlier darkness was a screenshot timing issue, not a renderer mismatch.
- The OoT UI helper calls `nvnCommandBufferBindTexture` with a combined texture/sampler handle. The old path preserved
  that packed value in the shader's texture-handle table. The host path had split it into separate texture and sampler
  binds, while these shaders read the sampler index from the packed handle; the result was sampler ID 0 regardless of
  the actual sampler the game passed. This explains the misleading sampler-0 draw logs and the repeat/clamp mismatch.
  The host path now reconstructs the packed NVN handle and binds it as `BindTexture` did. The present-960 draw log now
  shows `DecoNoise_00` with sampler 273 (repeat in S/T) and the generated glyph atlas with sampler 321 (clamp in S/T);
  `MenuBgA_00` also uses sampler 321. The game queries
  `NVN_DEVICE_INFO_RESERVED_SAMPLER_DESCRIPTORS` and starts its sampler allocation counter at that count; the device
  reports 256. Its first game-created default sampler is registered at ID 256 and uses repeat wrapping from the NVN
  builder defaults before the game overrides min/mag filters. Sampler state belongs to the sampler ID, not to whether
  its texture is a source or render target; different IDs can of course carry different modes. The ID-0 fallback remains
  only for genuinely unregistered handles.
- After reconstructing combined handles, `vk_001080.png` no longer shows the previously reported streaking from the
  controller image's edge; the menu test compares all four kept shots with zero bad shots.
- Game-free checks cover the API forwarding and validation, the pane classes, the game's enum tables and the recorder
  (bindings, snapshots per draw, copies at bind, errors).
- Earlier semantic decoding (quad placement, alpha, glyph counts) was removed: the game's shaders read the constants as
  the game built them. What it found is kept in ui.md.

## Tests

- `cargo test -p ounce-tests host_gfx_api`
- `cargo test -p ounce-tests oot_host_ui_decode`
- `cargo test -p ounce-tests oot_host_programs`
- `cargo test -p ounce-tests strict_known_list`
- `ounce/target/release/ounce-lift scan --game games/oot`
- `python -I tools/re/labels.py --game games/oot check`
- `ounce build oot`
- `ounce test oot` (`kokiri` and `kokiri_outdoor`: PASS)
- `ounce test oot --name kokiri_menu --keep-shots` (PASS with `input.script=11:PLUS,14:R,16:R,18:R`; 600 presents,
  four shots compared, zero bad)

## Next

- Map the remaining direct UI draw helper so it can submit a host draw with its actual program and bindings.
- Trace the Basic Controls background streaks to the source texture or sampling/draw record; clamp-to-edge and the
  first inspected UV set do not explain them.
- Compare additional menu states and inspect the capture-pane path (kind 5).
- Read `f_8155d490` and the counter calls on the mask path (`f_8156a600`, `f_8156a6b0`).
- Find the path the menu's captured panes take: kind 5 never draws in Kokiri or the menu.

## Legacy paths removed

- Renderer/runtime API version checks and bumps.

The recognized UI draw path now uses the host Vulkan renderer, and its NVN draw path is disabled. Remaining work is
the unmapped helper draw and the Basic Controls background streaks; the retimed menu test passes.
