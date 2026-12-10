#include "game_movie.h"

namespace hrhost {

bool PlayMovie(MovieModule* pModule, const char* pPath, const NdveResource*,
               engine::Original<bool(MovieModule*, const char*, const NdveResource*)> original) {
    return original(pModule, pPath, nullptr);
}

}  // namespace hrhost
