#pragma once

#include <cstdint>

#include "guest/guest_Context.h"

namespace guest {

/// host::Fatal with the guest address the error belongs to, a caller's or an svc's, in place of the context's
[[noreturn]] void FatalAt(uint64_t address, const char* pFormat, ...) __attribute__((format(printf, 2, 3)));

}  // namespace guest
