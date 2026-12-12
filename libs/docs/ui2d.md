# The 2D layouts (ui2d)

The game's 2D library, under plain names: the image has none. Layouts are trees of panes. libs draws them and writes their
constants; loading, animation and text layout are the game's. Where it meets the game:
[docs/graphics/ui.md](../../docs/graphics/ui.md).

## Types

- `Layout`, `LayoutShared` ([ui2d_Layout.h](../include/ui2d/ui2d_Layout.h)): the panes, the tree, the layouts that stand in
  its panes.
- `Pane`, `PaneContent` ([ui2d_Pane.h](../include/ui2d/ui2d_Pane.h)): one pane, and what it shows by its kind.
- `Picture`, `Mask` ([ui2d_Picture.h](../include/ui2d/ui2d_Picture.h)), `TextBox`, `TextGlyphs`
  ([ui2d_TextBox.h](../include/ui2d/ui2d_TextBox.h)), `CapturePicture`, `CaptureTexture`
  ([ui2d_Capture.h](../include/ui2d/ui2d_Capture.h)).
- `Effects` ([ui2d_Effects.h](../include/ui2d/ui2d_Effects.h)): a picture's shadow, glow and ring. The picture is drawn into
  a texture, each layer is blurred from it in two steps.
- `Material`, `GraphicsResource` ([ui2d_Material.h](../include/ui2d/ui2d_Material.h),
  [ui2d_Resources.h](../include/ui2d/ui2d_Resources.h)): programs, textures, samplers, blend states.

## How a layout is drawn

1. `LayoutLayerDrawer::Draw` ([ui2d_LayerDraw.h](../include/ui2d/ui2d_LayerDraw.h)) takes the layer's target and viewport.
2. `LayoutDrawer` ([ui2d_LayoutDrawer.h](../include/ui2d/ui2d_LayoutDrawer.h)) walks the panes with a `PaneIterator`.
   Captures and clipping panes stand on a `TargetStack` until their last pane is drawn.
3. `DrawPane` draws a picture, a text or a capture: one quad, or one for each character.
4. `DrawState` ([ui2d_DrawState.h](../include/ui2d/ui2d_DrawState.h)) leaves out what is bound already, and sets a target only
   before a draw to it.

## Constants

`PaneConstants` ([ui2d_Constants.h](../include/ui2d/ui2d_Constants.h)) is filled by the game; `Write` copies the parts that
are used. `ConstantRing` is the frame's half of `ConstantMemory`, which libs makes. Full memory: nothing is written. (The
game then writes before the memory's begin.)

## Characters' textures

`GlyphTexture` ([ui2d_GlyphTexture.h](../include/ui2d/ui2d_GlyphTexture.h)): each text box has one. When the box changes, all
its characters are plotted again into libs' own memory. The texels go to the texture as an NVN copy, and only when they are
not the same as before. The texture's memory is not written. The game still says which characters and where the text goes.

## The game's side

- The image has no type names for the library. Its files are `UI/Layout2Archive` (`.buil` layouts, a Layout2
  `.bfsha`); the game's side names itself `engine::ui`, `eui::ArcResourceMgr` and `game::ui`. Whether it is
  NintendoWare's lyt under another name is a guess.
- The game builds the layouts and sets text and panes every frame; that stays the game's.
- The nn::gfx wrappers the game's pane draws call (`...OfGame`, `BeginQuery`, `EndQuery`, `WriteTimestamp`) cannot
  be reached: their 2D callers (`ui_text_draw`, `ui_picture_draw`, `ui_capture_draw`, a pane's draw) lie under
  `ui_layout_draw`, which libs replaces whole, and libs' pane draws call none of the pane contents' draw slots. Their
  effect callers are renderer-resource tables libs' vfx draw never calls. `test_gfx` checks their NVN calls.
- Tests: the title, the pause menus, every text speed, item get, the save icon, the map, capture panes.

## Not seen running

A picture's masks and own mask draw, a capture pane drawn as a picture, captures with their own texture, copies between
captures, effects reduced in size, the effect made from the finished picture.
