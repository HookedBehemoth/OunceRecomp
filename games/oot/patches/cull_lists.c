/* Game patch: the CPU-built indirect mesh records of OoT's culling object b in Vulkan's layout. NVN reads an indirect
   mesh-draw record as {count, first}, Vulkan as {x, y, z} (docs/direct/task-mesh.md): actor_records_read_b's own records
   (CPU data) get y = z = 1 where the game leaves both 0. The GPU culling lists' resets are libs'
   (gsys::FoliageMeshObjects::ResetLists, DEVIATION(cull-list-vulkan-records)). */
#include <stddef.h>
#include "patches.h"
#include "os.h"

typedef struct { uint32_t w[4]; } Record;

static void *at(uint64_t a, uint64_t size) {
    if (!hos_guest_range(a, size)) hos_fatal_lr(0, "culling lists: 0x%llx outside guest memory", (unsigned long long)a);
    return GP(a);
}

/* actor_records_read_b (object b's CPU-built indirect mesh records, in f_80c5f870's pool), after its three records
   {0, n, n, 0} (x8 the first): n = 0 becomes 1, Vulkan's y and z */
PATCH_AT(0x82c1d4c8, word(0xb9402a68), before, none, cull_lists_cpu_records, as(x8, rec)) {
    for (int i = 0; i < 3; i++) {
        Record *r = at(rec + (uint64_t)i * sizeof(Record), sizeof(Record));
        if (!r->w[1] && !r->w[2]) r->w[1] = r->w[2] = 1;
    }
}
