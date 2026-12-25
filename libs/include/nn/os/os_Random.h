#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::os {

/// The same bytes in every run, in the order they are asked for
GUEST_REPLACE_SDK(_ZN2nn2os19GenerateRandomBytesEPvm) void GenerateRandomBytes(u8* pOut, u64 size);

}  // namespace nn::os
