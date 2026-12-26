# Models at the seam

Game code makes the models, moves them, poses them and says which to show; the objects are the game's, and libs' types are
their layouts. The engine side: [gsys: models](../../../libs/docs/gsys-models.md),
[gsys: culling](../../../libs/docs/gsys-culling.md). Marks and names: [overview](README.md#conventions).

## Lifetime

`model_resource_create` 0x804558a0 loads the file; `gsys::CreateModelGroup` makes an actor's group, `gsys::InitModelUnit` a unit;
`gsys::ModelGroup::AddNode` joins them, and `model_instance_setup` finishes the unit after it joined. `f_8051b820` creates and
joins in one call and appends the node inline. `gsys::OnGroupSceneSet` shows a group, `gsys::RemoveSceneGroup`
hides it.

- Creation runs on the loader threads, the actor-creation threads and the main thread, in any stage (C-run). Setters run on
  the BaseProc executors in stages A and C. Final poses exist only after stage C.
- A unit's class is its vtable: 0x84c28cc8 (gsys), 0x84b41960 and 0x84c772e0 (game). The foliage's 0x84b44a90 and
  0x84bab5c0 have an empty +0x298: their own systems place them.
- Callers compare a slot with its default (the table 0x84ca3078) and then run an inlined copy. Replacing the default's
  function does not reach those copies.

## Where a pose crosses the seam

The world matrix comes only through slot +0x298 (`model_world_matrix_set`) or a group's flush, which stores
`[[mu+0xd8]+0x20]` inline. A pose does not come through a slot. Three sources write the bone records `[SK+0x18]`:

1. **The group's animation set** `[g+0x40]`: `group_anim_apply` (called by game logic) and `group_anim_apply_job` (stage C,
   for groups with g+0x241 bit 2), through `anim_skeletal_apply_records` and `anim_blend_apply_records`. A setter that ran
   before is overwritten (I).
2. **The auto-play set** `[mu+0x168]`, from the model's own file; the engine's (libs `gsys::StepModelAnim`). It starts at a
   random frame.
3. **The skeleton calculator**: `model_unit_calculator_calc` calls the game's delegate mu+0x170 for one bone inside the
   world pass (installed by `model_unit_calculator_bind`: the player controller, chemistry objects, the flamethrower).

Bone modifiers and IK then change single bones through the slots +0x50..+0x80.

## Visibility requests from game logic

Game logic decides whether a model draws:

- **The walk lists** `[L+0x3248 + 0x10·k]`: a group draws only in a frame in which game code adds it
  (`model_group_walk_list_add` and nine inlined copies; the main one is in `game::CalcActorModel`). Nothing tests distance or
  view there. An actor that skips its post-physics calc adds nothing. A full list drops the group.
- **View bit 0 of w`[mu+8]`** (the main view), all ones at construction. Its writers:
  - `model_component_visibility_apply`, `model_component_entry_visible_set` (the model component's show and hide);
  - `game::UpdateActorModelState`, from the actor's draw state D+0xe5 (`model_draw_state_visible_set`);
  - `duplicated_model_setup`, which hides the original behind its "%s_Child%d" copies;
  - `game::UpdateSlotShown`, for a placement: its instances' bit, and the bit of its type's model;
  - `f_804295a0`, for placement unit sets (the carriage).
- An instance has its own bit: +0x86 bit 0, with its views at +0x70.

## Open questions

- Who sets g+0x241 bit 2, and whether stage C's setters run before or after the world pass.
- Who drives the bones of Npc_Navi, Enemy_Peahat and Enemy_ReDead beyond the sources above.
- Who writes the holder entry's byte +8, without which `game::CalcActorModel` does not add a group.
