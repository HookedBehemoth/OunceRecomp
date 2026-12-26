# agl: drawing helpers

agl is Nintendo's drawing library, between the engine and `nn::gfx`.

- **Uniform blocks** are lists of members declared one after another. A member starts at its type's alignment, arrays follow
  std140, the block ends at a multiple of 0x40. Type codes: 1 int, 2 uint, 3 float, 4 float2, 5 int2, 6 uint2, 7 float3,
  8 float4, 0x14 raw bytes (names I). To find a block's layout in the game, look for its calls of `agl::UniformBlock::AddMember`;
  the results are in `tools/dump/block_layouts.json`.
- **Bind places:** a uniform block at location L is constant buffer c(3 + L); a sampler the texture word at c2 + 0x20 + 8L; a
  storage buffer slot L of the driver bank.
- **A block can be bound larger than declared:** `gsys_environment` declares 1,824 bytes and is bound with 16,960, the skeleton
  48 and 13,440. No program reads past its declared size at a fixed place.
- **The light grid's lists** are built with a GPU counter, so their order differs from frame to frame. A draw that reads
  them through a stale header can pick another light.
- **The depth grid** (32 × 18) is read on the CPU one or two frames after the GPU wrote it. The occluders use it
  ([culling](gsys-culling.md)).
- **A parameter object** has a byte per value that says "set here". Otherwise the value is the `$parent` file's, and at the
  end the class default (`GetInheritedValue`).
- **Heap pools.** A group shares a pool between blocks only of equal NVN flags, and only when its byte +0x20, the request and
  the caller's flags allow it; it picks the pool with the fewest free units that still has room.
- **The block classes' destructors** are `agl::GPUMemBlockBase::Destruct`'s code, so one libs function replaces them all.
- **A program's room can hold garbage:** the game's constructors of `agl::ShaderProgram` leave it as the heap gave it. Only
  the flag `Ready` says that a program is there.
- **Descriptor ids must stay the game's:** the UI's shaders hold packed texture and sampler ids (`texture_id |
  (sampler_id << 20)`).
