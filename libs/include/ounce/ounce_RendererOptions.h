#pragma once

namespace ounce {

/// The settings the renderer takes while the game runs (vk::PictureOptions), handed to it as they are now. Whoever writes
/// one of them calls this after
void UpdatePictureOptions();
/// The renderer, started with the settings as they are: into the window, or without one
void StartRenderer(bool isWindow);

}  // namespace ounce
