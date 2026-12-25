#pragma once

#include <cstdint>

namespace ounce {

/// The presents so far: the time that runs are compared by
int64_t GetPresentNumber();
/// The Presentation Thread, once the present's own work is done (ounce_Presents.cpp). The new number
int64_t AddPresent();

}  // namespace ounce
