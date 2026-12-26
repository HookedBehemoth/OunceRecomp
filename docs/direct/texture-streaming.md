# Texture streaming

The texture manager (agl's `TextureDataMgr`) is libs' code (`agl_TextureData.h`); the host's side is
`libs/src/ounce/ounce_Texture*.cpp`.

## How the game streams textures

- **Whole textures, never mip ranges,** loaded synchronously on the thread that asks.
- **"No data" loads are aliases.** `System/Gfx/UnifyTex.Product.100.byml` maps about 5,000 names to about 330 shared targets.
  An alias shares its target's heap slot and image; its name is no file name.
- **Unloading is a cache.** A texture without references stays initialized and registered in an LRU list. It is destroyed only
  when an allocation fails or the heap has less than 120 MB free. It can be used again without a load, so its image must
  stay.
- **The heap is compacted all the time.** A moved texture is initialized again at its new address under the same descriptor
  id. The compaction is needed although the heap holds no texels: without it allocations fail and loads are given up.
- A source file exists only during the load, so the store's record must be found then.

What identifies a texture:

| Key | Changes at |
|---|---|
| the `TextureDataUnit` pointer | destroy (the memory is reused) |
| the descriptor id | Replace, an alias's new target, destroy; a freed id is reused within seconds, and nothing unregisters it |
| the heap slot | every move |

## The heap's memory

No texel is copied into the heap, so its blocks are a header and zeros. A plain `memcpy` of the moves would make 2.1 GB of
zeros resident; the host's copy (`ounce_HeapCopy.cpp`) writes only what is not zero. `tex.verify_moves=1` checks every copy.

## Eviction by a texture budget and by free VRAM

The game evicts by its heap's free bytes, which say nothing about VRAM. The host raises its threshold
(`GetTextureEvictionThreshold`), and the game then evicts in its own order. Two triggers: the textures' budget
(`tex.budget_mb`; by default three quarters of the VRAM less the process's other use, at least 4,378 MB, what the console's
heap holds in the store's formats), and less than 1.5 GB of free VRAM, other processes counted. The log line is "assets: VRAM
eviction".

## What will surprise you

- **A prepared texture needs its channel map.** The store keeps channels in its own order, so each view applies the game's
  swizzle on top of the store's. Without it static meshes are under-lit. `debug.nochanmap` shows it.
- **The game renders into compressed textures:** it encodes noise volumes to BC4 on the GPU through an uncompressed view of
  the block's size. So a compressed image that is not the store's must be view-compatible and a color attachment.
