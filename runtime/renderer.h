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

/* ounce_RxBackend.cpp: the direct, typed Vulkan command-recording table (renderer/api/gpu_cmd_api.h) */
const GpuCmdApi *rx_cmd(void);

/* ounce_RenderLists.cpp: the kind of a recording BeginRecording begins */
void gpu_classify(Ctx *c, gpu_list_info *info);
void gpu_name_next_list(uint32_t kind, uint32_t load_kind);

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
