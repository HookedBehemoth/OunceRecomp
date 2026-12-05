#pragma once

#include <stdint.h>

#ifdef __cplusplus
#include "nn/types.h"
extern "C" {
#endif

int passes_recorder(uint64_t key);
void passes_log(double frames);
void ounce_passes_inline_job(uint64_t key, uint64_t drawctx);
void ounce_passes_inline_key(uint64_t key_copy, uint64_t drawctx);

#ifdef __cplusplus
}

namespace ounce {

void InlinePassNote(const void* pKey, void* pHolder, u32 isViewPass);

}  // namespace ounce
#endif
