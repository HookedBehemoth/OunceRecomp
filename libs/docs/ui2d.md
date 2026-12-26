# The 2D layouts (ui2d)

The game's 2D library, under plain names: the image has none. Layouts are trees of panes. libs draws them and writes their
constants; loading, animation, text layout and the choice of shaders are the game's. Its files are `UI/Layout2Archive`
(`.buil` layouts, a Layout2 `.bfsha`). The hooks are in `games/oot/patches/ui_spine.c`.

- The constants are written as the screen is updated, or as the layout is drawn, when the layout asks for it. The memory has
  two halves, one a frame. When it is full, nothing is written. (The game then writes before the memory's begin.)
- Each text box has a glyph texture. When the box changes, all its characters are plotted again into libs' own memory,
  and the texels go to the texture only when they are not the same as before.
- Pane shaders read packed handles (`texture_id | (sampler_id << 20)`), so the game's ids must stay.
- Every UI layer seen has a 3840 × 2160 space, origin in the center, Y up.
- Tests: the title, the pause menus, every text speed, item get, the save icon, the map, capture panes.
- **Not seen running:** a picture's masks and own mask draw, a capture pane drawn as a picture, captures with their own
  texture, copies between captures, effects reduced in size, the effect made from the finished picture.
