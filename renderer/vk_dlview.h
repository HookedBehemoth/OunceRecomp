// The display-list viewer (docs/dlist.md): one frame captured as debug.dlist captures it (vk_dlist.h), then the game
// stands still while that frame's commands are recorded again and drawn each present, so that one can step through its
// draws, mute some and highlight one. Opened by F9 in a window (the panel: vk_overlay.h), or by debug.dlist_view=<present>
// with debug.dlist_step, debug.dlist_mute and debug.dlist_hl for a headless run. Off, a present tests dlview_armed.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "rx_nvn.h"
#include "vk_dlist.h"

namespace hsd {

/// (present) a present asks for the viewer's turn
extern std::atomic<bool> dlview_armed;
/// (renderer_start) the settings: debug.dlist_view arms the viewer for its frame
void dlview_init();
/// (dlist_present) the viewer's frame, captured: held, its lists referenced again
void dlview_frame(const DlFrame& f);
/// (present, after the present went to its queue) the viewer's turn on the presenting thread: once its frame is held, it
/// records that frame again and presents it each present, the game standing still, until the viewer closes
void dlview_present(uint64_t n, const nvn_tex* t, const int crop[4]);

// ---- the overlay's side (vk_overlay.cpp)
/// One row of the frame's tree: a submission, a list (or a packet expanded in one, or a job it calls), a pass (render
/// targets set), or a command that does work (#n, numbered as ounce dlist numbers them)
struct DlNode {
    enum Kind : uint8_t { Sub, List, Packet, Pass, Action } kind = Sub;
    bool draw = false;      // (an action that draws: step, mute and highlight act on it)
    uint16_t depth = 0;
    int32_t parent = -1, end = 0;   // (end: one past its last descendant)
    int64_t num = -1;               // (an action's #n)
    int64_t first = -1, last = -1;  // (the actions under it, by #n)
    uint32_t draws = 0, dispatches = 0;
    std::string text;     // (the row)
    std::string detail;   // (an action's state: program, textures, targets, viewport, issuer)
    std::string search;   // (what the filter matches: the row and the detail, lower case)
};
struct DlModel {
    uint64_t present = 0;
    std::vector<DlNode> nodes;
    std::vector<int32_t> action_node;   // (by #n)
    int64_t actions = 0, draws = 0;
    std::string summary;
};
/// What the next present draws differently
struct DlCtl {
    int64_t step = -1;   // (-1: the whole frame; n: no command after #n runs, and the screen shows #n's render target)
    int64_t hl = -1;     // (a draw drawn again in flat magenta over everything)
    std::vector<std::pair<int64_t, int64_t>> mute;   // (#a-#b: their draws and dispatches not run)
};
/// The viewer holds its frame and draws it (the overlay is shown then)
bool dlview_frozen();
std::shared_ptr<const DlModel> dlview_model();
DlCtl dlview_ctl();
void dlview_set(const DlCtl& c);
/// The viewer opened (it holds the next whole frame) or closed (the game goes on); its state after
bool dlview_toggle();
/// Opened or holding a frame
bool dlview_open();

}  // namespace hsd
