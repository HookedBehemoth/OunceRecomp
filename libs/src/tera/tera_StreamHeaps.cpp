#include "tera/tera_System.h"

namespace tera {

System* System::s_pInstance = nullptr;

bool StreamManager::FreeMemory(u64 address) {
    bool freed = false;
    nn::os::LockMutex(&heap_mutex);
    for (StreamHeaps* group : heaps) {
        if (!group->whole->Contains(address)) continue;
        if (group->gpu->HasBlockAt(address)) {
            group->gpu->Free(address);
            freed = true;
        } else if (group->cpu->HasBlockAt(address)) {
            group->cpu->Free(address);
            freed = true;
        } else if (group->frame->HasAddress(address)) {
            group->frame->FreeBlock(address);
            freed = true;
        }
        break;
    }
    nn::os::UnlockMutex(&heap_mutex);
    return freed;
}

}  // namespace tera
