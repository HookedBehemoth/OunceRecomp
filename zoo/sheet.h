// Contact-sheet pages for the zoo's sheets (--sheet, --sheets): frames tiled 1:1 into pages of C x R cells, each with
// a label strip under it, drawn with a built-in 5x7 bitmap font. Empty cells take the background colour.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace zoo {

/// Text in the built-in 5x7 font (upper case; letters are drawn as capitals), each glyph scaled by `scale`, its top
/// left at (x, y) of an RGBA8 image w wide, h high; characters it lacks are drawn as a box
void draw_text(std::vector<uint8_t>& rgba, uint32_t w, uint32_t h, int x, int y, const std::string& text, const uint8_t colour[3],
               int scale = 2);

struct SheetCell {
    std::vector<uint8_t> rgba;   // (cell_w x cell_h, the frame)
    std::string label;
    bool failed = false;         // (the label in red)
};

/// The label strip's height under each cell
constexpr uint32_t kLabelStrip = 24;

/// Writes cells as pages of cols x rows: <prefix>_01.png, _02.png, ...; returns the page count (0: a write failed)
int write_pages(const std::string& prefix, uint32_t cell_w, uint32_t cell_h, uint32_t cols, uint32_t rows, const std::vector<SheetCell>& cells,
                const uint8_t background[4], int first_page = 1);

}  // namespace zoo
