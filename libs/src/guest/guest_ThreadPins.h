#pragma once

#include <cstdint>
#include <span>

#include "host/host_Thread.h"

namespace guest {

/// The PC's thread that runs a guest thread of that name gets its CPUs and its priority: not the reserved core
void PinThread(host::Thread& thread, const char* pName);

}  // namespace guest
