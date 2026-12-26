# Parked patches

Sites of features that were removed, for the game build that `games/oot/game.toml` names. Rebuild one as a patch declaration
([Write a patch](patches.md)); the old code is in git.

## Heart protection, flight and free camera

| Patch | Function (label) | Site | Effect |
|---|---|---|---|
| Heart protection | `f_804bd8c0` (`actor_life_write`) | Before the two `cas w11, w12, [x13]` at `0x804bdcf8` and `0x804bded0`: `w11` the old life, `w12` the new, `x13` its address, `x19` the actor | Where `w12 < w11` and `x13` is Link's life (`[actor + 7184] + 8`), `w12 = w11` |
| Flight | `f_82c415e0` (`player_movement`) | Before `tbnz w8, #1` at `0x82c4172c` (`x19` the player actor, its position at +796); after `0x82c41778` (`x25` the pose matrix) | The stick moves Link in the view's plane, through `phys_cct_change_position` |
| Flight rotation | `f_806d2530` (`phys_cct_change_position`, vtable `0x84c54f10` +0xe8) | Before `blr x8` at `0x806d25c4` (`x0` the controller, `x1` the matrix) | A yaw-only rotation; without it Link flew facing his last walking direction |
| Free camera | `f_804e48c0` (`camera_view_loop`) | The view loop's head, `0x804e5068` (`x20` the view: its 3x4 matrix at +8, the eye at +96, the target at +120, doubles) | The sticks move and turn the camera |

Link is updated by different workers on successive frames: state of a patch at his update needs a lock.

The pouch: `f_828d4a70` (`ui_pouch_add_remove`) adds or removes a content by name, `f_805b63e0` (`ui_pouch_count`) counts one. The age is
GameData's bool `Sequence_IsChildhood` (`0xcea220d3`), then a map change. Teleport, map changes and the time of day are scenario commands
now (`games/oot/patches/oot_scenario.c`).

## Temporal upscalers' camera jitter

A sub-pixel jitter of the scene's projection, for DLSS or FSR, by editing the rows in registers, so that the uniform buffers
got the jittered matrix while the game's cameras and shadow cascades kept the original. In `f_806dc520`
(`ubo_view_camera_write`), the view in `x28` (its projection at +0x1a8), an `after` row each:

| Site | Registers |
|---|---|
| `ldp q21, q22, [x8, #0x20]` at `0x806dc708` | Rows 0 and 1 in `q19`, `q20` |
| `ldr q26, [x9]` at `0x806dcf8c` | Row 0 in `q26` |
| `ldr q6, [x9]` at `0x806dcf9c` | Row 1 in `q6` |

The jitter goes on the third column of the two rows. `runtime/dlss_math.h` has the Halton sequence and the projection check.
