# Wiring libs into the game

libs holds 1,178 functions that hr never reaches (count of 2 December, before the two bake systems below were wired: a
side build with inlining off, which lists what the linker drops). This page sorts them into systems and gives the order to
wire them in. A function reached only through a pointer table counts as reached.

Three rules:

- hr **pulls** root inputs: values the game's own logic made, or files.
- libs **computes** everything after that.
- A result the engine made is only a **check** value.

Size: S is under a day, M a few days, L a week or more.

## Order

| # | System | Functions | Size | State |
|---|---|---|---|---|
| 1 | Bake files (streaming) | 38 with 2 | S | wired |
| 2 | Bake words of each model | | S | wired |
| 3 | Hidden boxes (precomputed culling) | 42 | M | next |
| 4 | Which actors are shown | 52 | M | after 3 |
| 5 | Pre-actor list and instances | 34 | L | after 4 |
| 6 | Environment update | 116 | L | can run beside 3 to 5 |
| 7 | Light probes | 16 | M | after 1 |
| 8 | Sun and screen-space shadow set-up | 28 | M | after 6 |
| 9 | Water and sky blocks | 10 | S | after 6 |
| 10 | Foliage lists, blocks and cut results | 37 | M | after 6 |
| 11 | Terrain streaming | 158 | L | any time |
| 12 | Views and frame (C13, C14) | 110 | L | views agent |
| 13 | Models and their animations (C9) | 95 | L | models agent |
| 14 | Textures by name | 49 | M | after 13 |
| 15 | Effects simulation | 218 | L | any time |
| 16 | Light clusters and cube probes | 12 | M | after 6 and 12 |
| 17 | Bloom and depth of field values | 55 | S | after 6 |
| 18 | Local shadows | 34 | M | last: no sample scene has such a light |
| - | Small helpers, Vulkan shims, unused base code | 75 | - | come along with their users, or are not needed |

Skipped inside these: code that only records draws (hr keeps its own drawing), and libs' Vulkan back end.

## What each system needs

| System | hr does today | Root inputs, and where from | libs computes | Engine work that can stop, and where |
|---|---|---|---|---|
| 1 Bake files | libs picks, hr loads | Player position (patch, existing); GameBancParam and SceneLayerConfig (files) | Windows, wanted files, slots | `bake_scene_stream_update` 0x8083fba0, once nothing in the engine draws |
| 2 Bake words | libs binds; the game's words are a check | Each model's bake key and the bake options (patches at 0x83b0e200, 0x80ab5b74, 0x80429bd4) | File, record place, words | `bake_unit_words_update` 0x82e7b430 and `f_83b0ea10` |
| 3 Hidden boxes | libs (`hr/hidden_boxes_port.*`): the zoo hides with it; in the game a check only | Camera eye, player, judge points, event and flag state (patch); .bbox and .bcul files | Active boxes, hidden placements | `cull_precomputed` 0x82bde830 |
| 4 Shown actors | As 3 | Judge points, world mode, save flags, placement state (patch); ActorInfo rows, banc (files) | Display, presence and load judgement | `actor_display_judge` 0x8036e940, for pre-actors only: real actors are game logic |
| 5 Pre-actor list | Takes the engine's instance records | Output of 4; placements (files); model units (13) | Groups, records, fades, seeds, bakes | `f_83b0a9e0` (list fill), `f_83b0ea10` |
| 6 Environment | Takes palette words, c6 words and light words | See below | Palette blend, light direction, EV, fog, weather words, then the blocks | `scene_env_wm_apply` 0x803da7d0; the clock parts stay, see below |
| 7 Light probes | Own loader; slots and points from the game | Positions (patch, existing); probe files | Cells, levels, streaming | Cell requests (`probe_stream_request_push`) |
| 8 Sun shadow set-up | Partly from engine blocks 0x20400, 0x20100 | Light direction (6); ModelSceneShadowParam and GameBancParam (files) | Entries, masks, bias, projection shadow items | `SunShadowModule::Init`, `UpdateFrame` |
| 9 Water, sky | Block 0x21e00; own sky code | Water items (game actors, patch); 6 | Surface, slots, sky block | Their view steps |
| 10 Foliage | Some blocks captured or from 0x20e00 | Contacts, wind (patch); placement and parameter files; GPU results (hr's own) | Parameter blocks, lists, cut read-back | `vegetation_ctx_update` 0x80587c80, after the grass cut is handed back |
| 11 Terrain | Own tile loading; heights from block 0x21d00 | Scene names and centres (patch, existing); .tscb and tile files | Residency, node tree, LOD ranges, height queries | Streaming jobs; game code still asks for heights, so hr must answer first |
| 14 Textures by name | Own store | Names from materials and animations | Requests, retries, rollback | None: game code also asks for textures |
| 15 Effects | Takes particle data | Emitter sets started by the ELink and their transforms (patch); effect files | Emission, particles, curves | Vfx3 calc, when all its draws are hr's |
| 16 Clusters, cubes | Takes lights; own cube pass | Light list (6), view (12) | Cluster cells, cube updates | Their jobs |
| 17 Post values | Defaults | Env and screen filter values (patch or 6) | Gates and blocks | With the passes |
| 18 Local shadows | Nothing | Light component settings (patch) | Entries, views, blocks | Their jobs |

## The environment update (C1, C2)

| Part | Function | State in libs |
|---|---|---|
| Apply to the scene | `scene_env_wm_apply` 0x803da7d0 | Ported (`WorldEnv`), no caller in hr |
| Update | `scene_env_wm_update` 0x803ce120, with 0x834378d0 | Not ported: about 6,500 instructions |
| Palette choice and blend | `wm_palette_select_update` 0x803d2930 | hr has its own version (`hr/palette.cpp`) |

- **Root inputs:** time of day, weather, the palette request and its blend time, event overrides, env set name, player and
  wind. All but the time and wind must be handed over by a patch at the entry of 0x803ce120. Palettes come from files.
- **First step (S):** run `WorldEnv`'s apply in hr on a copy of the world manager taken at its entry, compare every word
  with what the engine writes, then use hr's.
- **Second step (L):** port 0x803ce120 and 0x834378d0, and take only the root inputs.
- **Stop in the engine:** the apply can stop early. The update can stop only in part: game logic reads its results
  (time, weather, light), so hr must write those back or the engine must go on running it.

## Open

- **Hyrule Field, 445 models without baked light.** In `land_hf` (frame 1100) hr binds 548 of 993 models; the game has
  words for the other 445. Most are probably old words of a reused instance (not proven). 22 of them,
  `Land_HrlField_MiddleMountain_A_03_UnBake`, have baked-light samplers, so they may be a real loss. The picture does not
  show it: 280 pixels differ by more than 8 levels from the run before. `HR_BAKE_GAME_WORDS` draws with the game's words.

## What could go wrong

| System | Risk |
|---|---|
| 1, 2 | A file missing in hr leaves models without baked light. `HR_BAKE_GAME_WORDS=1` uses the game's words instead |
| 3, 4 | A wrong flag hides or shows many objects at once. Compare the whole shown set for some seconds before using it |
| 5 | Instances made by hr have no engine record: everything that is keyed by the record (seed, words, opacity) must move in the same step |
| 6 | A wrong value changes the whole picture. Compare word by word first |
| 10, 11 | Game logic waits for answers (grass cut, heights). A missing answer breaks play, not only the picture |
| 15 | Random state must be the engine's, or particles differ at once |
| All | Each system that takes the engine's finished result today must keep it as the check until runs agree |
