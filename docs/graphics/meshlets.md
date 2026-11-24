# Meshlet geometry

896 shapes in 779 model files hold their geometry as **meshlets**, not as a vertex buffer and an index buffer. The
game draws them with the task + mesh programs of `model_meshlet_taskmesh_override` (program-selection.md 3.1). This
page gives the format, read from that model's mesh stage and checked against every encoded shape of the romfs. The zoo
decodes it to plain triangles at load (`zoo/render/meshlet.*`, zoo.md "Slice 8").

Confidence: **C** where the mesh stage's code says it and the whole romfs agrees; **I** where only one of them does.

## How it was read

- The mesh and task stages of `model_meshlet_taskmesh_override` programs 414 (attribute mask 0x1061), 36 (0x1461) and
  1089 (0x13c61) were put through `tools/shaders/meshtool` (the translator's IR, structured). The stage binaries come
  from the archive: a program's BNSH variation, stages `task` and `mesh`, control section (first 0xd8 bytes) then code.
- The mesh stage reads one storage buffer, `gsys_meshlets` (its c0 table entry at 0x770 or so, per program); its
  address is the blob's start. It reads `gsys_context` (c3), `gsys_shape` (c4) and `gsys_material` (c5, the texture
  SRT) as the vertex stage of `model` does.
- A Python prototype of the decoder was run over all 896 shapes: every meshlet's attribute bits add up to its vertex
  stride, no index names a vertex its meshlet lacks, the LOD-0 triangle counts equal the counts the mesh record lists
  (6,150,799 in all), and on Keaton's mask 99.6% of triangles face the way their vertex normals point.

## The shape and its mesh record (C, data)

- Shape flag 0x10 (flags 0x12 on all 896). The shape's FVTX is all zeros; its counts at +0x50.. are zero. No encoded
  shape is skinned (skin count 0 on all 896). Every material of one asks `gsys_meshlet_override` = `taskmesh`.
- The shape's mesh pointer (+0x18) points at a different record (0x50 bytes):

| Offset | Field |
|---|---|
| +0x00 | u64 (the GPU data's end in the files seen; not used) |
| +0x08 | pointer: 0x40 zero bytes (runtime) |
| +0x10 | pointer: u32 blob size, u32 alignment (0x40) |
| +0x18 | pointer: u64 blob offset in the GPU data (the BFRES BufferInfo's offset) |
| +0x20 | pointer: u32 triangles per LOD |
| +0x28 | pointer: u32 meshlets per LOD |
| +0x3c | u32 0x40; +0x40 u32 0x7c |
| +0x44 | u8 1, u8 LOD count (1..10) |

Files with several encoded shapes give each its own blob (offsets 0, then the first blob's size, ...).

## The blob

All little-endian. Offsets from the blob's start.

| Offset | Field |
|---|---|
| 0x00 | float3 position origin |
| 0x0c | float position scale |
| 0x10 | u32 attribute mask (below) |
| 0x14 | u32[16] meshlet end per LOD (LOD k's meshlets are end[k-1] .. end[k]; unused LODs repeat the last) |
| 0x54 | the meshlet descriptors of all LODs, then the bit stream |

**The attribute mask** is the three dynamic options `gsys_meshlet_vertex_attribute_bitmask_0/1/2` as bytes (the game
copies it from the shape resource +0x6a0 into the program key; C, the masks seen are the options' choices). Bits:

| Bit | Attribute | Seen |
|---|---|---|
| 0 | `_p0` position | all |
| 5 | `_n0` normal | all |
| 6 | `_t0` tangent | 888 |
| 10 | `_c0` colour | 348 |
| 11 | `_c1` colour | 97 |
| 12 | `_u0` UV | all |
| 13 | `_u1` UV | 65 |
| 16 | `_u254` bake UV | 642 |

Bits 1-4, 7-9, 14 and 15 are never set; the zoo refuses a blob that sets one. The names come from the materials'
attribute assigns of the shapes with each mask (I for 10/11/13/16: by correlation, and the mesh stage's outputs).

**A descriptor** is (4 + UV sets + colours) u64, i.e. `4 + popcount(mask & 0x1f000) + popcount(mask & 0xc00)` u64 (the
stage computes exactly this). As u32 words d0..:

| Word | Bits | Field |
|---|---|---|
| d0, d1 | d0 0-20; d0 21-31 + d1 0-9; d1 10-30 | position base x, y, z (21-bit unsigned) |
| d4 | 16-23 | triangle count |
| d4 | 24-31 | vertex count (at most 64 seen) |
| d5 | 0-3 | normal: 6 + this bits per octahedral component |
| d5 | 4-31 | the meshlet's vertices' start in the data area, in bytes |
| d6 | 0-9 | vertex stride in bits |
| d6 | 16-20, 21-25, 26-30 | position x, y, z bits |
| d7 | 0-3 | tangent: 6 + this bits per octahedral component |
| d8.. | | one u64 per UV set (mask bits 12..16 in order), then one per colour (bits 10, 11) |

d2, d3 and the rest of d4..d7 are not read by the mesh stage (I: the task stage's culling data; not decoded).

**The data area** starts at blob + 0x54 (the descriptors are inside it: a meshlet's start is an offset from 0x54).
It is read as a bit stream: bit b is bit (b mod 8) of byte b / 8, i.e. LSB first in little-endian words.

**A vertex** (vertex i at bit `start * 8 + i * stride`), its fields back to back, in this order:

1. Position: x, y, z unsigned, of the descriptor's widths. Position = (base + q) x scale + origin, per component.
2. Normal (bit 5): two unsigned components of n bits. Each maps to `q * (32/31) / 2^n * 2 - 1` (the stage multiplies by
   1.032258); the pair is octahedral (x, y); z = 1 - |x| - |y|, and when z < 0, x' = (1 - |y|) sign x, y' = (1 - |x|) sign y;
   then normalised.
3. Tangent (bit 6): 1 sign bit (0: w = +1, 1: w = -1), then an octahedral pair as the normal's, of the tangent's width.
4. Colours (bits 10, 11). The colour's descriptor u64 is (mask word, colour word). Mask word bits 0-3: channel i is
   constant (its value is byte i of the colour word / 255); the other channels are in the stream, in channel order. When
   mask-word bits 4-7 are all set, a streamed channel is 8 bits (unorm, / 255); otherwise each streamed channel is 32
   bits, an IEEE float (I: the stage uses the bits as a float in that path; the values seen are 0.5 and 1).
5. UV sets (bits 12, 13, 16, in order). The set's descriptor u64 is (base word, scale word): u bits = (scale word bits
   24-27) + 1, v bits = (bits 28-31) + 1; u = (int16(base word low half) + q) x 2^((scale word bits 0-11) - 16), v the same
   with the high half and bits 12-23.

The bits used add up to d6's stride for every meshlet of the romfs.

**The triangles** follow the meshlet's vertices: at bit `start * 8 + vertex count * stride`, triangle t's three indices
of `bit_width(vertex count - 1)` bits each (0 bits for one vertex), at `3 t * width`. The stage writes them as the
primitive's indices unchanged (counter-clockwise front, as the game's other meshes).

## What the stages do with it (for a native path)

- The mesh stage runs 32 threads; each thread decodes vertices lane and lane + 32 (clamped to count - 1) and triangles
  lane, +32, +64, +96. It outputs the same varyings as `model`'s vertex stage (position through c4 and c3, normal and
  tangent through c4 then the view, UV through the material's texture SRT).
- The task stage (I, not read in detail) picks the meshlets (culling against `gsys_context` m22, LOD from the meshlet ends) and writes their
  indices into the payload; the mesh stage reads its meshlet index from the payload (`IsbeRead(4 x IsbeRead(0) + 16)`) (I).
- Not decoded: the task stage's culling data (d2, d3 and the high halves of d4..d7) and its LOD choice.
