#pragma once

#include <cstddef>

#include "host/host_Fault.h"

namespace host {

/// The mprotect page watch's place in the fault handling and the file reads (Linux). onFault is asked before every handler
/// of AddFaultHandler. beforeKernelWrite is called with a caller's buffer before the kernel writes into it (File::ReadAt,
/// and again after an EFAULT), as a kernel write into a write-protected page fails with EFAULT and raises no signal
using WatchFaultCallback = FaultAnswer (*)(const Fault& fault);
using KernelWriteCallback = void (*)(void* pBuffer, size_t size);

void SetWatchCallbacks(WatchFaultCallback onFault, KernelWriteCallback beforeKernelWrite);
/// Null: no such watch is in use
KernelWriteCallback GetKernelWriteCallback();

}  // namespace host
