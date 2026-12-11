#pragma once
// The game's movies as the host plays them: without the NDVE enhancement network. movie_module_play gets the movie's
// NDVE resource as its third argument and passes it to the player; with none the player builds its plain renderer, which
// draws the decoded picture's two planes as they are (docs/direct/movie-player.md). This wrap is the network's one
// way in: movie_player_renderer_init builds the NDVE renderer and network only for a player that holds a resource, and
// movie_module_play is the one caller of the store of it, so the game's NDVE code never runs
// (docs/graphics/seam/nvn-cuts.tsv)

#include "engine/engine_Boundary.h"

namespace hrhost {

/// the game's movie module (movie_module_play's object) and a movie's NDVE resource: only passed on
struct MovieModule;
struct NdveResource;

/// movie_module_play(module, path, ndve): the game's, without the NDVE resource; whether the movie starts
GUEST_WRAP(movie_module_play) bool PlayMovie(MovieModule* pModule, const char* pPath, const NdveResource* pNdve,
                                             engine::Original<bool(MovieModule*, const char*, const NdveResource*)> original);

}  // namespace hrhost
