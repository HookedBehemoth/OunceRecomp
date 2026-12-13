# sead and nn::util

Small base classes of the engine. They hold no game rules, so the headers say nearly everything.

| Header | What |
|---|---|
| [sead_Projection.h](../include/sead/sead_Projection.h), [sead_Camera.h](../include/sead/sead_Camera.h) | projection and camera; the matrix is made when first needed |
| [sead_Frustum.h](../include/sead/sead_Frustum.h) | the volume a camera sees and its tests |
| [sead_BoundBox.h](../include/sead/sead_BoundBox.h), [sead_Vector.h](../include/sead/sead_Vector.h) | boxes, spheres |
| [sead_PtrArray.h](../include/sead/sead_PtrArray.h), [sead_ObjArray.h](../include/sead/sead_ObjArray.h), [sead_Buffer.h](../include/sead/sead_Buffer.h), [sead_FreeList.h](../include/sead/sead_FreeList.h), [sead_OffsetList.h](../include/sead/sead_OffsetList.h) | containers |
| [sead_SafeString.h](../include/sead/sead_SafeString.h), [sead_StringUtil.h](../include/sead/sead_StringUtil.h) | strings |
| [sead_Delegate1.h](../include/sead/sead_Delegate1.h) | an object and its member function |
| [sead_MemberFunction.h](../include/sead/sead_MemberFunction.h) | the game's member function pointers, as its delegates hold them |
| [sead_Thread.h](../include/sead/sead_Thread.h) | a thread, its message queue and a delegate thread's call |
| [sead_Random.h](../include/sead/sead_Random.h) | the random generator (xorshift, 128 bits) |
| [sead_Hash.h](../include/sead/sead_Hash.h) | CRC-32 |
| [sead_Heap.h](../include/sead/sead_Heap.h) | a heap's two calls the code needs |
| [util_Hash.h](../include/nn/util/util_Hash.h) | CRC-32, murmur3, murmur64, FarmHash64 |
| [util_ResDic.h](../include/nn/util/util_ResDic.h) | the name dictionary of resource files |
| [util_Matrix.h](../include/nn/util/util_Matrix.h), [util_Vector.h](../include/nn/util/util_Vector.h), [util_Trigonometric.h](../include/nn/util/util_Trigonometric.h) | math |

## Facts

- The global random generator (`g_84e9f788`) is xorshift128. `sead_random_init_tick` 0x80fd7080 seeds it from the clock,
  which is why the fluid's noise differs from run to run ([fluid](../../docs/graphics/fluid.md)).
- The camera manager finds a camera by name (`FindNamedCamera`). The main one is called "Main".
- `SinCosSample` uses a game table ([g3d](g3d.md)). `VectorSinCosEst` and `SinCosEst` use other formulas.
