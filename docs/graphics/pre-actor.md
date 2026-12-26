# Placements: what is drawn before its actor exists

Until a placement's actor is created, its slot is drawn by the pre-actor renderer, with one instanced model per actor
type. In libs (`libs/include/game`): the eligibility and both judges (`game_ActorJudge.h`), the collecting, sorting and
instance records (`game_PreActorRenderer.h`), the precomputed culling (`game_PrecomputedCulling.h`). This page has the game
code around them that is not. G is the placement grid object `[0x84eb1930]`, J the judge `[[0x84eb1888]]`.

## When the display set updates

Not every frame. `actor_preactor_traverse_update` 0x8036c5c0 marks a change when a reference point enters another grid cell,
or moves more than G+0xc8 from its snapshot. Changes during the cool-down (G+0xd8, set to 6.0) are ignored; without one the
timer G+0xd0 forces an update after G+0xd4. It then sends 'trav' to `actor_preactor_job` 0x80b1a950, which runs the display
update, but not while a type's model is loading (`actor_preactor_types_pending`). 'uprd' runs `PreActorRenderer`. So with the
player standing still the display bits keep their last values.

The display update:

1. `actor_grid_slots_gather` 0x8036cb20 takes the slots of the listed cells. A type with UsePreActorRenderer must be within
   LoadRadius + UnloadRadiusOffset (scaled by `ScaleActorRadius`) of point 0.
2. `actor_display_judge_any` 0x82c4ee80 (J vfunc +0x90) tests all points; on a pass slot+0x98 bit 7 is cleared.
3. J's `JudgeDisplay` gives slot+0x98 bit 12, on the slot's parent when it has one that counts.

Point 0 is the player's position, written by `f_832c4c40`. In the Hyrule Field runs points 1..6 stayed NaN.

## Which real actors exist

- **The create pass** (`actor_slot_create_update` 0x800b6c20, on 'trav', for each gathered slot): slot+0x98 bit 6 set (all but
  types with NoUseIActorPresenceJudgeIfBanc) needs `JudgePresence`. Then `actor_slot_state` 0x800b72a0 says whether the actor
  is made; a slot with a simultaneous group (slot+0xe0) makes all members.
- **The deletion** (`game::RunActorCalc` 0x800b3ce0, at 0x800b46f8): an actor asks for its own end when `JudgePresence`'s distance
  test fails, with the radius that created it: no hysteresis. Only pre-actor types, and only one that still is where it was
  placed (within 0.1 units and 10 degrees), without a group. Every other type stays until game logic removes it.
- Slot+0x9c bit 6 is live state: while set, the deletion is skipped and the display judge says no.

## Precomputed culling

- **While a list is loading, nothing is hidden:** every placement goes through to the radius test.
- **A real actor is not hidden by its own Hash.** Every tenth frame it looks up the area box that contains it; that box's
  Hash in every active list sets bit 11 of the draw component's word +0x6c (0x800c40d4..0x800c49c4).

## Open

- Who writes points 1..6, and the other paths of `f_832c4c40` that write point 0.
- The writers of G+0xc8 and G+0xcc, and the class whose vfunc `f_83301e50` writes G+0xd4.
- The reader of a FarDeleteGroup's +0x28 (a member's deletion request; I: the group goes as a whole).
