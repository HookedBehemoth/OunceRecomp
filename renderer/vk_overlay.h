// The display-list viewer's panel (docs/dlist.md): Dear ImGui (third_party/imgui) drawn over the presented image while
// the viewer holds a frame (vk_dlview.h), with the frame's tree, the step, the mutes and the highlight. Its input comes
// from the window's loop (vk_api.h renderer_overlay_event); nothing is made until the viewer first holds a frame.
#pragma once

#include "vk_internal.h"

namespace hsd {

/// (present_run, after the blit) the panel drawn into the presented image, which is in TRANSFER_DST layout before and
/// after (it needs COLOR_ATTACHMENT usage)
void overlay_draw(VkCommandBuffer cb, VkImage image, VkFormat format, VkExtent2D extent);
/// (present_run's images made again: a swapchain, a resized offscreen image; the device idle) their views dropped
void overlay_forget();

}  // namespace hsd
