#pragma once

namespace guest::detail {

/// A test's, else null: called by the thread that starts another, once the PC's thread runs and before its Thread has it
extern void (*g_pOnHostThreadMade)();

}  // namespace guest::detail
