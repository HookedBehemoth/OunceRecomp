# Migration and validation

## Stages

1. Host ABI, ownership tests and strict counters.
2. Host memory, buffers and texture lifetime.
3. Host programs (the game's shaders), render states and samplers.
4. Host UI draw recording and glyph atlas.
5. Host scene draw recording.
6. Host shadow/depth/opaque pass groups.
7. Remaining scene, compute and readback groups.
8. Host frame synchronization and present.
9. Delete NVN list translation and obsolete compatibility patches.

Stages 2 and 3 are prerequisites of executing records, not of recording them. A seam may record draws first, with
the game still issuing its NVN calls, so the records can be checked against what the game binds.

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
