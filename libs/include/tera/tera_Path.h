#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "sead/sead_SafeString.h"

namespace tera {

// A path in its plain form, with `separator` between its parts: names between '%' are dropped (they would be environment
// variables), both slashes become the separator, and "." and ".." are taken out where a part is before them. `lower`:
// capital letters become small ones.
void NormalizePath(char* out, s32 size, const char* path, char separator, bool lower);
// Makes the folders of a path on the system's device. False when it cannot. The engine's.
GUEST_CALL() bool PrepareFolder(const sead::SafeString& path);

}  // namespace tera
