# Open work

Graphics questions that are still open. What the game's functions are that libs still calls is in
[libs-cpp-plan.md](../libs-cpp-plan.md#the-calls-into-the-game-that-are-left), where libs differs on purpose in
`games/oot/deviations.tsv`.

## Memory

- **Large GPU data in system memory.** Their pools' flags put culling object a (about 93 MB), the probe block (150 MB), job
  scratch (16.5 MB) and Vfx3's pools (88 MB) in memory that the GPU reads over PCIe. Fine on an RX 6950 XT, not measured on
  NVIDIA. The follow-up: a small host-cached header and a device-local payload.
- **The address heap maps more than the console allows** (Market: 4.1 GB against 2.8 GB), so its free size reads 0. Why is
  not known.
- **`f_800ac5d0` writes every copy of a block** (loop at 0x800ac66c), the one the GPU may be reading included. When it runs
  is unknown. The console would have the same race.

## Textures

- **A name in neither `Tex` nor `UnifyTex`** (known: `Mt_Body_Item_Navigation_DestinationPoint_Rgh`).
  `texres_request_retry_dummy` gives `DummyTextureForEvent` (grey) only when the bind argument's byte +0x1d is set;
  otherwise `agl::TexResMgr::BindResTextures` stops at that name and every later texture of the file stays unbound. Who sets the byte
  for model files is not read.

## Windows

- The builder turns `spine` off there ([the translated frame](hr-in-process.md)).

## The game's code

- Which files set `DofStage::type`, and whether the game ever uses the second depth of field. No capture reaches it.
- Placements, program selection and ELink: at the end of their pages.
