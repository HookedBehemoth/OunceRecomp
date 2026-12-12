# gsys: models

A *model unit* is one drawn model: shapes, materials, a skeleton. A *model group* holds the units of one actor that move
together. How game logic uses them is in [models at the seam](../../docs/graphics/seam/models.md). Which models are
drawn is [culling](gsys-culling.md).

Marks are explained in the [index](README.md#marks-and-addresses).

## Types and entry points

- [gsys_ModelUnit.h](../include/gsys/gsys_ModelUnit.h): `ModelUnit`, its materials, its shape items, the LOD choice.
- [gsys_ModelOptions.h](../include/gsys/gsys_ModelOptions.h): `SetupModelInstance`, the long set-up step after a unit is
  made. It reads material options, the model file's user data and the actor's table row.
- [gsys_ModelActorInfo.h](../include/gsys/gsys_ModelActorInfo.h): the actor's row (size, display radius, switches).
- [gsys_ModelGroup.h](../include/gsys/gsys_ModelGroup.h): `ModelGroup` and its nodes.
- [gsys_ModelInit.h](../include/gsys/gsys_ModelInit.h), [gsys_ModelAnims.h](../include/gsys/gsys_ModelAnims.h): making a unit.
- [gsys_ModelItems.h](../include/gsys/gsys_ModelItems.h): making shape items and instance sets.
- [gsys_ModelInstance.h](../include/gsys/gsys_ModelInstance.h): one instance: its matrix, its blocks, the LOD seed.
- [gsys_InstanceDraw.h](../include/gsys/gsys_InstanceDraw.h): drawing instances.
- [gsys_ModelComponent.h](../include/gsys/gsys_ModelComponent.h): per-actor values: scale, light time, wind.
- [gsys_ModelBlocks.h](../include/gsys/gsys_ModelBlocks.h), [g3d](g3d.md): the uniform blocks.
- [gsys_CameraAlpha.h](../include/gsys/gsys_CameraAlpha.h): which models stand between camera and player.
- [gsys_BakeMaterials.h](../include/gsys/gsys_BakeMaterials.h): does a baked light file fit a model.
- [gsys_ResourceLoad.h](../include/gsys/gsys_ResourceLoad.h): whether a model file is loaded.

## The life of a model

1. The engine loads the file (`model_resource_setup` 0x804558a0) and picks a program for each shape and pass. [Program
   selection](../../docs/graphics/program-selection.md) describes that; it is not in libs.
2. `InitModelUnit` makes the unit in one piece of memory: the model object (`nn::g3d::ModelObj`), the materials' textures,
   the shapes' blocks and items (`FinishModelUnitItems`), the material set (`BuildModelMaterialSet`), the animations
   (`BindModelAutoAnims`). Its GPU memory is not in libs: `ModelInitEnv::MakeBlocks`.
3. `SetupModelInstance`: options, flags, cascade masks, LOD distance (`WriteModelLodTables`).
4. Game logic puts the group in a scene and sets its matrices.
5. Each frame: `PreUpdateModelUnit`, `RunGroupCalcJob`, `UpdateModelComponent`, `UpdateModelWind`, `UpdateModelBlocks`.

## Facts the code does not show

**The LOD choice** (`SceneLodSettings::CalcLod`). The old renderer used it: `STOPGAP(lod-table)`.

- The LOD distance of a model depends on its size (ActorInfo `ModelAabbMax` − `ModelAabbMin`, `DisplayRadius`) and its
  LOD count only. Not on the camera. C, checked on three Hyrule Field models.
- `disable_deviation` in the model file makes it use the distance rule. Other models use the screen-size rule when the
  file gives `lod_max_deviation`. The user data names are in `SetupModelUserData`.
- `ModelLodParam` has one file, `Default.game__gfx__ModelLodParam.bgyml`. It sets FovyScaleForNoraml 0 and ForTimeline
  100; the class has 450 and 300. The name is spelled that way in the game.
- In three samples the scene's offset words are 0 and its console scale is 1. The distance rule then uses only the view
  depth and the model's own values.
- The spruce `Land_HrlField_Tree_A_01`: LOD distance 31.43, LOD 2 beyond 52.7 m. Its far crown is a billboard whose LOD
  0 mesh is an empty stub; its leaf and trunk LOD 2 meshes are stubs. So a tree drawn at LOD 0 from far away has no
  crown.
- Open: the start LOD, the quality bits (`SceneLodSettings` flags) and the writers of Q+0x38, +0x3c, +0x84.

**The world offset** (shape block +0x40). Far models lose precision, so the engine splits a position into a 10-unit cell
and a rest. `model_world_matrix_set` 0x802ce300 (engine code) does it: offset = 10 · trunc(T / 10), per axis.
- It happens for a unit whose flag bit 7 (mu+0x2fc) is set, i.e. no material has `ModelInfoRecord::OccluderAllowed`
  (`SetupOccluderMaterial`). Else the offset is 0.
- An instance does not split: with bit 7 the whole translation is the offset, without it the offset is 0
  (`SetModelWorldMatrixFull`).
- The actor row is found by the *actor's* name, not the model's. The rows are `RSDB/GameActorInfo` (C by the keys).
  IsBakeCaster is set on 5069 of 8363 rows.
- Checked against captures: the Kokiri lamp plant (−30, 120, −60), the tree billboard (−20, 110, −40), the Deku web (0,
  90, 0).
- A stand-in of the old renderer: `STOPGAP(world-offset-full)`.

**The seed** (shape block +0x34) is murmur3 of the placement's banc Hash, written as decimal text.

**The model scale** (+0x90..+0x9c) is the group's scale, as `model_world_matrix_set` gets it (I: the placement's Scale).

**Wind.** No ChemicalParam file sets GlobalWindAffectRatio (856 actor packs name one), so the ratio is 1.0. Open: the
class of the wind list's elements, and what [A+0x460] and [A+0x1b0] are.

**Texture matrices.** The sine table is 256 entries of the game's data, and not exact: 228 can be computed, the others
must be copied.

**The shapes' vertex lists.** A shape resource's program slot +0x18 is an `agl::lyr::LayerList`: the slot's vertex
input recorded ahead (`shape_vertex_list_record`), by `ShapeResource::BuildVertexLists` into the resource's memory at
+0x648 (a `GPUMemAddress`, its size +0x668), only for a slot that owns its list (slot +0x2e is its own index). An item
takes `ItemBindingFlag::VertexListEnded` from the list's `Flag_Ended` and binds the list's command handle (+0x50)
when it has commands. `ShapeResource::BuildDrawLists` (`shape_list_build_draw`) records each LOD's whole draw
(`draw_shape_lod`, one instance) into the LOD's record at +0x638 first and gives the vertex lists the rest of its
memory. A record is 0x270 bytes: an `agl::lyr::OwnControlList` (a command list with its own 0x200 bytes of control
memory, named "untitled", vtable 0x84c1ae60; `shape_resource_init_from_fshp` makes them) and the LOD's triangles at
+0x268. `ShapeResource::CalcDrawListSize` (`shape_list_build_scratch`) measures the same draws on such a list on the
stack, recorded into the render manager's immediate memory (its list +0x500's, under its lock +0x4e0), and adds the
vertex lists' size. `ShapeResource::SetupVertexLists` (`shape_list_vertex_scratch_driver`) picks each slot's vertex
list owner: a later slot shares an earlier one's list when both programs bind the object block and the mesh indices at
the same locations (slot 10 and a resource with `ListFlag_NoLodLists` share none, and slot 10 records none). Each owner
without a list gets an `OwnControlList` on the set-up's heap, named after the shape. The lists are measured the same
way: the first call sets +0x668, a later one records them when they still fit, else clears their `Flag_HasCommands` and
`Flag_Ended` so no item calls them. +0x678 counts the owners.

**The binding caches.** An item's entry (one per program slot that owns it, `ShapeBindingEntry`) keeps a cache per copy
of the blocks: what the slot binds of the item, recorded ahead (`SetupShapeItem::RecordBindingCaches`,
`shape_list_build_instance`, from `cull_cpu_shapes` and `f_835b8550`). `BindMaterial` calls a valid cache instead of
binding (`ContextBits::EntryCaches`). A cache's list is an `OwnControlList` on the stack, named after the item (its
virtual function +0x18), recorded into the entry block's GPU memory (the `GPUMemBlockBase` right before the entries: its
pool offset + the slot's `cacheListOffset` (+0x34) + copy x `cacheListSize` (+0x30); a slot of size 0 records none)
with the control memory behind the entries (each entry's copies of `cacheDataSize` one after another, the cursor
moving on by `cacheCount` x `cacheDataSize` per slot recorded). It holds the slot's vertex list's call and
`BindItemResources` of view 0 (the uncached path's binds without the vertex input's fallback or the system textures).
The cache takes the handle and `Flag_HasCommands` | `Flag_Valid` when the list has commands, else it is zeroed.
A slot's `cacheListSize` and the shape's `cacheDataSize` come from `ShapeResource::CalcBindingCacheSize`
(`shape_list_build_material`, from `shape_material_list_driver`): the same binds measured once with stand-ins in the
render manager's immediate memory, as `CalcDrawListSize` measures. The scene layout's `unk168` list is called in
place of the vertex list, the primitive White2D is bound at every texture location, the render manager's slot block at
every uniform location and its default block at the storage locations, so a cache's size depends on the program's
locations only. It returns two sizes, x0 and x1 (a `GUEST_REPLACE`'s 16-byte result).

**The instances' memory** (`InitModelInstances`, `instance_array_init`). One allocation of the set-up context's heap
(`SetupAllocContext` +0x08; null: the thread's current heap) holds the instances' `agl::UniformBlock`, then their
spheres, then each instance's view records, taken in order by a bump allocator on the stack. The block takes the layout
and size of the scene layout's shape block (`SceneViewLayout::shapeBlock`, +0x90, the block the members' offsets are
read from everywhere) and copies x count elements. An instance's own query (`ModelInstanceParams::ownQueries` == 1) is
an `agl::SphereQuery` whose center and radius are the instance's sphere (`InstanceConditionalBlock`); any other
nonzero value takes the queries' room but makes plain spheres. A view record's byte +0x17 is never written. Each
instance takes the next serial of the render pipeline manager (+0x9c; its +0x40 and +0x50 are the material and
instance listeners), its elements at the origin (`InitInstanceElements`), then `SetModelWorldMatrixFull` with the
identity.

**The world matrix of an instance** (`SetModelWorldMatrixFull`). The game fuses: the sphere's center is
`t + fma(r2, c2, fma(r0, c0, r1 * c1))` per row, the model's matrix is applied to each scaled row as a vector (`M0 * x`,
`fma(M1, y)`, `fma(M2, z)`, then `+ (0, 0, 0, t)`, so the first three columns get a `+ 0.0`). The radius is
`radius * (sx > sy ? max(sx, sz) : max(sy, sz))`, a tie taking the later.

**Skeletal auto-play.** A unit's own animation (`StepModelAnim`) starts at a random frame when its file flag says so. No
game code touches it after that.

## Still engine code

| Function | Job |
|---|---|
| `model_world_matrix_set` 0x802ce300 | the world offset |
| `model_resource_setup` 0x804558a0 | file to programs and render state |
| 0x814f2f00, 0x814f3620 and their neighbours | poses of another skeleton's or mirrored animations (the others are `nn::g3d::SkeletalAnimObj`) |
| `anim_skeletal_apply_records` 0x802c8520, `anim_blend_apply_records` 0x814f9460 | poses |
| `f_815001c0` | bones to world matrices, with the calculator bone |
| `model_component_models_build` 0x82e78ec0 | an actor's models |
| `model_prev_transform_write` 0x80021ca0, `actor_model_calc` 0x800cdbe0 | the previous world matrices; the actor's calc, game logic and GPU writes mixed (the shape, skeleton, material and instance blocks: 0.55 to 0.97 MB bound; libs' `gsys_Model*`, `g3d_*`, `game_PreActor*` are not connected) |

## Open questions

- Who changes the material set's view byte (`[mu+0x38]+0x31`) after it is made (`InitMaterialSet`: 0xff).
