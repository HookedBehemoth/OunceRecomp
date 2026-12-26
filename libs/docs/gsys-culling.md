# gsys: culling

Decides what each view draws: per model, then per shape or per instance, then per submesh. What game logic asks for is in
[models at the seam](../../docs/graphics/seam/models.md#visibility-requests-from-game-logic).

## What is tested

- Before any test the group must be in the scene and in one of the walk lists, and the unit's view bit must be set. Game
  logic sets all three. Of a unit's view bits, game code writes only bit 0, the main view.
- No test drops a model by its distance or DisplayRadius; distance picks only a LOD. Which placements exist at all is
  decided earlier ([placements](../../docs/graphics/pre-actor.md)).
- An instanced model's shape records are in *model* space: its own matrices do not place it. The cascade sphere test
  then tests a sphere near the origin. Its result only adds low bits to the record and must not be used to drop a shape;
  the instances are culled per instance. Terrain is like that too, so it gets no cascade bit.
- The cascades use the same LOD as the main view. When the LOD is at or past the table's limit, the cascade bits are
  dropped. A cascade whose skip limit is 1 or more is skipped.
- Submesh boxes are tested conservatively. Skinned shapes have no boxes.

## The occluder

- The depth grid is one or two frames old. When neither frame's is valid, nothing is hidden: the grid is state that a
  capture must carry.
- A grid cell holds |depth|; a negative sign is a flag. A cell not covered completely, or far away, never hides anything.
- The occluder's settings and the scene flag that turns occluders on have no known writer.

## Traps of the port

- **Virtual calls on the game's objects go through the game's vtable** (`GUEST_VIRTUAL`), never through a C++ virtual of
  libs' class: that indexes the game's table at a host slot and calls something else.
- **The fused products matter.** Plain products and sums differ from the game's by an ulp or two and move a box, a sphere or
  an instance. The order of each `fma` in `gsys_ShapeCull.cpp`, `gsys_DrawList.cpp`, `gsys_ModelViews.cpp` and
  `gsys_SunShadowCull.cpp` is the game's: do not tidy it. Two paths of one test may fuse differently.
- **The workers cull models at once.** The appends to a view's queues, the cube faces' record counter and the query
  blocks' push list take their places by relaxed atomic adds. A plain add loses records: a model missing for a present
  now and then. The counts go on past the capacity.
- The game keeps several copies of the cull's templates (tables 0x84c2f838 and 0x84c30038, 0x812342c0, 0x83647b20,
  0x8366d820..0x836a83b0): a replacement of one entry does not take the others.
- The scenes of the tests make cylinder occlusion queries only, never box or sphere ones.
