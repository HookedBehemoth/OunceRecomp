// The resource and work panel (F10, a window): drawn over the presented image, the game still running. It reads the
// counters the recording path already keeps. Nothing is sampled until it is open, beyond one relaxed flag.
#pragma once

namespace vk {

bool IsMonitorOpen();
/// The present's frame time, in milliseconds (0: the first)
void monitor_sample(float frameMs);
/// Dear ImGui is in a frame (overlay_draw)
void monitor_draw(int width, int height);

}  // namespace vk
