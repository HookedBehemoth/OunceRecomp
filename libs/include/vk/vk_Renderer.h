// The renderer's start and what the host asks of it as a whole (libs/src/vk/vk_main.cpp, vk_present.cpp). What it is to do is in
// vk_Options.h, which is set before
#pragma once

#include <string>

#include "nn/types.h"

namespace vk {

/// The device. A PC that lacks something ends the process with what it is (vk_needs.h)
void CreateDevice();
/// Then the presents' target: the window (host::media::GetWindow), or an image of its own
void StartPresents(bool isWindow);
/// The window's new size: the next present takes it
void ResizePresents(s32 width, s32 height);
/// From the next present on the shots count (vk_Options.h's ShotOrigin)
void SetShotsAnchor();
/// The next present's picture under the name (ShotOptions)
void TakeShot(std::string name);
/// The player is in play for the first time: debug.dlist's @k counts from here in a run whose shots have no scenario's anchor
void SetFirstInPlay();

/// The game's --precompile: the device, then the shader pack's programs into the caches. The process's exit code
int PrecompileShaders();

struct RendererCounts {
    s64 draws;        ///< recorded since the start
    s64 shaderJobs;         ///< waiting or at work
    s64 neededShaderJobs;   ///< those that something drawn waits for
};
RendererCounts GetRendererCounts();
/// Until no shader job is waiting or at work; false: some are still, after the time
bool WaitShaderJobs(s64 timeoutNs);

/// In bytes, as of the last present; -1: not known yet
struct VideoMemoryUse {
    s64 textures;   ///< the store's images, less those that wait for their end
    s64 heap;       ///< the card's memory
    s64 process;    ///< what this process uses of it
    s64 free;       ///< as the driver sees it, other processes counted
    s64 room;       ///< free in the blocks that we have from it
};
VideoMemoryUse GetVideoMemoryUse();

}  // namespace vk
