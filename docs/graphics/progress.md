# Implementation progress

## Current stage

Stage 1 is in progress: establish the host graphics ABI and test harness before connecting real OoT rendering.

## Completed

- Migration architecture and subsystem ownership mapped.
- OoT GPU memory, texture, UI and scene replacement boundaries identified.
- Documentation structure created.

## Next

- Add host resource/UI ABI without compatibility versioning.
- Add runtime forwarding and a game-free harness.
- Replace the first OoT UI batch entry point.

## Legacy paths removed

None yet. This is intentional: Stage 1 adds the replacement seam and tests before ownership moves.
