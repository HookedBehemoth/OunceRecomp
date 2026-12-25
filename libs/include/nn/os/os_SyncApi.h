#pragma once

#include <stdint.h>

/* What the C of the runtime and of the game's patches asks of nn::os: the objects are the game's (its addresses) */
#ifdef __cplusplus
extern "C" {
#endif

/* (runtime: the devices' system events) */
void hos_system_event_init(uint64_t event, int is_auto_clear);
void hos_system_event_signal(uint64_t event);

/* (games/oot/patches/oot_scenario.c) */
void nn_os_mutex_lock(uint64_t mutex);
void nn_os_mutex_unlock(uint64_t mutex);

#ifdef __cplusplus
}
#endif
