# The shader contract

What a translated program may rely on, and what decides a translation. The definitions are `libs/src/vk/vk_shader.h`
(`DrawProg`) and the push data in `third_party/eden/shader_recompiler/backend/spirv/emit_spirv.h`.

## Programs and variants

- **A stage is translated from its code, the numeric class of the color targets it writes and that of the vertex attributes
  it reads.** Which generics the stage before the fragment stage writes is data that the draw pushes.
- Those codes and classes are a graphics variant's key. What makes the variant before the first draw:
  - A model's shape names both a program and its vertex data when it is set up (`gsys::ShapeResource::PreparePrograms`), at the
    load. The program itself is made just before that, and is shared by shapes, whose formats may differ: each shape asks
    for its own. The targets are taken as float, as every model program's are.
  - The precompile makes a model's program for the attributes of the shapes in the romfs that draw with it: the shader pack holds
    their classes (`ounce/shaders`), and a program twice when its shapes differ. The programs of the other archives, and one no
    shape draws, are made for float attributes.
  - Any other program's variant is made by its first draw, which waits for it.
- A texture's type is its instruction's. A bound integer, rectangle or buffer texture, or another type at a size query, is
  an error: logged once, counted, and it fails the test.
- A geometry stage is translated for triangle input only. Tessellation is not translated.
- A code's variants are only added while a program has the code, so a draw, whose list holds its program, reads them without
  a lock. They go with the last of its programs, with their shader objects and constants: the game releases a program only when
  nothing draws with it. The caches keep the translation and the driver's binary. Compute programs' stay.

## Compute programs

- The local size and memory come from the control section. c0's words read 0 at translation; its grid words become
  `NumWorkgroups`.
- Whether a texture is an integer one is decided from how the program uses its texels. A handle used both ways makes a
  variant for each answer (up to four), and the dispatch picks by what is bound: OoT has 42 such handles in 38 programs.
- A dispatch waits for its variant ([why](architecture.md#data-a-draw-reads)).

## Where a shader finds its data

| Data | Place |
|---|---|
| c0, c2 (driver banks) | copied into the frame arena when the binds change |
| c1 (the program's constants) | a buffer made with the program |
| c3 and up | the game's memory, by address |
| bank 24 (graphics push constants) | the bytes the game pushed; for a stage it pushed nothing for, the console's blit block of the render area |
| storage buffers | the device address in the bank; that of an unbound slot leads to the null window, where reads give 0 |
| textures, samplers | the handle's id is the index in the one descriptor set; it is clamped to the pool, whose last entry is null |

Compute reads its texture handles from c0, not from c2.

## Fixed-function state

- **Viewport:** y is flipped, because NVN's clip space has +y up. Front faces are not inverted: the flip keeps the winding.
- **Depth:** the vertex stage converts NVN's -1..1.
- **Polygons** are drawn as triangle fans. **Quads** have no Vulkan topology.
- **An unset vertex attribute** reads (0, 0, 0, 1).

## The caches

Three files beside the executable, each with an index (`.idx`): `ounce_renderer_programs.bin`,
`ounce_renderer_compute.bin` (translations, without SPIR-V) and `ounce_renderer_shader_objects.bin` (the driver's binaries).
A file of another stamp, format or driver is made again; you never need to delete one.

`libs/src/vk/meson/shader_stamp.py` makes the stamps from the compiler, the translator's files and the regions marked
`// <stamp graphics>`, `// <stamp shared>` and `// <stamp compute>`. **Code that decides a translation's output belongs inside
a stamped region;** otherwise old translations stay in use. A change of a record's layout raises `kDiskFormat` or
`kDiskVersion`.

## Debug switches

`debug.drawlog=<present>` logs every draw and dispatch of a frame with its program, its state, its pass key and the guest's
call chain. The other `debug.*` switches are in `libs/include/ounce/ounce_Settings.h`.
