#pragma once

namespace guest::detail {

/// At a thread's end: the stacks that Call has kept for the calling thread, a megabyte each, are given back
void FreeCallStacks();

}  // namespace guest::detail
