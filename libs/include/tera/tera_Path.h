#pragma once

#include "nn/types.h"

namespace tera {

// A path in its plain form, with `separator` between its parts: names between '%' are dropped (they would be environment
// variables), both slashes become the separator, and "." and ".." are taken out where a part is before them. `lower`:
// capital letters become small ones.
void NormalizePath(char* out, s32 size, const char* path, char separator, bool lower);

}  // namespace tera
