#include "nn/os/os_Thread.h"

#include <sched.h>

namespace nn::os {

void YieldThread() { sched_yield(); }

}  // namespace nn::os
