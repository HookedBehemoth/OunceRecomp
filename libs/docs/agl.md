# agl: drawing helpers

agl is Nintendo's drawing library. It sits between the engine and `nn::gfx`: the draw context, uniform blocks, render
targets, programs found by name, textures found by name, parameter files. libs has the parts the renderer uses.

Marks are explained in the [index](README.md#marks-and-addresses).

## Types and entry points

| Header | What |
|---|---|
| [agl_DrawContext.h](../include/agl/agl_DrawContext.h) | `DrawContext`, `JobHolder` (the command buffer a job records into), `UniformBlock`, `ShaderStorageBlock`, texture lookup by name (`TexResMgr`) |
| [agl_Draw.h](../include/agl/agl_Draw.h) | `ShaderProgram` and its variations, `DrawState`, meshes |
| [agl_GPUMemBlock.h](../include/agl/agl_GPUMemBlock.h) | memory for blocks |
| [agl_RenderTarget.h](../include/agl/agl_RenderTarget.h) | color and depth targets, `TextureSampler` |
| [agl_OcclusionDepth.h](../include/agl/agl_OcclusionDepth.h), [agl_OcclusionQuery.h](../include/agl/agl_OcclusionQuery.h) | the small depth picture and its queries |
| [agl_ViewFrustumCluster.h](../include/agl/agl_ViewFrustumCluster.h) | the light grid of a view |
| [agl_CubeMap.h](../include/agl/agl_CubeMap.h) | environment cubes |
| [agl_Parameter.h](../include/agl/agl_Parameter.h), [agl_ParameterIO.h](../include/agl/agl_ParameterIO.h) | values with a `$parent`, parameter files |
| [agl_PrimitiveShape.h](../include/agl/agl_PrimitiveShape.h) | the primitive shapes' vertices and indices: quad, box, sphere, cylinder and more |
| [agl_TextureRetry.h](../include/agl/agl_TextureRetry.h) | what happens when a texture is missing |
| [agl_ViewCamera.h](../include/agl/agl_ViewCamera.h) | a camera with its block |

## Uniform blocks

A block is a list of members, declared one after another (`UniformBlock::AddMember`, `Declare`).

- A member starts at its type's alignment. Arrays follow std140: 16 bytes per element. The block ends at a multiple of
  0x40. Type codes: 1 int, 2 uint, 3 float, 4 float2, 5 int2, 6 uint2, 7 float3, 8 float4, 0x14 raw bytes (names I).
- A block has several copies. The high half of the index byte picks the current one.
- To find the layout of a block in the game: look for its calls of `ubo_object_add_member` 0x80c56e10. The results are
  in `tools/dump/block_layouts.json`.

## Bind places

Checked by `tools/dump/pass_manifest.py` against captures:

- uniform block at location L = constant buffer c(3 + L);
- sampler at location L = the texture word at c2 + 0x20 + 8L;
- storage buffer at location L = slot L of the driver bank.

## Light grid

The grid splits the view into tiles and depth slices. The picture shader reads a word of the grid block (c0 +0x510): its
tile index is (z · sizeY + y) · sizeX + x, clamped per axis. The header words +0x2c and +0x30 scale the depth slice. The
number of lights is limited by the environment word 0x710, which is 1000 (C).

hr's grid equalled the engine's at Kokiri present 1100: the same cluster counts and index sets (C).

## Depth grid

The GPU copies a 32 × 18 depth grid to the CPU. `ReadDepthGrid` reads it one or two frames later. The occluders use it
([culling](gsys-culling.md)).

## Parameter values

A parameter object has a byte per value that says "set here". Otherwise the value is the one of the `$parent` file, and
at the end the class default. `GetInheritedValue` does the walk.

## GPU memory, textures and programs

What the game still owns of them, and where libs stands.

- **Pools.** The game's heaps own the address ranges; `games/oot/patches/pools.c` gives the other pools their roles. The
  heap's pools (`gpu_pool_create`), the texture heap (2,400 MB, and a 32 MB compaction work heap), the transient targets (305 MB on the
  console, at least 512 MB here) and agl's allocator (8 MB). libs has `agl_GPUMemBlock`: a pool's making, a block's
  set-up, memory, free and end; a heap group's blocks (`gpu_pool_create`) and a heap pool's end; the
  DynamicTextureAllocator's virtual pools (`dta_virtual_pool_create`) and the terrain resource heaps' pool
  (`agl_res_memory_pool_create`). The block classes' destructors are `agl_memory_pool_destruct`'s code (they store agl::GPUMemBlockBase's vtable),
  so one libs function replaces them. The heap groups' lock, free and removal are the game's.
  The display's buffers (`display_buffers_pool_init`, `agl::BlitWindow::InitBuffers`): one 0x21 pool of the largest
  texture of the window's formats times its textures, sizes rounded up with a cap at 2^64's last multiple.
- **Heap pools.** A group shares a pool between blocks only when its byte +0x20, the request and the caller's flags
  allow it; it picks, among the pools of the request's NVN flags that still have room, the one with the fewest free
  units. A new pool is at least the request's least size in pages (`MemoryPoolHeapMgr` +0x38 by default) and holds
  `(size - block) / min(block, unit) + 1` blocks, at most the least size / 64. One block: `vt_gpu_pool_heap`; more,
  on a heap whose blocks cannot be freed alone (sead heap +0xb0): bumped (`vt_gpu_pool_heap_fixed`); else a sead
  heap of offsets from 0x100000 with a 0x20-byte record a block (`vt_gpu_pool_heap_ranged`).
- **Blocks.** libs' block helpers (`agl_UniformBlock`, `agl_UniformRing`, `agl_MappedRange`, `gfx_Memory`) serve the
  game's blocks too. The blocks themselves (`NewGPUMemBlock`, `NewTextureBlock`) and a uniform
  block's layout and memory (`UniformBlock::Declare`, `AddMember`, `AllocateMemory`) are libs' too, for the game's callers and libs'. Many functions call the block and pool helpers: the bottom function is easy to replace early,
  with the same arguments; the state (who holds which block) moves with each user. Test: scene changes over an hour,
  memory numbers in the log, unloads.
- **Vertex and index data.** The primitive shapes are libs' whole: `PrimitiveShapeMeshes` (12 shapes, their 80 memory
  blocks and buffers), written at boot by `detail::InitializePrimitiveMeshes`. Every vertex is 8 halves: position,
  normal, uv. libs also has `tera_GridMesh`. The buffers' set-up (`agl_vertex_buffer_setup`, `agl_index_buffer_setup`)
  is libs' too, and the game's other callers reach it.
- **Descriptors.** The texture and sampler pools (`desc_pools_create`) are the game's; registration is hooked. The UI's
  shaders hold texture and sampler ids, so the ids must stay.
- **Programs.** A binary shader archive's set-up (`agl::ResBinaryShaderArchive::SetUp`: the code's 0x62 pool and buffer,
  the byte order, the stage records' relocation) and agl's program archive (`ShaderProgramArchive::CreateWithOption`:
  the 0x170-byte programs, their variations' kind, stage records and code address, every program marked to be made) are
  libs' (`agl_ShaderProgramArchive.cpp`), as is a program's destructor; the variations' build, the byte-order helpers,
  the stage relocation and the source archive's set-up are the game's. Each shader file's memory is the game's;
  a shader's set-up (`gfx_shader_initialize`) is libs' (`gfx_Shader.cpp`). The files stay the game's.
- **Textures.** libs has names, requests, retries and rollback (`agl_Tex*.cpp`), the texture heap's contents (loads,
  compaction, replacements, aliases: `agl_TextureData.cpp`, `agl_HeapCompaction.cpp`), the textures made from memory
  (`agl_TextureDataInitializer.cpp`) and the texture files used in place (`nn::gfx::ResTextureFile`,
  `agl_TextureFileResource.cpp`). Their images come from the host's store (ounce_TextureStore.cpp;
  [texture streaming](../../docs/direct/texture-streaming.md)). The terrain's tiles are still the game's load
  (`assets.c`). Test: Market, fast travel, the texture budget.

## Still engine code

- `shader_program_find_by_name` 0x809e5914 and the archives; texture streaming; the frame's ring of uniform memory
  (`AllocFrameUniformBlock`); all passes of agl's own effects.
