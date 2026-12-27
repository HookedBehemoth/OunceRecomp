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
- **On the console the heap is compacted all the time.** Here no block moves: the heap is a range of addresses several
  times the bytes that the textures may take, so free bytes in small pieces never make an allocation fail.
- A source file exists only during the load, so the store's record must be found then.

What identifies a texture:

| Key | Changes at |
|---|---|
| the `TextureDataUnit` pointer | destroy (the memory is reused) |
| the descriptor id | Replace, an alias's new target, destroy; a freed id is reused within seconds, and nothing unregisters it |
| the heap slot | a Replace |

## The heap's memory

The heap has none. No texel is copied into it and nothing reads it, so it is 16 GB of addresses that no access is allowed
to (a read or write of a block's bytes ends the program). `TextureDataMgr::memoryLimit` is the bytes the game gives its
heap, 2,432 MB; an allocation over it evicts the cache's oldest textures, as on the console.

## Eviction by a texture budget and by free VRAM

The game evicts by its heap's free bytes, which say nothing about VRAM. After that the host evicts too, oldest first
(`agl::GetImageBytesToEvict`), counted by the images' own bytes. Two triggers: the textures' budget (three quarters of the VRAM
less the process's other use, at least 4,378 MB, what the console's heap holds in the store's formats), and less than 1.5 GB of
free VRAM, other processes and the free room in our blocks counted. A texture released in the last 6 presents stays: a recorded
list may still draw it. A test run has the fixed budget alone, so that other programs do not change its loads. The log line is
"assets: VRAM eviction".

## What will surprise you

- **A prepared texture needs its channel map.** The store keeps channels in its own order, so each view applies the game's
  swizzle on top of the store's. Without it static meshes are under-lit.
- **The game renders into compressed textures:** it encodes noise volumes to BC4 on the GPU through an uncompressed view of
  the block's size. So a compressed image that is not the store's must be view-compatible and a color attachment.
