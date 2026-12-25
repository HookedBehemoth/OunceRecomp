// The display-list viewer (docs/dlist.md): one frame captured as debug.dlist captures it (vk_dlist.h), then the game
// stands still while that frame's commands are recorded again and drawn each present, so that one can step through its
// draws, mute some, highlight one, and look at any texture the frame writes or reads as it is at the step (and as it was
// before the step's command). Opened by F9 in a window (the panel: vk_overlay.h), or by debug.dlist_view=<present> with
// debug.dlist_step, _mute, _hl, _target, _follow, _diff, _show and _pixel for a headless run. Off, a present tests
// dlview_armed.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <vulkan/vulkan.h>

#include "rx_nvn.h"
#include "vk_dlist.h"

namespace hsd {

struct Image;

/// (present) a present asks for the viewer's turn
extern std::atomic<bool> dlview_armed;
/// (renderer_start) the settings: debug.dlist_view arms the viewer for its frame
void dlview_init();
/// (dlist_present) the viewer's frame, captured: held, its lists referenced again
void dlview_frame(const DlFrame& f);
/// (present, after the present went to its queue) the viewer's turn on the presenting thread: once its frame is held, it
/// records that frame again and presents it each present, the game standing still, until the viewer closes
void dlview_present(uint64_t n, const vk::Texture* t, const int crop[4]);

// ---- the overlay's side (vk_overlay.cpp)
/// A texture's level and layer that the frame's commands write (a render target, a cleared or copied texture, an image
/// a stage stores to) or read (a texture a draw's stages sample): what the view and the thumbnails show
struct DlImage {
    Image* im = nullptr;    // (held while the viewer holds the frame)
    uint32_t level = 0, layer = 0, w = 0, h = 0;
    uint32_t format = 0;    // (the image's VkFormat)
    bool depth = false, stencil = false;   // (its aspects)
    bool written = false;   // (a target: some command writes it)
    bool shown = true;      // (the view can draw it: not multisampled, not 3D, not the placeholder)
    std::string name;       // (t<k> for a target, its size and format, then who first writes it; a read texture's pool name)
    std::string search;     // (the name, lower case: debug.dlist_target and the filter match it)
    std::vector<int64_t> writers;   // (the commands that write it, #n ascending)
};
/// A texture a command's stages read: the stage and slot, and the image
struct DlRead {
    std::string slot;
    int32_t img = -1;
};
/// One row of the frame's tree: a submission, a list (or a packet expanded in one, or a job it calls), a pass (render
/// targets set), or a command that does work (#n, numbered as ounce dlist numbers them)
struct DlNode {
    enum Kind : uint8_t { Sub, List, Packet, Pass, Action } kind = Sub;
    bool draw = false;      // (an action that draws: step, mute and highlight act on it)
    uint16_t depth = 0;
    int32_t parent = -1, end = 0;   // (end: one past its last descendant)
    int64_t num = -1;               // (an action's #n)
    int64_t ev = -1;                // (an action's, or a list not captured's: its event, where a replay can be cut)
    int64_t first = -1, last = -1;  // (the actions under it, by #n)
    uint32_t draws = 0, dispatches = 0;
    std::string text;     // (the row)
    std::string detail;   // (an action's state: program, textures, targets, viewport, issuer)
    std::string search;   // (what the filter matches: the row and the detail, lower case)
    std::vector<int32_t> writes;   // (an action's: the images it writes, colour targets first, by DlModel::images index)
    std::vector<DlRead> reads;     // (a draw's or dispatch's: the textures its stages read)
};
struct DlModel {
    uint64_t present = 0;
    std::vector<DlNode> nodes;
    std::vector<int32_t> action_node;   // (by #n)
    std::vector<int32_t> event_node;    // (by event: the actions, and the calls (and submissions) of lists not captured,
                                        // whose commands a replay cut before them does not run; -1: a call nested too deep)
    int64_t actions = 0, draws = 0;
    std::string summary;
    std::vector<DlImage> images;    // (every texture the frame writes or reads)
    std::vector<int32_t> targets;   // (the written ones, in the order of their first write: t0, t1, ...)
};
/// What the next present draws differently, and what the view shows
struct DlCtl {
    int64_t step = -1;   // (-1: the whole frame; n: no command after #n runs, and the screen shows #n's render target)
    int64_t hl = -1;     // (a draw drawn again in flat magenta over everything)
    std::vector<std::pair<int64_t, int64_t>> mute;   // (#a-#b: their draws and dispatches not run)
    int64_t sel = -1;    // (the command selected in the panel: follow shows what it writes)
    int32_t pin = -1;    // (the image the view shows, pinned: DlModel::images; -1: none)
    bool follow = false; // (no pin: the view shows the first image the selected command (else the step's) writes)
    int diff = 0;        // (1: the pixels the diff's command changed tinted, 2: the image before it; both copy the image
                         // as it was before that command: dlview_diff_at)
    int32_t px = -1, py = -1;   // (a pixel of the view's image whose last writer is looked for, pick: the request's number)
    uint32_t pick = 0;
};
/// The image the view shows (DlModel::images; -1: none): the pin, else with follow the first image the selected command,
/// else the step's command, writes
int32_t dlview_view_of(const DlModel& m, const DlCtl& c);
/// The command the diff is of: the step's; the whole frame: the view's image's last writer (-1: none)
int64_t dlview_diff_at(const DlModel& m, const DlCtl& c);
/// What the viewer made for the view: the image as it was before the diff's command (its own copy), and the pixel history
struct DlReport {
    VkImageView before = VK_NULL_HANDLE, before_stencil = VK_NULL_HANDLE;   // (sampled views: colour or depth, stencil)
    int32_t before_img = -1;   // (the image it is a copy of, and the command it is from before)
    int64_t before_at = -1;
    // (the present's replay drew the highlight into its images: the view then reads a copy of its image from a replay
    // without it, plain_img; -1 while there is none)
    bool highlighted = false;
    VkImageView plain = VK_NULL_HANDLE, plain_stencil = VK_NULL_HANDLE;
    int32_t plain_img = -1;
    uint32_t pick = 0;         // (the pixel history: the request it answers)
    int32_t pick_img = -1, pick_x = -1, pick_y = -1;
    int32_t found = -1;        // (the node of the last command that changed the pixel (an action, or a list not captured);
                               // -1: none up to the step)
    size_t probed = 0, of = 0; // (events tried, of the image's writers and the lists not captured up to the step)
    bool done = false;
};
/// The viewer holds its frame and draws it (the overlay is shown then)
bool dlview_frozen();
std::shared_ptr<const DlModel> dlview_model();
DlCtl dlview_ctl();
void dlview_set(const DlCtl& c);
DlReport dlview_report();
/// The viewer opened (it holds the next whole frame) or closed (the game goes on); its state after
bool dlview_toggle();
/// Opened or holding a frame
bool dlview_open();

}  // namespace hsd
