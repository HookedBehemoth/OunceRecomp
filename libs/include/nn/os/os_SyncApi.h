#pragma once

#include <stdint.h>

/* What the C of the game's patches asks of nn::os: the objects are the game's (its addresses) */
#ifdef __cplusplus
extern "C" {
#endif

/* (games/oot/patches/scenario.cpp) */
void nn_os_mutex_lock(uint64_t mutex);
void nn_os_mutex_unlock(uint64_t mutex);

#ifdef __cplusplus
}
#endif
