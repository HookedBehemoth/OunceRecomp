# UI renderer

## Guest/host split

Guest code keeps layouts, pane state, animation, input, localization, text shaping, glyph selection, the pane
renderers' constant building and the choice of shader, textures and blend for each pane.

Host code owns the draws the pane renderers issue: their buffers, the binding of the game's UI shaders, textures,
samplers and blend state, glyph uploads, UI render targets and final composition.

## Primary cut

`ui_layer_draw` produces one host pass of draw records. Each pane renderer's draw issues, through a few binding helpers,
a program, uniform and storage blocks, textures with samplers, a blend state, and one or more indexed draws. The seam
records those at the helpers' call sites in the UI draw functions, then replaces the helpers there so that no
`nvnCommandBuffer*` call remains. The records bind the game's UI shaders as they are; the host does not decode the
constants into its own quad or glyph format.

The binding helpers the UI draws call:

| Helper | NVN call behind it | Recorded as |
|---|---|---|
| `f_814f2010` (from `ui_material_setup`) | `gfx_bind_program` (`f_812bd9d0`): the nn::gfx shader object's NVN program ([shader + 8]), all stages (`0x1ff`) | the program |
| `vfx_emitter_ubo_write` (`f_8002d440`) | `nvnCommandBufferBindUniformBuffer` | a uniform block |
| `f_812be080` (from `f_8155e910`) | `nvnCommandBufferBindStorageBuffer` | a storage block |
| `draw_texture_handle` (`f_80104de0`) | `nvnDeviceGetTextureHandle` of the ids [x3], [x4], then `nvnCommandBufferBindTexture` | a texture binding |
| `f_8155d1f0` | `f_812bd8e0`: polygon state, polygon offset clamp, multisample state, sample mask | render state |
| `f_8155d240` | `f_800381e0`: blend, channel mask and colour states, blend colour | render state |
| `f_8150a5c0` | `vfx_emitter_ubo_write`: 0x40 bytes at slot 2, vertex and fragment | a uniform block |
| `f_8156a600`, `f_8156a6b0` (draw_arg + 0x28, the mask path) | `f_812bdcd0`, `f_812bdc10`: report and reset counters | to be read |
| `draw_elements_instanced` (`f_8008f840`) | `nvnCommandBufferDrawElementsInstanced` | the draw |

`f_8155d490` runs before each draw and has not been read yet.

The block and texture helpers take (command holder, slot, agl stage, reference, size or sampler id). An agl stage
becomes NVN's through the table at `0x83e79c9c` (0 vertex, 4 fragment); a primitive and an index type through
`0x83e79c60` and `0x83e7a994`. A block's reference holds its GPU address first. The pane draws bind the view block at
slot 1 of the vertex stage, the pane's 0x40-byte block at slot 4 and its storage block at slot 6 of both stages
(`f_8155e910`), and the material's maps from texture slot 8.

The seam records at the helpers themselves (one `PATCH_FUNC` each), only while a UI layer draws on the calling
thread. Blocks and indices are copied when they are bound, so a record holds what the GPU would have read. Over the
`kokiri_menu` run every UI draw was recorded: about 115,000 draws in 5,000 non-empty passes, about 11 bindings and 1 KiB
of blocks and indices per draw, binding 27 distinct game programs, with no incomplete pass.

## Pane renderers

`ui_layer_draw` walks the layout's draw list (`f_81558540`) and calls `ui_pane_draw_dispatch` (`f_8154abb0`) for each
pane. The dispatch calls the renderer object at pane + 8 through its vtable slot +0x28. `ui_pane_build` makes that object
from the pane kind (pane +0xa8 bits 22..25) and stores the vtable whose GOT entry is listed below, plus 0x10:

| Kind | GOT entry | Draw | Pane class |
|---|---|---|---|
| 0 | `0x84cb7100` | empty | none |
| 1 | `0x84cb7120` | `ui_picture_draw` (`f_81550720`): material, a mask quad when the mask object's +0xd0 bit 6 is set, then one quad | picture |
| 2 | `0x84cb7128` | `ui_text_draw` (`f_8155cd80`): material, then one instanced draw per font sheet | text |
| 3, 4, 6, 7 | `0x84cb70a0`, `0x84cb7110`, `0x84cb7118`, `0x84cb7108` | empty | none |
| 5 | `0x84cb70b0` | `ui_capture_draw` (`f_8154ee50`): material, then one quad over a captured texture | capture |

Every quad uses the layout's shared index buffer (resources +0x8f0, primitive +0x900, index count +0x8fc) through
`draw_elements_instanced` (`f_8008f840`). Positions come from the pane's constants and the 0x90-byte view block
bound by `ui_material_setup` (`f_8150a630`) at slot 1 of the vertex stage, not from vertex data.

`ui_material_setup` reads the material at renderer + 0x30:

- +0x58 bit 14 enables the material. Without it, no binding is made.
- Bits 15..17 hold the texture map count (0..7). Bits 5..6 hold a state preset (`ui_material_blend`, `f_8150b6e0`). The
  preset selects the polygon and multisample state at resources + 0x140 + preset * 0x30, bound by `f_8155d1f0`. The
  blend, channel mask and colour states are bound by `f_8155d240`: the mask quad's from resources + mask preset * 0x28,
  the quad's from draw_arg + 0x30.
- +0x30 points to the maps, 0x50 bytes apart. Each map's texture descriptor is at +0x48; -1 selects the layout default
  (resources + 0xa90). Bytes +0x5c.. select the map's sampler from the table at resources + 0x1d0.

The text draw reads the text box at renderer + 8:

- If +0x17c bit 2 is set, the box is hidden unless `f_8152d970` makes an exception.
- The font is at +0xe8, and its vtable slot +0xe0 returns the sheet count.
- Per sheet, the glyph count is the u16 at [+0x248], and the texture is at [+0x110] (-1 means none).
- `ui_text_instance_count` (`f_8152c510`) turns a glyph count into the instance count. It doubles the count for one
  +0x17c mode and adds the count again when bit 4 is set.
- The glyph instances are the vertex buffer at +0x118 (+0x120 bytes).

## Vertex constants and placement

Each pane renderer's slot +0x20 (`ui_picture_constants`, `ui_text_constants`) fills a 0x634-byte builder on the CPU before
the draw pass. `ui_constants_write` copies it into the frame's constant ring and stores the reference at renderer + 0x48
(GPU address, the storage part's offset at +0x10 and size at +0x14). The draw binds the first 0x40 bytes as a uniform block
(material colours, the alpha at +0x20) and the rest as a storage block:

| Storage | Builder | Contents |
|---|---|---|
| +0x00 | +0x40 | 3 x 4 matrix, row-major, from material + 0x74 (`ui_material_constants`) |
| +0x30 | +0x70 | the four corners' colours, RGBA floats |
| +0x70 | +0xb0 | quad size, then pane + 0x8c (the size, clamped at 0) |
| +0x80 | +0xc0 | the corners' texture coordinates per map, then optional blocks by builder + 0x630 flags |

The shader spans +-size/2 around the matrix's origin. For pictures that matrix is the pane's global matrix (pane + 0x28,
3 x 4 column-major) moved to the quad's centre: the base position offset (pane + 0x84/+0x88, set by `ui_pane_build`)
plus half the size. A text box's matrix is not its pane's matrix. These facts explain the constants; the host passes
the constants to the game's shader as they are and does not rebuild them.

The draw's view object (draw_arg + 0x10, vtable `0x8489afc8`) holds the layer's projections at +0x08 (y up) and +0x48
(y down), and the target size as floats at +0x88/+0x8c. `ui_view_vertex_block` returns the reference to its 0x90-byte
vertex block (both projections, then the size twice), which every pane draw binds at slot 1 of the vertex stage. Target space has its
origin at the centre and y up. Every OoT UI layer observed so far targets 3840 x 2160.

The host seam classifies panes by these vtables for strict accounting (an unknown class is an error).

## Related OoT paths

- `pass_ui_layer_b`
- `pass_ui_layer_clear`
- `pass_final_blit`
- `ui2d_canvas_setup`
- `font_glyph_cell_write_b`
- `ui_pane_capture_alloc`
- `ui_serialize_capture`

These paths are removed or retained only as metadata/control glue once host UI ownership is enabled.

## Implementation order

1. Record the UI draws at the binding helpers, with the game still issuing them (done).
2. Host programs from the game's UI shaders, host blend states and samplers (migration stage 3).
3. Host textures for UI materials and the glyph atlas (migration stage 2).
4. Execute the UI pass from its records and stop the NVN calls at those sites.
5. UI targets and composition.
