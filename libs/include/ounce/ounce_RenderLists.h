#pragma once

#include <stdint.h>

#ifdef __cplusplus
#include "nn/types.h"
extern "C" {
#endif

void gpu_name_next_list(uint32_t kind, uint32_t load_kind);
void eng_jobs_set_view(uint64_t view);
uint64_t eng_jobs_current(uint64_t* view);
uint64_t eng_jobs_drawctx(void);
uint64_t eng_jobs_pass(void);
int game_job_list(uint64_t cmd, uint64_t* key, uint64_t* view);
int ounce_eng_jobs_active(void);
void ounce_eng_jobs_enter(uint64_t ctx, uint64_t drawctx, uint64_t key, uint64_t pass);
void ounce_eng_jobs_exit(void);

#ifdef __cplusplus
}

namespace ounce {

void NameLayerList();
void NameComputeList();
void NameGateList();
void NameImmediateList();
void NameHeadList();
void NameLoadList(u32 kind);
void NameJobList(const void* pKeyRecord);

}  // namespace ounce
#endif
