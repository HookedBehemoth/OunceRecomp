# Foliage and terrain at the seam

Both are game modules, not engine classes. How they work: [foliage](../../../libs/docs/gsys-foliage.md),
[terrain](../../../libs/docs/tera.md). Marks: [overview](README.md#conventions).

## Foliage

F = `[[g_84c9f2c8]]`, C = `[F+0xf0]`.

- **The contact lists** hold what bends the grass: points (`foliage_contact_point_push`) and segments
  (`foliage_contact_segment_push`), written by `foliage_actor_contacts_update` from `actor_movement`. The game writes the
  back buffer under a mutex (C+0x3a8, C+0x13d0); libs' reader must take the same mutex. A full point list drops its
  farthest node.
- **If the GPU address that `FoliageGridRecord::CreateBlocks` stores is lost, no grass is drawn,** and nothing reports it.
- U: the writers of the player point C+0x348 and of the flags F+0x140, and what swaps the contact buffers.

### The placement files

`f_832f3760` takes the stage's Banc resource "Main" and asks for the files once per stage: LowTree and Ornament
(`gsys::FoliageUnitRecord::LoadFile`) and six grid files (`gsys::FoliageGridRecord::LoadFile`). There is no tile streaming. The
unload is U.

## Terrain

- The game reads heights on the CPU (`tera_ground_node_test`), so the height data must stay loaded.
- The LOD centre in play comes from `tera::TerrainComponent::Calc` (the main camera's actor) alone (C-run). It equals the eye.
