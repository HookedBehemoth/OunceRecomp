# AoT and patch capabilities

## Need

The current AoT summaries describe whole-function patching and NVN-layer calls, but not ownership transfer to a host graphics renderer.

## Additions

- A host graphics capability in the OoT game description.
- Whole-function patches declare which resources/work are produced by the host.
- Replaced renderer entry points can make their legacy graphics callee subgraph unreachable.
- Patch validation can forbid NVN command emission after ownership transfer.
- Host handles and host-buffer mappings are explicit in patch declarations or wrapper types.
- A strict replaced-path audit reports calls into still-lifted legacy graphics functions.

## Constraints

The executable and renderer are built/deployed together. The new ABI has no compatibility version negotiation, and the AoT capability name is not a compatibility promise across releases.

Existing `PATCH_FUNC` and `PATCH_AT` remain the transport for the exact game build. The capability governs validation and elimination, not a runtime feature negotiation.
