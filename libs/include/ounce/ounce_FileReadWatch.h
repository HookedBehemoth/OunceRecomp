#pragma once

#include <cstdint>

namespace ounce {

/// Around a file's read into the game's memory: the kernel does not fault on a page that debug.watch or debug.texwatch has
/// made read-only, its read fails. The pages are writable in between
void BeginWatchedRead(uint64_t address, uint64_t size, const char* pPath);
void EndWatchedRead();

}  // namespace ounce
