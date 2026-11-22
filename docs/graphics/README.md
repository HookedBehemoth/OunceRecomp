# OoT graphics replacement

This directory describes the wholesale replacement of OoT's graphics machinery. Host code owns GPU memory, textures, render state, draw recording, synchronization and composition; the game's own shaders are kept and bound by the host. The legacy NVN path is removed from each subsystem as it moves; translated command lists are not retained as a fallback.

- [Architecture](architecture.md)
- [GPU memory and buffers](memory.md)
- [Textures and render targets](textures.md)
- [Scene renderer](scene.md)
- [UI renderer](ui.md)
- [Synchronization and present](frame.md)
- [AoT and patch capabilities](aot.md)
- [Migration and validation](migration.md)
- [Implementation progress](progress.md)
