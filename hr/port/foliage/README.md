# Foliage ports: what moved

The ports are in libs now; see [gsys: foliage](../../../libs/docs/gsys-foliage.md). Patches name this file for two
lists:

- **The hand-over list** (what the foliage dispatches read, engine block EB_FOLIAGE_DISPATCH): the fields and engine
  addresses are the members of `FoliageSystem`, `FoliageCullContext`, `FoliageScene` and `FoliageCullFlag`; hr's side is
  `SceneInputs::FoliageStateInputs`. The engine's addresses: F = `[[g_84c9f2c8]]` (flags F+0x141 bit 0 off, F+0x30 bit 0
  no table, F+0x2b0 system flags bits 2..13; programs `[F+0xf8]`), C (C+0x138 flags, C+0x2aa0 special mode, C+0x2a90
  stage), scn = `[C+0x338]`: unit records +0x598 + set·0x90 + kind·0x48, draw lists +0x6d0 + kind·0x40, grid records
  +0x878 + u·0x130, gather queues C+0x2ad0 and C+0x2af8, the shadow-update byte `[C+0x2a0]`+0x3e9.
- **"The gather queries":** `FoliageGatherQuery`; the engine functions are `cull_gather_query_submit` 0x82c1ef30,
  `_post` 0x82c213e0, `_enqueue` 0x82c22af0, `_readback` 0x82c1efd0, `f_82c1f020` (the reset), and the submitter
  `f_8324a1b0` (query at +0x2f2c8 of an unknown game object).

Where `hr/foliage.cpp` differs: without the dispatch state (`dispatch_given`) it runs the unified list program's
variation 0 and its own tables; the dispatch options then are ENABLE_VFOC 0 and VFC_TYPE 0 (`dispatch_specs`). It uses
one id map for shoot branches and leaves (the engine has two), binds by reflection, and does not read back gather
queries. At HF child, present 1500, the port's plan is variation 10 with 292 groups, hr's own the same count.

Open: the GPU may write +0x20..+0x920 of the occlusion depth data (U).
