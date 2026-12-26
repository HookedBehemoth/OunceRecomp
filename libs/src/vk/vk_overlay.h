// The display-list viewer's panel (docs/dlist.md): Dear ImGui (third_party/imgui) drawn over the presented image while
// the viewer holds a frame (vk_dlview.h), with the frame's tree, the step, the mutes and the highlight. Its input comes
// from the window's loop (vk::SendViewerEvent); nothing is made until the viewer first holds a frame
// or the resource panel is open (F10, vk_monitor.h)
// or the host has a line for the player (host_Notice.h), which is drawn here too.
#pragma once

#include "vk_internal.h"

namespace vk {

/// The viewer holds a frame, or the host has a line for the player
bool overlay_wanted();
/// (present_run, after the blit) the panel and the line drawn into the presented image, which is in TRANSFER_DST layout before and
/// after (it needs COLOR_ATTACHMENT usage); slot: the present's frame (0..2), whose fence has passed: the view's readout
/// and descriptors of the present three before it are free
void overlay_draw(VkCommandBuffer cb, VkImage image, VkFormat format, VkExtent2D extent, uint32_t slot);
/// (present_run's images made again: a swapchain, a resized offscreen image; the device idle) their views dropped
void overlay_forget();
/// (the viewer closing; the device idle) the view's images freed and the frame's tree let go
void overlay_close();

}  // namespace vk
