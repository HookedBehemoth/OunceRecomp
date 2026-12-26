# Renderer pages

The Vulkan renderer (`libs/src/vk`) and the parts of the game it depends on. The rules it keeps and the open work are in
[the direct back end plan](../direct-backend-plan.md); how pools are backed is in [memory](../graphics/memory.md).

| Page | Topic |
|---|---|
| [Architecture](architecture.md) | What a command list becomes, waits, what a draw reads |
| [Render jobs](jobs.md) | Pass keys, formats, work kept out of jobs |
| [The shader contract](shader-contract.md) | What a translated program expects; the caches |
| [Task and mesh shaders](task-mesh.md) | The GPU hangs and the defenses |
| [The register-pressure pass](spv-late.md) | Its gate and its limits |
| [Render targets](render-targets.md) | Sizes, shadows, upscaling |
| [The transient pool](transient-pool.md) | One range of memory for the transient targets |
| [Uniform data](uniform-rings.md) | Who writes blocks, and when |
| [Texture streaming](texture-streaming.md) | How the game loads and evicts; our budget |
| [Terrain tiles and CPU texels](terrain-texels.md) | Texels that are not from the store |
| [The asset converters](converters.md) | Making and checking the texture store |
| [The frame loop](frame-loop.md) | Threads, phases, waits |
| [The movie player](movie-player.md) | Reading, pacing |
| [Havok](havok.md) | How physics, cloth and AI reach Havok |
| [The shader census](shader-costs.md) | Tools for what shaders cost |
