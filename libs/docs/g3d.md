# nn::g3d

`nn::g3d` is the SDK's model library. It draws the game's model files (bfres): shapes, materials, skeletons, shader
parameters.

## Types

| Header | What |
|---|---|
| [g3d_ShapeObj.h](../include/nn/g3d/g3d_ShapeObj.h) | `ShapeObj`: the shape block, blend shapes, the LOD meshes. `WriteShapeUnitRow`, `WriteShapeUnitSeed` |
| [g3d_MaterialObj.h](../include/nn/g3d/g3d_MaterialObj.h) | `MaterialObj`: writes the material's block when a value changed |
| [g3d_ResShaderParam.h](../include/nn/g3d/g3d_ResShaderParam.h) | `ResShaderParam`: how each parameter type is converted to block words |
| [g3d_SkeletonObj.h](../include/nn/g3d/g3d_SkeletonObj.h) | `SkeletonObj`: bone matrix palette, billboard bones |
| [g3d_ResShaderProgram.h](../include/nn/g3d/g3d_ResShaderProgram.h) | a program of a shader file; finding its slots |

## Facts

- The shape block (c4) starts with the world matrix; its user area has rows `WriteShapeUnitRow` fills. Row 1 is the
  model's scale and its largest part, row 5 another ([models](gsys-models.md)).
- A texture matrix (`ConvertTexSrt...`) uses the sine table of 256 angles (`SinCosSample`), which is game data and not
  exact. Checked: rotate 262°, scale 14.8 gives c5 +0x20 = `c003d25e 416a7d39 c16a7d39 c003d25e` (Tree_A_01's
  billboard).
- The skeleton palette is 13,440 bytes long (bound); the shader declares only 48.
- A block can be bound larger than declared: `gsys_environment` declares 1,824 bytes and is bound with 16,960. No
  program reads past its declared size at a fixed place.
- Programs are chosen at load, once per shape and pass slot ([program
  selection](../../docs/graphics/program-selection.md)). Meshlet models: [meshlets](../../docs/graphics/meshlets.md).
- Bone local records: the entries are 0x60 bytes: flags, scale at +0x10, 3×4 matrix at +0x20. Worlds are 0x40 bytes a
  bone.

## Still engine code

Skeletal animations' calculation and writes into bone records (`anim_skeletal_apply_records`, see [models at the
seam](../../docs/graphics/seam/models.md#where-a-pose-crosses-the-seam)), the world matrix pass `f_815001c0`, the
program selection code, and the calculator bone.
