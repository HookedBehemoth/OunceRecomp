# Presenting hr's picture

hr's final image replaces the 3D layer's output, and the UI stays on the engine's path over it. This page describes
the layers, the order they compose in, and where hr's image goes. Marks are in the
[seam overview](README.md#conventions).

## The layers

agl's layer renderer R = `[g_84ea1cf0]` holds the layers by id at `[R+0x28]` (count R+0x20). `layer_register`
0x80f8f5b0 stores a layer there and gives it three job entries: kind 0 (R+0x38), kind 1 "Layer(SubDraw)" (R+0x48) and
kind 3 "Layer(GPUCalc)" (R+0x58). It stores the id at layer+0x94 and the display index at layer+0x8f (C).

| Layer | Id | Made by | Mark |
|---|---|---|---|
| Main_3D_0 (the Main scene) | 0 | `model_scenes_boot_create` → `layer_3d_create_named`(0, 0) → `layer_3d_create` 0x81194640 (0x8f0 bytes, `layer_3d_ctor` 0x80f8ef70) | C |
| UI_2D | 5 | `f_83b71980` → `layer_2d_create` 0x831e0b40 ("UI 2D") | C for the name; I that it takes id 5 (the id comes from a config byte, +0xb64) |
| UI_3D_0 (the UI scene, CreateNdsr false) | 6 | `model_scenes_boot_create` → `layer_3d_create_named`(2, 1) | C |
| UI_2D_Overlay | 7 | `gfx_system_init` → `layer_2d_create` (fixed id 7, 0x831de788) | C |
| Tool 2D, Tool 2D Super | 0x10..0x1f | `f_83b71980` (+0xa3c, +0xb28) | C for the range; debug tools (I) |

The ids come from the table 0x83f31470 = {0, 5, 6, 7}; the names come from the string table `[g_84ca9b90]` (C). A 2D
layer is the base class: 0x888 bytes, vtable 0x84ba9c48 (`layer_base_create` 0x80f8f010). A 3D layer adds the scene L
at +0x888 and its view index at +0x8e8.

UI_3D_0 is a second 3D layer: the UI scene's models. A replacement keyed on the Main scene's L leaves it on the engine
(C: it is a separate layer with its own L).

## The composition order

All layers draw into one image: the frame buffer. It is #649 in the captures, at the frame size F (2048 × 1152 at the
defaults, [render-targets](../../direct/render-targets.md)).

1. **Stage C, the layer phase.** Each layer records its lists, step by step (C).
2. **The draw phase, on the main thread.** `frame_proc_draw` 0x802eb020 runs in this order (C):
   1. `frame_gate_primary` (+0xb4).
   2. The draw method tree (+0xfc). It runs `frame_draw_tv` → `pass_draw_main_screen` → `layer_lists_caller` →
      `layer_lists_call_caller` 0x807ccda0, which sorts the display's lists by their key and calls them in one
      `CallCommands` (0x807cd418). The key is id × 0x102 + 0xffff + step (0x8008181c), so every step of Main_3D_0
      runs before UI_2D, UI_3D_0 and UI_2D_Overlay.
   3. `pass_final_blit` 0x80285b00. `frame_proc_draw` calls it as vfunc +0x30 of `[x19+0x1a0]` at 0x802eb14c, with the
      window target `[x19+0x180]`.
3. **The window copy.** `pass_final_blit` copies the frame buffer to the window texture (O, 2560 × 1440 at the
   defaults). Its program depends on the window format a2+0x68: 0x25, 0x3d or 0x29 (C for the branches; which NVN
   format each code is, is U). The host then presents the window texture.

The blitter is display+0x528, vtable 0x84c1ff40 (+0x30 = `pass_final_blit`). `pass_draw_main_screen` stores it in the
window holder's +0x1a0 (0x802ab8cc..0x802ab904) when b`[[[R']+0xc0]]+0x7d1` bit 2 is set, with R' = `[g_84ca6bc0]`
(C). The blitter's source is `[a0+0x20]`. It has a size at +0x48 and +0x4a and a texture id at +0x70. That this source
is #649 is C-run ([pass-manifest](../pass-manifest.md) row 66), not traced in code.

## Where the 3D layer writes the frame buffer

The 3D layer's last step is `layer_step_kind9` 0x802702e0. With V as the view, it runs (C):

1. `pass_aa` (+0x128) runs SMAA. When the render size equals the output size, SMAA writes the frame buffer itself
   (`games/oot/patches/ndsr.c`).
2. `layer3d_frame_output` 0x8027aa60 (+0x19c, its only caller) takes the view's output entry E = `[L+0x1b70]`+0x10 +
   0x53d8·view and writes E+0x40 (a render buffer) at the viewport E+0x18. It takes one of three paths:
   - the NDSR upscaler: `ndsr_layer_draw` → `ndsr_stage_pass` → `pass_smaa_output`, which runs the network or the
     host's upscaler from the render size S to the output;
   - `f_80a252c0` when b`[L+0x1b60]+0x9a0` is set and `[L+0x1b58+0xea0]` > 0;
   - `f_836c4530`, a plain copy.

   It then composites an optional overlay (`f_83559a40`, `f_83559ab0` with E+0x2e0 and E+0x3b78) and calls
   `f_80273520` and `f_80278ef0`.

   In Hyrule Field one path runs, once per present from the 3D layer's first frame: the site 0x8027abf8 (path A).
   The sites 0x8027ac9c and 0x8027aed4 (paths B and C) did not run (C-run).
3. Raises hook +0x70 with stage 2 (+0x1d0), then ends the view's list (`f_80270700`) and the depth grid object's frame
   (`f_802731c0`).

**Dynamic resolution.** The 3D scale moves only S (`dynres_update` 0x8007c120, bit 0xc of the scheduler). The upscale
maps S to the frame size, and the frame buffer's size does not change in play
([render-targets](../../direct/render-targets.md)).

**Colour.** The frame buffer holds the tonemapped (`pass_copy_aa`, hdr_compose) and anti-aliased picture. The UI
blends over it, and `pass_final_blit` reads it. Its NVN format and whether its alpha is read are U.

## What the UI reads of the 3D picture

- **It draws over it.** The UI's Layout2Shader MergeShader draws into #649 (C-run, [post-chain](../post-chain.md)). So
  hr's picture must be in the frame buffer before UI_2D's lists run.
- **The pause background, `pass_pause_texture` 0x8006ec60.** This is the base layer's vfunc +0x48, not a 3D-only
  pass. Both vtables hold it: 0x84ba9c90 for the 2D layer and 0x84c2ba38 for the 3D layer. `layer_list_record_post`
  calls it directly when a layer has not overridden the slot (0x8006d3bc..0x8006d3d0, C). It is a per-layer frozen
  picture: a snapshot of the layer's own render target, drawn back in later frames. Its branches (C, a0 = the layer,
  a1 = the step context):
  - **Capture.** When h`[layer+0x884]` has bits 2 and 9 set (0x8006ef5c), it frees any old snapshot, allocates "pause
    texture" from the DTA into layer+0x878, and draws the step target's colour into the snapshot, with source
    `[[a1+0x18 or a1+0x20]+0x20]`+8 and target `[a1+0x48]` (0x8006f418..0x8006f5f0).
  - **Show.** While layer+0x878 is set and bit 3 is clear, it draws the snapshot into the step's target
    (0x8006f2f8..0x8006f3e4).
  - **Release.** With bit 3 set, it frees the snapshot (0x8006f7e8).
  - **Second drawer.** `f_835a2090`(`[layer+0x360]`, …) draws whenever layer+0x360 is set (U what).

  For the Main 3D layer the step target is the frame buffer (I), so the pause background is a snapshot of the frame
  buffer as it stands at that step. It includes hr's copy only if the capture runs after step 9 (U: which step context
  reaches +0x48). Who sets +0x884 bits 2, 3 and 9 is U. It runs four to eight times per present, from
  `layer_list_record_post` +0x674, which `job_scheduler` +0x19d0 calls, on the main thread and every module worker
  (C-run).
- **Capture panes and the save picture.** `ui_serialize_capture` 0x80bd1820 walks a layout pane chain from
  `[[g_84c9e2a8]+0x70]+0x150` and serializes that pane's texture through `texdata_serialize_jpg` →
  `texdata_copy_to_buffer` (C). `ui_capture_draw` 0x8154ee50 only draws a pane's material (C). Which code fills the
  capture pane's texture, and from which image, is U (I: a copy of the frame buffer).

## The replacement point

**After `layer3d_frame_output` returns in `layer_step_kind9` (0x80270470).** Only for L = the Main scene and the main
view. Record onto that list (`[a1+0x58]`) a draw that copies hr's final image into E+0x40's colour target at the
viewport E+0x18. Why there:

- It is after every engine write to the frame buffer: SMAA in `pass_aa`, and the upscale or copy (C).
- It is before every UI list. The 3D layer's step 9 sorts before every UI layer's step 0 (C, key above).
- Steps 2 and 3 of `layer_step_kind9` still run, so the list end, the depth grid frame and hook +0x70 stay intact.
- While the engine still renders, the replaced picture can be compared with the engine's in the same frame.

**What hr must provide:** an image at E+0x18's size (the frame size), already tonemapped and anti-aliased, in the
frame buffer's format and colour space, as the engine leaves it after step 9. The copy can also be a draw that hr
records with its own back end, if the host orders it on the same queue before the layer lists' `CallCommands` (I: the
host translation must keep that order).

**Alternatives, not recommended:**

- Replacing `pass_final_blit`'s source would drop the UI, which is drawn into #649.
- Replacing `layer3d_frame_output` leaves SMAA writing the frame buffer at a ratio of 1.0. It also drops the overlay
  composite.

## Open questions

- The frame buffer's format, size and texture, and whether its alpha is read.
- That the blitter's source `[a0+0x20]` is E+0x40's colour.
- UI_2D's id.
- Which picture the pause background and the capture panes use.
