# The camera at the seam

Game cameras write their view and projection into framework camera objects. Game logic binds one of them to the main
view's layer. hr builds its own projection matrix from the numbers handed over; it does not read the engine's camera
block. Marks are in the [seam overview](README.md#conventions). What the engine does with a camera is in [gsys: the
frame](../../../libs/docs/gsys-frame.md).

## Where game logic writes the camera

In `camera_view_loop` 0x804e48c0 (C). C is the game camera; hr takes the values at the hand-over points.

| What | Game side | Hand-over |
|---|---|---|
| View | eye, target, up go into V = `[[C+0x18]+8]` (doubles +0x60..+0x88, floats +0x38, +0x44, +0x50); V's matrix (+8) is computed inline or by vfunc +0x20 | 0x804e506c |
| Projection | near +0x134, far +0x138, fovy +0x13c, aspect +0x140, offset +0x144 go into P = `[[C+0x18]+0x10]` (+0x98, +0x9c, +0xa0, +0xb0, +0xb4) | 0x804e534c |

Several cameras hand over each frame; Hyrule Field has four (C-run).

## How the engine takes the main view's camera

`f_8035a240` (from `job_calc_runner`, stage C; libs `gsys_CameraViews.cpp`) takes the layer L = `[pipeline+0x5f0]` for
view 0: the matrix of `[L+0x78]`+8 and the projection `[L+0x80]`, or `[L+0x1f0]` when h`[L+0x8a]` has bit 1 and one of
bits 0 and 5 (0x8035a2d4). It takes exactly what was handed over last (C-run).

## How game logic binds a camera to a layer

Through the camera manager M = `[g_84c9e888]` (C):

1. `camera_component_layer_update` 0x8019c540 holds a layer name (+0x3a0), the wanted slot (+0x39c) and the bound slot
   (+0x398). When they differ it calls `camera_layer_bind_request` 0x83b16b00(M, slot, &name, priority).
2. The request finds the name's binding index b among 32 layer groups. If its priority ranks at least as high as the
   binding's and any pending request's (table `g_84ca2628`), it is stored at M+0x1b0+8b.
3. `camera_layer_bind_flush_a` 0x83b16660 or `_b` 0x83b16a80 (one of them does nothing, by bit 0 of
   b`[[g_84eb1920]+0x1d3]`) calls `camera_layer_bind` for each request.
4. `camera_layer_bind` 0x83b166e0 checks the slot's camera handle, then stores L+0x78 = V and L+0x80 = P (0x83b16888,
   0x83b16890) and the slot in the binding (0x83b16894).

This is one store per switch, not a call per frame. I: the main layer is entry 0 of `[[g_84ea1cf0]+0x28]`.
`layer_camera_get` 0x83b17390 reads a layer's camera by the engine's rule; with no camera it gives 0x84ea1c80.

**Where hr takes it (C).** 0x83b16894: x9 = L, x11 = V, x10 = P, w1 = the slot, x8 = B. hr records L → (V, P) and takes
the view and projection of the V bound to the main layer. This replaced the engine's take of `[L+0x78]`.

## Open questions

- The other writers of `[L+0x1f0]` and h`[L+0x8a]` (U).
