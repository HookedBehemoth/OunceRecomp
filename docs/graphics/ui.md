# The UI

The HUD, menus and fades are layouts: trees of panes (pictures, texts, groups, captures). libs draws them and writes what
the shaders read ([libs/docs/ui2d.md](../../libs/docs/ui2d.md)); the hooks are in `games/oot/patches/ui_spine.c`. The game
still loads layouts, animates them, shapes texts, plots glyphs and chooses shaders. With the translated frame off, the game
draws all of it.

- A layer's item `f_802f3ae0` 0x802f3ae0 draws one layout. All HUD elements seen are drawn this way: with it left out, none
  is left.
- The constants are written as the screen is updated (`ui_menu_screen_update` 0x802f1380), or as the layout is drawn, when
  the layout asks for it. The memory has two halves of 2 MB. The game empties a half in its frame.
- Pane shaders read packed handles (`texture_id | (sampler_id << 20)`), so the game's sampler ids must stay.
- Every UI layer seen has a 3840 × 2160 space, origin in the center, Y up.
- Scene fades have a target of their own ("rndr_FaderLayer", made by `f_809ec490`), not a layout.

How it meets hr's picture is in [presenting](seam/presenting.md).
