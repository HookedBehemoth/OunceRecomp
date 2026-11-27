# The camera at the seam

Game cameras hand their view and projection to framework camera objects, and game logic binds one of them to the
main view's layer. hr builds its own projection matrix from the handed-over parameters; it does not read the engine's
camera block. Marks are in the [seam overview](README.md#conventions).

## Where game logic writes the camera

Game logic finishes writing the camera in `camera_view_loop` 0x804e48c0 (C).

| What | Where game logic writes it | Hand-over point | Values |
|---|---|---|---|
| The view | the game camera C (x19) writes eye, target and up into the framework camera V = `[[C+0x18]+8]` (doubles +0x60..+0x88, floats +0x38, +0x44, +0x50; 0x804e4e58..0x804e4ed0). V's view matrix (+8, 3×4 rows) is then computed inline or through V's vfunc +0x20 (`f_807339c0`); both paths join at 0x804e5068 | 0x804e506c | rows, eye, at, up |
| The projection | under the camera mutex, C's near +0x134, far +0x138, fovy +0x13c, aspect +0x140 and offset +0x144 go into the framework projection P = `[[C+0x18]+0x10]` (+0x98, +0x9c, +0xa0, +0xb0, +0xb4; sin, cos and tan of fovy/2 at +0xa4..+0xac), 0x804e52e4..0x804e5348 | 0x804e534c | near, far, fovy, aspect, offset |

Several game cameras hand over each frame; in Hyrule Field there are four (C-run).

## How the engine takes the main view's camera

The engine takes the camera in `f_8035a240` (from `job_calc_runner`, calc stage C). View 0 takes the layer L =
`[pipeline+0x5f0]`: the matrix of `[L+0x78]`+8 and the projection `[L+0x80]` (`[L+0x1f0]` instead when h`[L+0x8a]`
has bit 1 and one of bits 0 and 5). The take is at 0x8035a2d4. The engine's main view takes exactly the matrix and
parameters last handed over (C-run).

## How game logic binds a camera to a layer

Game logic binds a camera to a layer by name, through the camera manager M = `[g_84c9e888]` (C):

1. **The request.** A game camera component's update (`camera_component_layer_update` 0x8019c540, vtable entry
   0x84c932a8) holds a layer name (string at +0x3a0), the camera slot it wants bound (+0x39c) and the slot bound now
   (+0x398 = `camera_layer_bound_slot`(M, name), 0x8019c9f4). When they differ, it calls `camera_layer_bind_request`
   0x83b16b00(M, slot +0x39c, &name, priority 0) at 0x8019cb98; a second path calls it with slot +0x398 and priority 1
   (0x8019cd88).
2. **The binding index.** `camera_layer_bind_request` hashes the name (`murmur3_32`) and looks it up in the scene
   manager's 32 layer groups (`[[g_84eb50a8]+0x38]`, mask +0x108, sorted hash arrays; the group's +0x38 is the
   binding index b, below 16). If the priority ranks at least as high as the binding's (w`[B+0x10]`, B =
   M+0x30+0x18b) and the pending request's (w`[M+0x1b4+8b]`), both ranked through the table `g_84ca2628`, it stores
   (slot, priority) at M+0x1b0+8b.
3. **The flush.** `camera_layer_bind_flush_a` 0x83b16660 or `_b` 0x83b16a80 (M's virtuals at 0x84c7dcb8 and
   0x84c7dcc0; one returns at once, by bit 0 of b`[[g_84eb1920]+0x1d3]`) calls `camera_layer_bind` for each pending
   binding and resets its request to (−1, 3).
4. **The bind.** `camera_layer_bind` 0x83b166e0(M, slot, b, priority) checks the slot's camera handle
   (M+0x230+0x20·slot: object +8, id +0x10 against the object's +0x48). The layer is L =
   `[[g_84ea1cf0]+0x28]`[`[B+8]`] with the binding B = M+0x30+0x18b. With the slot's holder H = `[slot+0x18]`, it
   stores L+0x78 = `[H+8]` (0x83b16888) and L+0x80 = `[H+0x10]` (0x83b16890), then B+0xc = slot (0x83b16894).

H is the same pair the game camera C hands over (`[C+0x18]`+8 = V, +0x10 = P; I: that the slot's holder is the
camera's `[C+0x18]`). `layer_camera_get` 0x83b17390(M, layer index) reads a layer's camera with the engine's rule
(`[L+0x1f0]`+8 when h`[L+0x8a]` has bit 1 and one of bits 0 and 5, else `[L+0x78]`, else the default 0x84ea1c80);
`camera_component_layer_update` calls it with index 0 when no slot is bound. I: the main view's layer
`[pipeline+0x5f0]` is entry 0 of `[[g_84ea1cf0]+0x28]` (same fields, same rule).

The bind is a store, not a per-frame call: it runs once per switch, then the layer keeps V and P.

**Where hr takes it (C for the site).** 0x83b16894 in `camera_layer_bind`: x9 = L, x11 = V, x10 = P, w1 = the slot,
x8 = B. hr records L → (V, P). The main view's camera is the V bound to the main layer; hr then takes the view and
projection that `camera_view_loop` hands over for that V. This replaces `STOPGAP(camera-main-binding)` (the engine's
take of `[L+0x78]`).

## Open questions

- The other writers of `[L+0x1f0]` and h`[L+0x8a]` (U).
