#pragma once

#include <cstdint>

namespace hrhost {
enum class CallKind : int { Function, Virtual, System };
/// One call back into the game. name: a string that stays; code: where a virtual call leads, else 0
void CountCall(CallKind kind, const char* name, uint64_t code);
}  // namespace hrhost
