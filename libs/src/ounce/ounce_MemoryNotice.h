#pragma once

#include <cstdint>
#include <string>

namespace ounce {

/// The game needs about 10 GB of memory and swap together: a PC with 8 GB of memory and no swap closed it before the title without
/// a word. What to say to a player whose PC has less; empty: it has enough
std::string GetMemoryNotice(uint64_t memoryMb, uint64_t swapMb);
/// To the log at each start, and below that in a dialog too, but for a run without a window. The game starts anyway
void ShowMemoryNotice();

}  // namespace ounce
