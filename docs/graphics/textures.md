# Textures and render targets

## Cut boundary

Across OoT there are only **19 `nvnTextureInitialize` sites** and **9 `nvnCommandBufferSetRenderTargets` sites**. Textures and render targets do not need guest GPU memory pools at all:

- **Asset textures** (`agl::TextureDataMgr`, BNTX loads, aliases, CPU-generated defaults): the host creates `VkImage`s and views directly from prepared assets or explicit uploads and keeps guest texture heaps purely as CPU bookkeeping.
- **CPU-written texels** (font glyph atlas, terrain tiles): CPU writers stay in guest code; completed regions become direct host texture uploads without NVN `WriteTexels` or guest GPU storage.
- **Render targets** (`agl::utl::DynamicTextureAllocator`, persistent targets, static shadows, captures, display buffers): the host owns target `VkImage` creation, transient aliasing/reuse, and fence-governed retirement. Virtual/physical DTA pools have no GPU memory behind them.

## Shader-visible descriptor identity

Because the game's original shaders remain (and read packed `texture_id | (sampler_id << 20)` handles both from bound slots and from inside guest UBOs/SSBOs), host textures and samplers **must preserve the descriptor-pool IDs** the game registers into its texture/sampler pools — unless and until the shader translator itself is updated to remap them (for example, via Vulkan descriptor heaps).

## Completion criteria and strict rules

- Zero texture or render-target data backed by guest GPU memory pools.
- Asset aliases share host `VkImage`s explicitly.
- Render targets are created, aliased, and retired strictly by host fence lifetime.
- **Fatal on stub:** Any unimplemented `nvnTexture*` / `nvnSampler*` proc, unrecognized format/target, missing prepared asset without an explicit CPU upload path, or unregistered descriptor ID calls `hos_fatal` immediately.
