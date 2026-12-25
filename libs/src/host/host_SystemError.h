#pragma once

#include "host/host_Error.h"

namespace host {

/// The system's error number (errno; Windows: GetLastError's) as an Error, and the last call's
Error ToError(unsigned long systemError);
Error GetLastSystemError();

}  // namespace host
