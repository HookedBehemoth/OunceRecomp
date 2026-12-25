#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "host/host_Error.h"

/// Which pages of a watched range were written since the last look. Linux: userfaultfd's asynchronous write protection, or
/// where the kernel refuses it mprotect and write faults; Windows: MEM_WRITE_WATCH.
namespace host {

/// Bytes [begin, end) from the watched range's start
struct PageRun {
    uint64_t begin;
    uint64_t end;
};

/// A page-aligned range inside a mapping, all of it clean at first
Error WatchPages(void* pAddress, size_t size);
Error UnwatchPages(void* pAddress, size_t size);
/// The runs of written pages, in order, which are clean again after it; a full `runs` leaves the rest for the next call.
/// How many, or an Error below 0
int64_t TakeWrittenPages(void* pAddress, size_t size, std::span<PageRun> runs);
/// For a test, before the first WatchPages: the mprotect watch. `writablePages` when not 0: how many pages may be writable
/// before a fault opens a block of 64. Error::Invalid once the watch is in use, or where there is no such watch
Error UseFallbackPageWatch(size_t writablePages);

}  // namespace host
