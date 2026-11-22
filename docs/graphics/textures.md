# Textures and render targets

## Asset textures

Prepared OoT assets, aliases, CPU-generated defaults, terrain tiles and glyph atlas updates enter through host texture requests. The host creates images and views directly and returns opaque handles.

The guest `TextureData` remains authoritative for name, reference and cache behavior. NVN texture objects, storage addresses and descriptor IDs are not host resource identity.

## Render targets

The host target allocator replaces agl DTA placement, parking and transient-pool simulation. Targets are identified by pass/target key and shape, allocated from host frame arenas, and retired by host fence lifetime.

Persistent targets include the window output, frame/UI composition surfaces, static shadows and retained captures. Transient targets are scene-pass owned and acquired/released through the host frame context.

## UI atlas

The font glyph writer continues on the CPU. Each completed glyph region becomes an explicit host texture upload. The atlas no longer needs NVN `WriteTexels` or guest GPU storage.

## Completion criteria

- no `nvnTextureInitialize`, `nvnTextureFinalize`, DTA slot, transient NVN pool or descriptor registration in a migrated path
- asset aliases share host images explicitly
- render targets are created and destroyed only by host code
- host images have deterministic per-frame use/lifetime accounting
