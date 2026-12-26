# gsys: models

A *model unit* is one drawn model: shapes, materials, a skeleton. A *model group* holds the units of one actor that move
together. How game logic uses them is in [models at the seam](../../docs/graphics/seam/models.md).

1. The game loads the file and picks the programs ([program selection](../../docs/graphics/program-selection.md)).
2. `InitModelUnit` makes the unit in one piece of memory.
3. `SetupModelInstance`: options, flags, cascade masks, LOD distance.
4. Game logic puts the group in a scene and sets its matrices.
5. Each frame: `PreUpdateModelUnit`, `RunGroupCalcJob`, `UpdateModelComponent`, `UpdateModelWind`, `UpdateModelBlocks`.

**The LOD choice** (`SceneLodSettings::CalcLod`).

- The LOD distance of a model depends on its size (ActorInfo `ModelAabbMax` − `ModelAabbMin`, `DisplayRadius`) and its
  LOD count only, not on the camera.
- `disable_deviation` in the model file makes it use the distance rule. Other models use the screen-size rule when the file
  gives `lod_max_deviation`.
- A tree's far crown is a billboard whose LOD 0 mesh is an empty stub, and its leaf and trunk LOD 2 meshes are stubs. So a
  tree drawn at the wrong LOD has no crown.

**The world offset** (shape block +0x40). Far models lose precision, so the engine splits a position into a 10-unit cell
and a rest (`model_world_matrix_set`, the game's).

- It happens for a unit whose flag bit 7 is set, i.e. no material has `ModelInfoRecord::OccluderAllowed`. An instance does
  not split: with bit 7 the whole translation is the offset, without it the offset is 0.
- The row that decides (`RSDB/GameActorInfo`, IsBakeCaster) is found by the *actor's* name, not the model's.

**The seed** (shape block +0x34) is murmur3 of the placement's banc Hash, written as decimal text.

**Wind.** No ChemicalParam file sets GlobalWindAffectRatio, so the ratio is 1.0.

**Recorded lists.** A shape's vertex input and each LOD's draw are recorded at load (`ShapeResource::BuildVertexLists`,
`BuildDrawLists`), an item's binds into a cache per copy of its blocks (`SetupShapeItem::RecordBindingCaches`). A later
program slot shares an earlier one's vertex list when both bind the object block and the mesh indices at the same
locations. The console measured each list first, to give it memory; the game's code records no list for a size of 0. So
`CalcDrawListSize` and `CalcBindingCacheSize` return a count, and the bytes the game allocates for it are unused.

**Fused products.** `SetModelWorldMatrixFull` fuses in the game's order: do not tidy it.

**Skeletal auto-play.** A unit's own animation starts at a random frame when its file flag says so. No game code touches
it after that.

**Meshlets.** 896 shapes in 779 model files hold their geometry as meshlets, drawn by the programs of
`model_meshlet_taskmesh_override` ([task and mesh shaders](../../docs/direct/task-mesh.md)).
