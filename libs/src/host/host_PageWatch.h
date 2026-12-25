#pragma once

#include <cstddef>

namespace host {

/// The range was changed behind the page watch's back: the mprotect watch, when it is in use, takes its watched pages as
/// written. Linux
void NotePagesChanged(void* pAddress, size_t size);

}  // namespace host
