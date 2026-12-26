// debug.memlog: what the renderer holds, a line each 300 presents in gpu_memory.tsv in the run's folder.
#pragma once

#include <atomic>
#include <cstdint>

namespace vk::memlog {

/// Counted where they change, whether the switch is on or not
struct Gauges {
    std::atomic<int64_t> shaderObjects{0}, shaderBytes{0};   // made since the start, by their driver binaries' sizes
    std::atomic<int64_t> arenaMost{0};                       // the most bytes of a slot's frame arena, since the last line
    std::atomic<int64_t> arenaUsed{0};                       // all the slots' together, since the last line
    std::atomic<int64_t> taskMost{0}, taskUsed{0};           // the same of the task pools
};
extern Gauges gauges;

/// A slot's use of its arena or its task pool, at its reset
void NoteUse(std::atomic<int64_t>& most, std::atomic<int64_t>& used, int64_t bytes);
/// Once a present
void Present(uint64_t number);

}  // namespace vk::memlog
