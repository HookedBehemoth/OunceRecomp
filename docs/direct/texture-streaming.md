# Texture streaming

This page explains how the game loads, caches, moves and frees its asset textures, and how the host and the back end
follow those events without keeping a CPU copy of any texel. Read it before you change `libs/src/ounce/ounce_Texture*.cpp`,
`libs/src/agl/agl_TextureData.cpp` or the back end's image lifetime (`libs/src/vk/vk_image.cpp`).

The game's texture code is agl's `TextureDataMgr`. Its functions carry the prefixes `texdata_`, `texheap_`, `texres_`
and `gfx_texture_` in `games/oot/labels.txt`. It is libs' code; libs has its types
(`libs/include/agl/agl_TextureData.h`).

## How the game streams textures

- **Whole textures, never mip ranges.** Each texture loads at full size with every mip level, synchronously, on the
  requesting thread. No code changes a resident texture's mip range.
- **"No data" loads are aliases.** `System/Gfx/UnifyTex.Product.100.byml` maps about 5,000 texture names to about 330
  shared targets. An alias gets an object of its own that shares its target's heap slot and description; its load has
  no source data.
- **Unloading is a cache.** When a texture's last reference goes, it moves to an LRU list and stays initialized and
  registered. It is destroyed only under memory pressure: when an allocation fails, or when the texture heap has less
  than `TextureCacheRejectionThreshold` (120 MB) free.
- **Compaction never stops.** The texture heap is compactible. A compaction thread moves blocks every frame, and the
  frame update re-initializes each moved texture and its aliases at the new address, under the same descriptor id. The
  movers (`texheap_compaction_move_a`, `_b`, `_c`) copy each moved block's bytes with `memcpy` when the heap's byte
  +0x1f21 is 1, which it is for this heap. The compaction is libs code (`libs/src/agl/agl_HeapCompaction.cpp`: the
  worker, its start and its three steps, in the game's order and with its decisions); only the copy is the host's (see
  below).
- **Replace** swaps an already-loaded texture's content for a new file of the same name. No run so far has reached it.
- **The budget** is one 2,400 MB `TextureHeap` plus a 32 MB compaction work heap (the movers copy each block there first), and at most 10,240 textures. The
  values come from romfs parameter files.

Terrain tiles do not use this system; see [terrain tiles and CPU texels](terrain-texels.md).

## How the back end follows it

The back end never reads texture storage. It follows the texture manager's own events. The manager and the loaders
are libs code and call the host at each (agl_TextureData.h; `libs/src/ounce/ounce_Texture*.cpp`):

| Game event | What happens |
|---|---|
| load with data | the host finds the texture's record in the prepared store and hands it to the back end before the texture is made (`vk::Texture::Initialize`); the texel copy into the heap is skipped (`OnTextureLoad`, ounce_TextureStore.cpp) |
| a texture file initialized in place (`nn::gfx::ResTextureFile`) | the same, by the texture's place in its file (`OnFileTextureInitialize`) |
| load of an alias | the alias's target (`TextureDataUnit::GetMemoryOwner`) is handed over as the same image |
| compaction move | the texture object keeps its identity, so its image and registration follow it; the movers' copies give the block's bytes as the game's do, without backing pages never written (see below) |
| released to the cache, taken back | counted; the image stays, because the game may use the texture again without a load |
| destroyed | the end of its `vk::Texture` releases the image; the image goes once no texture uses it and the frames that may read it have completed |

The table of texture states lives in ounce_TextureEvents.cpp. The back end holds no eviction policy of its own.

### The compaction's copies and the process's memory

Nothing on the host reads a block's bytes past its header (a load copies none into the heap, so a move copies zeros),
but the compaction is needed: with it stubbed, a route of 30 scene changes (Hyrule Field to Gerudo Valley, three times)
failed about 70% more texture allocations (23,500 against 13,000-15,000), loaded 8% more textures, took 12% fewer back
from the cache, gave up some loads, and left the heap's largest free block at 6-11 MB where the compaction keeps 13-29
MB.

The game's `memcpy` of the zeros backed every page it wrote: after a few scene changes the heap had 2.1 GB resident
(`assets: resident`, every 10 s in the log), and in kokiri and kokiri_outdoor 1.1-1.4 GB after 30 s. So the movers'
copy is the host's (`CopyMovedBytes`, ounce_HeapCopy.cpp). It gives exactly
the bytes the `memcpy` gives, page by page of the destination: a part whose source is zero or unbacked is left alone
when it already reads zero, released when it is a whole page (`hos_mem_discard`, unless `mem.keep_freed`), and
zeroed otherwise; any other part is copied. An unbacked page is never read, which would map the zero page. On the
route, 465 of 10.3 million pages were copied and the heap stayed at 0 MB resident. `--set tex.verify_moves=1` checks
every copy: the bytes the same, and each page left unbacked or released still unbacked (the `texture events` line
counts the checks, and a copy that differs is logged).

### Eviction by a texture budget and by free VRAM

The game decides eviction by its heap's free bytes, which say nothing about VRAM on a PC (prepared BCn images can be
larger than the console's bytes, and the console's bytes are never copied). So the manager's per-frame update asks the
host for its threshold (`GetTextureEvictionThreshold`), and then evicts LRU textures in its own order, through its own
destroy. Two triggers raise it; the larger raise wins:

- **The budget.** This process's texture images (the store's, less those already waiting to be destroyed:
  `gpu_vram_textures`) against `tex.budget_mb`. By default the budget is three quarters of the largest device-local heap
  less the rest of this process's use of it (targets, pool buffers, the driver's), and never below 4,378 MB, what the
  console's 2,432 MB texture heap holds after the store's expansion (about 1.8x). Over it, the game evicts until the
  textures are 256 MB under it, so a scene that sits at the budget does not evict and reload every frame.
- **Free VRAM.** The driver's budget minus usage (`VK_EXT_memory_budget`, so other processes count) against a 1.5 GB
  margin. A driver without that extension gets an estimate, 80% of the heap less the back end's own bytes, and the log
  says so at start.

Look for the log line "assets: VRAM eviction": the textures against the budget, free VRAM, and in how many frames the
threshold was raised.

This can destroy a texture still sampled by draws of the same present; it is on the open-work list in
[the direct back end plan](../direct-backend-plan.md).

## What identifies a texture

| Key | Stable across | Changes at |
|---|---|---|
| the `TextureDataUnit` pointer | moves, alias retargets, Replace | destroy (the memory is reused) |
| the NVN texture object | the texture's life | re-initialized in place by every move and Replace step |
| the descriptor id | moves | Replace, alias retarget, destroy; a freed id is reused after a delay |
| the name | always | never; an alias's name is not a file name, its target's is |
| the heap slot | until the next compaction | every move |

The source file exists only during the load, so the host must find the prepared record at the load.

## What will surprise you

- **Prepared textures need their channel map.** The prepared store keeps a texture's channels in its own order, so every
  sampled view of a prepared image applies the game's swizzle on top of the store's. Without it, static meshes come out
  under-lit. `debug.nochanmap` turns the map off, for a comparison.
- **The game renders into compressed textures.** It encodes its noise volumes to BC4 on the GPU, through a view of an
  uncompressed format of the block's size. A compressed image that is not from the prepared store is therefore made
  view-compatible and usable as a color attachment.
- **Persistent descriptor ids are reused.** agl's descriptor ring frees an id after the frames in flight and hands it
  out again within seconds. The back end changes a heap entry only when the game registers an id again; NVN has no
  "unregister".

## Debug switches

| Switch | Effect |
|---|---|
| `debug.noassets` | turns the prepared store off, for a before/after comparison |
| `debug.texwatch` | finds code that writes texels with the CPU (each write to a texture's pages faults once) |
| `prepared=<folder>` | the prepared store's folder (default the game folder's `prepared/`) |
