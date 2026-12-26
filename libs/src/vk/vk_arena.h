// The frame arena: what the CPU writes for one frame's draws (address tables, driver banks, task headers). A command slot
// (vk_cmd.h) takes pages of blocks that all slots share, cuts its pieces from them, and gives them back at its reset.
#pragma once

#include <cstdint>

#include <vulkan/vulkan.h>

namespace vk {

struct Arena;
struct ArenaPiece {
    uint8_t* map;
    VkDeviceAddress address;
    VkBuffer buffer;
    VkDeviceSize offset;   // in the buffer
};
/// The most bytes of one piece
constexpr uint32_t kArenaMost = 4u << 20;

/// Bytes at a multiple of 64, from the arena that pArena points to (made the first time). The slot's recording thread
ArenaPiece arena_take(Arena*& pArena, uint32_t bytes);
/// The GPU is past the slot's last use: its pages are the other slots' to take. Null: a slot that took none
void arena_reset(Arena* pArena);

}  // namespace vk
