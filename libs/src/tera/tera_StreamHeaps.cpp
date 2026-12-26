#include "sead/sead_Heap.h"
#include "tera/tera_System.h"

namespace tera {

bool StreamManager::FreeMemory(u64 address) {
    bool freed = false;
    nn::os::LockMutex(&heap_mutex);
    for (StreamHeaps* group : heaps) {
        if (!group->whole->IsInside(reinterpret_cast<const void*>(address))) continue;
        if (group->gpu->Contains(address)) {
            group->gpu->Free(address);
            freed = true;
        } else if (group->cpu->Contains(address)) {
            group->cpu->Free(address);
            freed = true;
        } else if (group->frame->HasAddress(address)) {
            group->frame->Free(address);
            freed = true;
        }
        break;
    }
    nn::os::UnlockMutex(&heap_mutex);
    return freed;
}

}  // namespace tera
