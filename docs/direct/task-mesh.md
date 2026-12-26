# Task and mesh shaders

Two facts about this GPU (RADV, RX 6000) decide the design:

- **Native task shaders lost the device.** The device runs with the task stage off. A task stage runs as a compute step
  before the pass, and the mesh stage is drawn with `vkCmdDrawMeshTasksIndirectEXT`; how is at the head of
  `libs/src/vk/vk_task.h`. Folding the task stage into the mesh stage is not possible: one task workgroup feeds up to 32
  mesh workgroups of up to 126 vertices, past the output limits.
- **A mesh stage that spills registers can lose the device.** The [register-pressure pass](spv-late.md) keeps them from
  spilling.

## The culling's indirect records

NVN reads an indirect mesh record as `{count, first}`, Vulkan as `{x, y, z}`. So the lists' resets
(`gsys::FoliageMeshObjects::ResetLists`, `DEVIATION(cull-list-vulkan-records)`) and the records that the CPU writes
(`gsys::FoliageCounterList::ReadBack`) write y = z = 1 where the game wrote zeros. A new writer of such records must do the same.

## If the GPU hangs

- Some task stages walk a depth grid whose size comes from a uniform buffer, or loop over a count from memory: on zeros or
  garbage they run very long. Look first at what the stage read.
- `debug.marks` shows which command was running. Save the kernel's log into the run folder.

After a change here, run [the register gate](spv-late.md#check-a-change-the-gate), then walk from Kokiri to Hyrule Field and
stand in the market.
