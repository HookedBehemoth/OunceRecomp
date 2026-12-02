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
| [agl_PrimitiveShape.h](../include/agl/agl_PrimitiveShape.h) | quad, box and cylinder meshes |
| [agl_TextureRetry.h](../include/agl/agl_TextureRetry.h) | what happens when a texture is missing |
| [agl_ViewCamera.h](../include/agl/agl_ViewCamera.h) | a camera with its block |

## Uniform blocks

A block is a list of members, declared one after another (`UniformBlock::AddMember`, `Declare`).

- A member starts at its type's alignment. Arrays follow std140: 16 bytes per element. The block ends at a multiple of
  0x40. Type codes: 1 int, 2 uint, 3 float, 4 float2, 5 int2, 6 uint2, 7 float3, 8 float4, 0x14 raw bytes (names I).
- A block has several copies. The high half of the index byte picks the current one.
- To find the layout of a block in the game: look for its calls of `ubo_object_add_member` 0x80c56e10. The results are
  in `tools/dump/block_layouts.json`, from which `hr/gen_layouts.py` makes offsets.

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

## Still engine code

- `shader_program_find_by_name` 0x809e5914 and the archives; texture streaming; the frame's ring of uniform memory
  (`AllocFrameUniformBlock`); all passes of agl's own effects.
