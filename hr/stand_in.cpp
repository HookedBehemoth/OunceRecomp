#include "stand_in.h"

#include <cstdio>
#include <cstdlib>

namespace hr {
void stand_in_reached(const char* function) {
    std::fprintf(stderr, "frame spine: ERROR: translated code called hr's stand-in %s: this function is not ported\n", function);
    std::fflush(stderr);
    std::abort();
}
}  // namespace hr
