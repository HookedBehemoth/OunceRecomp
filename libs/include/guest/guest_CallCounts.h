#pragma once

#include <cstdint>

/// How many calls the frame still makes back into the game, by function: what is left to port. Counted over 200 presents and
/// logged at present 800 and every 600 after it (docs/graphics/seam/frame-spine.md)
namespace guest {

enum class CallKind : int { Function, Virtual, System };
/// One such call. `pName` stays; `code`: where a virtual call leads, else 0
void CountCall(CallKind kind, const char* pName, uint64_t code);
/// Each present
void CountCallsAtPresent(int64_t present);

}  // namespace guest
