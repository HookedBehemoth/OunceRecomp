/* Direct mode's list classification (renderer.h): game patches name the kind of the next recording a thread begins
   (gpu_name_next_list, from an At row before BeginRecording); an unnamed recording is a PACKET list. */
#include "renderer.h"

static _Thread_local uint32_t tl_kind, tl_load_kind;   /* (tl_kind: GPU_LIST_* + 1, 0 none) */
void gpu_name_next_list(uint32_t kind, uint32_t load_kind) { tl_kind = kind + 1, tl_load_kind = load_kind; }
void gpu_classify(Ctx *c, gpu_list_info *info) {
    info->lr = c->x[30], info->fp = c->x[29];
    info->kind = tl_kind ? tl_kind - 1 : GPU_LIST_PACKET;
    if (info->kind == GPU_LIST_LOAD) info->load_kind = tl_load_kind;
    tl_kind = 0;
}
