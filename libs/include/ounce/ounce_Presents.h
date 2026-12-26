// The window's turns, which nn::gfx::Window asks for: the frames' pace, and what ounce does at each present
#pragma once

namespace ounce {

/// Before a frame is drawn into a window texture, one of `active` by turns: waits until the display frees it. (Here, not in the
/// present: the game presents with locks held)
void WaitForWindowTexture(int active);
/// The vsyncs a frame is to be shown for
void SetPresentInterval(int vsyncs);
/// After each present, on its thread
void FinishPresent();

}  // namespace ounce
