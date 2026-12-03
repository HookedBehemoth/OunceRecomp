#pragma once

namespace engine { struct Calls; }

namespace hrhost {
/// The same table, counting each call before it goes to the game
engine::Calls counted_calls(const engine::Calls& game);
}  // namespace hrhost
