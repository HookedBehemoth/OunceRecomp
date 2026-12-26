// debug.memlog: what the renderer holds, a line each 300 presents in gpu_memory.tsv in the run's folder, and
// each allocation in gpu_blocks.tsv.
#pragma once

#include <atomic>
#include <cstdint>

namespace vk {
struct Mem;   // (vk_account.h: an allocation)
}

namespace vk::memlog {

/// Counted where they change, whether the switch is on or not
struct Gauges {
    std::atomic<int64_t> shaderObjects{0}, shaderBytes{0};   // made since the start, by their driver binaries' sizes
    std::atomic<int64_t> arenaMost{0};                       // the most bytes of a slot's frame arena, since the last line
    std::atomic<int64_t> arenaUsed{0};                       // all the slots' together, since the last line
    std::atomic<int64_t> taskMost{0}, taskUsed{0};           // the most of a frame's task pool, and all frames' together
};
extern Gauges gauges;

/// A slot's use of its arena, or a frame's of its task pool, when it is empty again
void NoteUse(std::atomic<int64_t>& most, std::atomic<int64_t>& used, int64_t bytes);
/// An allocation in the allocator's blocks made (bytes > 0) or freed (< 0): a line in gpu_blocks.tsv, from which other ways to
/// place them can be tried without the game
void NoteBlockPiece(const Mem* piece, int owner, uint32_t type, int64_t bytes, uint64_t alignment);
/// Once a present
void Present(uint64_t number);

}  // namespace vk::memlog
