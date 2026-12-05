#pragma once

#include <stdint.h>

#ifdef __cplusplus
#include "nn/types.h"
extern "C" {
#endif

typedef struct OunceTexturePlace {
    uint64_t lr;
    const char* name;
} OunceTexturePlace;

void ounce_set_texture_places(const OunceTexturePlace* places, uint32_t count);
void* ounce_dta_alloc(void* dta, void* holder, const void* desc, uint32_t flags, uint64_t caller);
int dta_allocating(void);

#ifdef __cplusplus
}

namespace ounce {

void* DtaAllocAt(u32 place, void* pAllocator, void* pHolder, const void* pDesc, u32 flags);

}  // namespace ounce
#endif
