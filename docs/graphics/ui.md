# The UI

The HUD, menus and fades are layouts: trees of panes (pictures, texts, groups, captures). libs draws them and writes what
the shaders read ([libs/docs/ui2d.md](../../libs/docs/ui2d.md)); the hooks are in `games/oot/patches/ui_spine.c`. The game
still loads layouts, animates them, shapes texts, plots glyphs and chooses shaders. With the translated frame off, the game
draws all of it.

- A layer's item `f_802f3ae0` 0x802f3ae0 draws one layout. In Hyrule Field the hearts go when it is left out, and nothing
  of a HUD stays. Only hearts were on the screen there; other elements were not tried this way.
- The constants are written as the screen is updated (`ui_menu_screen_update` 0x802f1380), or as the layout is drawn, when
  the layout asks for it. The memory has two halves of 2 MB. As the screens begin (0x837a1a60), libs takes
  the other half and empties it.
- Pane shaders read packed handles (`texture_id | (sampler_id << 20)`), so the game's sampler ids must stay.
- Every UI layer seen has a 3840 × 2160 space, origin in the center, Y up.
- The scene fader has a target of its own ("rndr_FaderLayer", made by `f_809ec490`). Who draws into it is not read.

How it meets hr's picture is in [presenting](seam/presenting.md).
