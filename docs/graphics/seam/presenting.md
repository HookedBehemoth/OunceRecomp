# The layers and the picture

The layers the game makes, the order they compose in, and what the UI reads of the 3D picture. The composition is
libs' code now; this page keeps what the code does not say. Marks are in the [seam overview](README.md#conventions).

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
at +0x888 and its view index at +0x8e8 (`agl::Layer`, `agl_Layer.h`). UI_3D_0 is a second 3D layer with its own L:
the UI scene's models.

## The composition order

All layers draw into one image: the frame buffer, #649 in the captures, at the frame size F (2048 × 1152 at the
defaults, [render-targets](../../direct/render-targets.md)). The layers record their lists in stage C; the main thread
calls them in the draw phase, sorted by key, then `pass_final_blit` copies the frame buffer to the window texture
(2560 × 1440 at the defaults). The code: `frame_proc_draw` (`agl_DisplayFrame.h`), `pass_draw_main_screen`
(`agl_MainScreen.cpp`), `layer_lists_call_caller` (`agl_Layer.h`), `pass_final_blit` (`agl_WindowBlit.h`), the 3D
layer's last step `layer_step_kind9` (`gsys_Layer3D.h`) and its output `layer3d_frame_output` (`gsys_FrameOutput.h`).

- The key puts every step of Main_3D_0 before UI_2D, UI_3D_0 and UI_2D_Overlay: the UI draws over the 3D picture.
- The window copy's program depends on the window format: 0x25, 0x3d or 0x29 (C for the branches; which NVN format
  each code is, is U).
- **Dynamic resolution** moves only the render size S (`dynres_update` 0x8007c120, bit 0xc of the scheduler). The
  upscale maps S to the frame size; the frame buffer's size does not change in play.
- **Colour.** The frame buffer holds the tonemapped and anti-aliased picture. The UI blends over it, and
  `pass_final_blit` reads it. Its NVN format and whether its alpha is read are U.

## What the UI reads of the 3D picture

- **It draws over it.** The UI's Layout2Shader MergeShader draws into #649 (C-run, [post-chain](../post-chain.md)).
- **The pause background** (`pass_pause_texture` 0x8006ec60, libs `agl::Layer::PreDraw`): a snapshot of the layer's
  own target, drawn back in later frames. It is the base layer's vfunc +0x48, so 2D and 3D layers both have it. Who sets
  h`[layer+0x884]` bits 2, 3 and 9 (make, free) is U; so is what `f_835a2090` draws when layer+0x360 is set. It runs
  four to eight times per present, on the main thread and every module worker (C-run).
- **Capture panes and the save picture.** `ui_serialize_capture` 0x80bd1820 walks a layout pane chain from
  `[[g_84c9e2a8]+0x70]+0x150` and serializes that pane's texture through `texdata_serialize_jpg` →
  `texdata_copy_to_buffer` (C, still the game's). `ui_capture_draw` 0x8154ee50 only draws a pane's material (C). Which
  code fills the capture pane's texture, and from which image, is U (I: a copy of the frame buffer).

## Open questions

- The frame buffer's NVN format, and whether its alpha is read.
- UI_2D's id; which picture the pause background and the capture panes use.
