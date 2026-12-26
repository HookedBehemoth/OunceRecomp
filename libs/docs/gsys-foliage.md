# gsys: foliage

Grass, flowers, leaves, stones and moss. Compute programs read files of positions, choose what is visible, and write lists
that mesh shaders draw; the CPU fills blocks and starts the dispatches. The game module that owns it is in
[foliage and terrain at the seam](../../docs/graphics/seam/foliage-and-terrain.md).

- **Placement files:** one per stage, loaded once: `Foliage/Placement/<folder>/<banc>.<LowTree or Ornament>.flnt`.
  `tools/dump/flnt.py` reads them. The impostors' info files are `Foliage/ImpostorInfo/<OrnamentShootLeaf,
  LowTreeShootLeaf or LowTreeShootBranch>.flnt`.
- **The parameter lists** are the foliage pack's files of a folder and an ending. A parameter's id is its place among the
  files whose resource is of the list's class, found by the murmur3 hash of the name's stem.
- **Ids** are limited to 0x11f. Shoot leaves: 0..202 undergrowth, 203..263 default 4 leaf, 264..276 default 8 leaf.
- **The six grid types** are enabled by the stage's `ResFoliageScene` (`IsEnableUndergrowth4` and `8`, `Moss`, `Turf`,
  `Stone`, `Forest`), not by its `GameBancParam`. The two undergrowths differ only in header, draw list and temp list.
- **Uninitialized words:** the node tree block has words the game never writes (the impostor info records' fourth words).
  They hold what the pool's memory held before, so two runs of the same build differ there.
- **Moss** triangles of equal depth from different cells differ from run to run in the game too: the cell order follows
  atomics.
- **A gather query** is queued (state 1), bound by the next dispatch, and read back on a later frame (state 2). The
  only submitter is `f_8324a1b0`, a virtual function of an unknown game object.
- **Shadows:** Hyrule Field's forest foliage never casts (`gsys::FoliageDrawer::DrawForest` returns in passes 1 and 8). The Blade drawer
  casts into cascades 0 and 1 only; its list is empty in Hyrule Field.
- **The occlusion data** is the CPU's 32 × 18 depth grid, copied into the view's block when the CPU occluder is on;
  otherwise the block says 1 × 1 and the far distance.
- What comes in from the game: wind, contacts and the player. What goes out: the grass cut. Tests: `hyrule_field`,
  `hyrule_field_grass_cut`, `hyrule_field_reenter`.
