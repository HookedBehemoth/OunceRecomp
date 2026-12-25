#pragma once

#include <cstddef>
#include <cstdint>

/// A line for the player over the game's picture, while something is wrong that the game does not show itself. One at a time
namespace host {

/// Stays until it is set again, or for `forNs` after it was first shown; "": none. UTF-8
void SetNotice(const char* pText, int64_t forNs = 0);
/// Only if it is one that begins like this
void ClearNotice(const char* pStart);
/// False: there is none
bool GetNotice(char* pOut, size_t capacity);

}  // namespace host
