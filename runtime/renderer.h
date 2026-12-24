/* The direct back end's list calls on the host's side (renderer/api/vk_list_api.h + renderer/api/gpu_cmd_api.h). */
#ifndef OUNCE_HOST_DIRECT_H
#define OUNCE_HOST_DIRECT_H
#include <stdint.h>
#include "hos.h"
#include "vk_list_api.h"
#include "gpu_cmd_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/* nvn_native.c: the back end's open list of a guest command buffer */
void *cmd_list(uint64_t cmd);
/* texwatch.c */
int texwatch_on(void);
void texwatch_created(const void *nvn_texture, uint64_t init_lr);
void texwatch_released(const void *nvn_texture);
void texwatch_kernel_write(uint64_t guest, uint64_t n, const char *what);
void texwatch_frame(void);
void texwatch_root_set(const char *name, uint64_t value);

#ifdef __cplusplus
}
#endif
#endif
