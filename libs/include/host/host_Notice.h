#pragma once

#include <cstddef>

/// A line for the player over the game's picture, while something is wrong that the game does not show itself. One at a time
namespace host {

/// Stays until it is set again; "": none. UTF-8
void SetNotice(const char* pText);
/// False: there is none
bool GetNotice(char* pOut, size_t capacity);

}  // namespace host
