# Migration and validation

## Stages

1. Host ABI, ownership tests and strict counters.
2. Host memory, buffers and texture lifetime.
3. Host UI renderer and glyph atlas.
4. Host scene resource extraction.
5. Host shadow/depth/opaque pass groups.
6. Remaining scene, compute and readback groups.
7. Host frame synchronization and present.
8. Delete NVN list translation and obsolete compatibility patches.

## Stage completion

A stage requires:

- a game-free harness for the ABI/logic
- an OoT patch scan/build
- strict accounting proving the migrated path emitted no NVN work
- representative picture/readback checks
- shutdown/fence lifetime checks
- documentation and a progress update

## No fallback rule

When a subsystem is declared host-owned, its old NVN path is unreachable by construction and any accidental entry is diagnosed. A translated command-list fallback is not used to mask missing host implementation.
