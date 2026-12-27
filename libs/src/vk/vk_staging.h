// Memory that the CPU writes for one copy on the GPU: texels on their way to an image, a pool's bytes to its buffer. Every
// thread takes it from the same blocks, one after another; a block is used again once the GPU has done every copy out of it.
#pragma once

#include <cstdint>

#include <vulkan/vulkan.h>

namespace vk {

struct StagingBlock;
/// A piece of a block: the copy's source buffer, where in it, and where the CPU writes
struct Staging {
    StagingBlock* block = nullptr;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize offset = 0;
    uint8_t* map = nullptr;
};

/// Waits for the GPU where the blocks are full, before a take that would make another: the kernel takes milliseconds for one.
/// For a thread that no submission waits for
void staging_wait(uint64_t bytes);
/// Room for bytes, at an offset that every texel format's copies allow. Any thread
Staging staging_take(uint64_t bytes);
/// The CPU has written the piece: before the submission that copies it
void staging_written(const Staging& s);
/// The submission that copies it was given the timeline value
void staging_sent(const Staging& s, uint64_t value);

}  // namespace vk
