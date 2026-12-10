/* What the renderer calls in the game executable besides os.h's functions: the host's functions, declared here and
   defined in runtime/ and libs/. The renderer is linked statically into the executable, so these are plain calls. */
#ifndef OUNCE_RENDERER_HOST_H
#define OUNCE_RENDERER_HOST_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* The guest's memory and the host's ledger (runtime/hos_mem.c hos_mem_ledger): resident bytes by mincore, so the main memory
   line can split the process's anonymous pages into the guest's and the host's */
typedef struct hos_mem_figures {
    uint64_t ours;          /* the host ledger's sum (hos_ledger.h) */
    uint64_t handed_out;    /* address space handed to the guest: program, system region, heap, address regions */
    uint64_t pages;         /* pages AllocateMemoryPages / MapPhysicalMemory mapped (address regions, VAMM region) */
    uint64_t used_told;     /* the used memory the game is told (QueryMemoryInfo, svc GetInfo 7) */
    uint64_t total_told;    /* the total it is told */
    uint64_t res_program, res_system, res_heap, res_regions, res_vamm;   /* resident */
} hos_mem_figures;
/* The ledger's owners in MB into out, and the figures of the guest's memory */
size_t hos_mem_ledger(char *out, size_t cap, hos_mem_figures *f);

#ifdef __cplusplus
}
#endif
#endif
