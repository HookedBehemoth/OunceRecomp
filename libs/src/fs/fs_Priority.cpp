#include "nn/fs/fs_Priority.h"

namespace nn::fs {

// The host reads every file at one priority (as the runtime's own SetPriorityOnCurrentThread for the game's calls)
void SetPriorityOnCurrentThread(Priority) {}   // DEVIATION(fs-priority-ignored)

}  // namespace nn::fs
