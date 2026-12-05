#pragma once

#include <stdint.h>

#ifdef __cplusplus
#include "nn/types.h"
extern "C" {
#endif

uint32_t hos_frame_whole_of(uint64_t at, float amount);

#ifdef __cplusplus
}

namespace ounce {

u32 WholeFrames(const void* pCounter, f32 frames);

}  // namespace ounce
#endif
