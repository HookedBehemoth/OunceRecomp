#pragma once

#include "engine/engine_Boundary.h"

namespace game {

struct MovieModule;
struct NdveResource;

/// Whether the movie starts. It plays as it is decoded, without the game's enhancement network NDVE: a player that is given no
/// resource for it makes the plain renderer (docs/direct/movie-player.md), and this is the only way that one comes in
GUEST_WRAP() bool PlayMovie(MovieModule* pModule, const char* pPath, const NdveResource* pNdve,
                            engine::Original<bool(MovieModule*, const char*, const NdveResource*)> original);

}  // namespace game
