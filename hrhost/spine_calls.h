#pragma once

#include <cstdint>

namespace engine { struct Calls; }

namespace hrhost {
/// The same table, counting each call before it goes to the game
engine::Calls counted_calls(const engine::Calls& game);

enum class CallKind : int { Function, Virtual, System };
/// One call back into the game. name: a string that stays; code: where a virtual call leads, else 0
void CountCall(CallKind kind, const char* name, uint64_t code);
}  // namespace hrhost
