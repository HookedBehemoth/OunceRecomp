# Open run requests

Questions that only a game run can answer, grouped so that one run settles many. When a run answers one, write the result
into the page named under "Updates" and delete the row. Ids are not reused.

Conventions:
- C: read in the code or data. I: inferred. U: unknown.
- Addresses are guest addresses. "trace" means a `debug.trace` site in `games/oot/patches/diag_trace.c`; "watch"
  means `debug.watch`; "lr chain" means the guest return-address chain.
- Unless a row says otherwise, log six frames.
- HF means Hyrule Field as a child, at the place of `verify_hf_batch15` (present 1500).

## Runs

| Run | Scene and moment | Requests |
|---|---|---|
| A | HF, steady frame at present 1500 | A15 to A24 |
| B | Boot to HF: the scene load | B2, B3 |
| C | HF, Link swings his sword at grass | C3 |
| D | A stage change: HF into a building, and HF to Kokiri | D1 to D3 |
| G | HF across a dawn and a rain change; a torch-carrying actor at night | G1 to G3 |

## Run A: HF steady frame

| Id | Log, break or watch | Settles | Updates |
|---|---|---|---|
| A15 | trace 0x835b6280, 0x835b6300 and 0x835b63a0 (the pose setters). Watch g+0x241 of one animated group. Watch `[mu+0x168]` of one animated model | Who animates through the setters; who requests the stage C apply; who binds the material animation object | seam/models.md "Where a pose crosses the seam"; "Open questions" |
| A16 | For Npc_Navi and Enemy_ReDead: `[SK+0x50]` and h`[SK+0x4a]`. Watch the differing bones' records after `f_802c8520` / `f_814f9460`; a hit in `model_unit_calculator_calc` or `f_80ba2270` settles it, otherwise log the PC | The third record writer for 5 of 22 bones | seam/models.md "Where a pose crosses the seam" |
| A17 | For Peahat's mu: the list sizes at `[mu+0x168]`+0x10 / +0x18; break 0x814f50f4 with x8 inside its record set; b mu+0x2fd, mu+0x2d0..+0x2d8, `[mu+0x170]` / `[mu+0x178]`. | Peahat's auto-play set and calculator delegate | seam/models.md "Where a pose crosses the seam" |
| A19 | trace 0x80071714, 0x83670354 and 0x80861464: b`[D+0x38]`, `[D+0x39]`, `[D+0x63]`, `[D+0x64]`, w`[D+0x5c]`, `[D+0x18]`, the model name of `[X+8]`. Dump VR's 0x480 bytes once per distinct (b`[D+0x39]`, b`[D+0x64]`) | Which drawer runs in the cascade passes, and the record the instances are tested against | shadows.md (the walk-all drawers) |
| A20 | For each entry of `[M+0xab0]`: L+0x7e8, +0x5e8, +0x5f8, +0x7dc, +0x844..+0x860, +0x248..+0x287, +0x620..+0x64f; M+0xc08, +0xc34, +0xc0d; per turf drawer, drawer+0xc and the UboCtx copy 1 in step 55. Repeat in Kokiri (run D) | The foliage light, b5 against b3, and the bit-2 gate | shadows.md (the foliage light) |
| A22 | For the four RE-1 materials: b`[M'+0x159]` and the context's F at `draw_state_polygon` / `render_job_record` for their lists. At each `system_texture_table_write` 0x80667d20 call: w1, the caller, the slot 24 and slot 29 objects | RE-1: who sets the job flags; RE-4: which snapshot a draw reads | state-audit.md RE-1, RE-4 |
| A23 | Write-watch item 0 of `[scene+0x990]` at +0xe0..+0x15f, +0x328..+0x34c and +0x5f0..+0x5f8 for two frames (PC, LR). Read W+0x9e0..+0xa57 and +0xb7c then. In FS `6d777b494c130e88`, log which texel forms the table index | The light item's writers and the indexing texture | blocks-environment.md |
| A24 | Texdump the probe's source entry (unit list +0x228, entry +0x3b) and #469 in the same frame; log W, +0x39 and w`[unit+0x238]`. Break 0x805879d0 (the caller of slot 0x84b44d38: LR and thread); watch C+0x348, C+0x3c8 and F+0x140 | The probe cube's source; the foliage seam's caller, player point, buffer swap and F+0x140 writer | ambient-probe.md "Recipe: the probe cube's schedule and blend"; seam/foliage-and-terrain.md "Foliage inputs" |

## Run B: boot to HF

| Id | Log, break or watch | Settles | Updates |
|---|---|---|---|
| B2 | Hook 0x80c7b624: S, the set name and d per call. Also the string `wm_env_scene_apply` gets from virtual +0x178 (x0 after 0x803ed9b8) and the WorldParam name at wm+0x598. Continue into a building (run D) | The env-set switches; expect `Master_Field` at boot | seam/environment-and-lights.md "The env set: loading and switching" |
| B3 | Break 0x812ac220: the caller's LR, the ids and the group | Who creates esets at a scene load | seam/effects.md "Who creates esets" |

## Run C: a sword swing at grass in HF

| Id | Log, break or watch | Settles | Updates |
|---|---|---|---|
| C3 | Break 0x812ac220 during the swing (the caller's LR, the ids, the group). Trace the callers of 0x8012f6e0 and watch E+0x18 of a one-time eset until it ends | Whether actor effects go through the ELink path; the fade and kill path | seam/effects.md "Kill and fade" |

## Run D: a stage change

| Id | Log, break or watch | Settles | Updates |
|---|---|---|---|
| D1 | B2's hook, continued into a building and back | The env-set switch on entering a building | seam/environment-and-lights.md "The env set: loading and switching" |
| D2 | Break 0x80c61e40: the three names and F+0x30 | The foliage's stage switch | seam/foliage-and-terrain.md "The placement files" |
| D3 | A20 in Kokiri Forest | Whether the turf cascade bit is per scene | shadows.md (the foliage light) |

## Run G: time of day and lights

| Id | Log, break or watch | Settles | Updates |
|---|---|---|---|
| G1 | Hook 0x803da7d0. Per frame: t (W+0x864), w (P+0x28c), the names of `[P+0x10]`, `[P+0x18]`, `[P+0x20]`, and values 0, 0x3b and 0x4c through the getters. HF across a dawn and across a rain change | The weather field and the palette names; `mirror_draw_33` covered the steady frame only | seam/environment-and-lights.md "Time of day, weather and the palette blend" |
| G2 | Break 0x82dfa31c: the caller, O and its vtable. Break on writes to O+0x2f0 bit 0 from any other site. Watch O's first 0x360 bytes across two frames of a moving torch-carrying actor | A light rig's on bit writers, position and bone-follow hook | seam/environment-and-lights.md "Lights from game logic" |
| G3 | In Kokiri and the Deku Tree, write-watch `[scene+0x1530]`:8 and env 0x500, 0x508 and 0x710 (procedural struct S+0x210 + env), for two frames; log each writer's PC and LR. Break 0x80495f24: x23 and which WaterFogParam entry it is. Break 0x803dfb78: s8 (the CharaLightAutoExposureCurve factor) and the updater's +0x38 | The writers of env 0x450, 0x480's weight, 0x500, 0x508 and 0x710, why the `Fishing` water fog entry feeds 0x350, and the chara light curve factor | blocks-environment.md "Recipe: env 0x2d0..0x7a8, field by field" |

## Start states

A headless run starts from an empty save. In the hot stages (FireTemple, both DeathMountainCraters) Link takes heat damage.
Two switches in `games/oot/patches/determinism.c` stop it; that file holds the code. Both are off by default, because they
change game state.

- **Adult: `debug.start_tunic=1`** hands the equip path the Goron tunic. The saved value stays `""`. Checked: red tunic at p2100.
- **Child: `debug.start_noheat=1`** stops the scorching condition. There is no child tunic, and `player_equip_load_slot` skips
  slots 8 to 10 when bit 11 of `[owner+0x13a0]` is set (C; "child" is I). Checked: 0 of 9 "can start", against 5 of 9 without.

Where the damage comes from (C unless marked):

1. `ScorchingRoom.game__scene__DungeonRoomEnvParam` sets `IsEnvScorching` (+0x4b, parser `f_83285260`; reader U). Rooms: `Field` in both
   craters; FireTemple 1, 2, 6, 8, 13, 16, 22, 33.
2. `Component/ConditionParam/Player` sets `IsEnableScorchingEnvironment`, `ScorchingEnvStartDelayFrame` 240, `ScorchingEnvDamageInterval` 60; the
   damage is 1. So 1 life every 60 frames after 240 (the timing is I).
3. `actor_condition_can_start` 0x80623ba0 starts it as type 5 (`actor_condition_param_scorching_enabled` 0x8084de70 reads +0x15b). It returns 0
   when bit 1 of `[cond+0x4a8]+8` is set (0x80623c9c).
4. Armour sets that bit: `actor_armor_effect_mask_init` 0x82de4c50 ORs its `ArmorEffect` list into +0x660 (that `[cond+0x4a8]` is +0x658 is I).
   `Armor_Goron` has effects 1 and 3, `Armor_Zora` 2 and 3, `Armor_Normal` none. Bit 2 is for type 0xc (I: underwater), bit 0 for type 0.
5. The armour's name is GameData `PlayerStatus.EquipArmor` (full hash 0x008d7f0c). `player_equip_load_slot` 0x82e16c80 reads it at 0x82e17390; an
   empty string unequips. The game writes it with `player_status_equip_by_name` 0x80a9acd0, through a queue at mgr+0x638
   (when it is applied is U).
