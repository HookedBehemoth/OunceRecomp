// The display-list viewer (libs/src/vk/vk_dlview.h, docs/dlist.md): while it is open it holds the next whole frame, and the window's mouse
// and keys go to its panel
#pragma once

namespace host::media {
struct PanelEvent;
}  // namespace host::media

namespace vk {

void ToggleViewer();
bool IsViewerOpen();
/// F10: the resource and work panel. The game keeps running
void ToggleMonitor();
void SendViewerEvent(const host::media::PanelEvent& event);

}  // namespace vk
