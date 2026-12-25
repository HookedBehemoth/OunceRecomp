#include "host/host_PageWatch.h"

#include <iterator>
#include <vector>

#include "host/host_Mutex.h"
#include "host_Windows.h"

// MEM_WRITE_WATCH. GetWriteWatch and ResetWriteWatch take a range inside one allocation and fail otherwise. A look's range
// may span several watched ranges, the gaps between them and several allocations, so the watched ranges are kept here, split
// where an allocation ends, and a look asks the system about the pieces it overlaps only.
namespace host {

namespace {

constexpr size_t kPageSize = 4096;

/// [begin, end) inside one allocation
struct Piece {
    uintptr_t begin;
    uintptr_t end;
};

constinit Mutex s_Mutex;
std::vector<Piece> s_Pieces;   ///< by address; they never overlap

/// The first piece that ends above the address
size_t FindFirst(uintptr_t address) {
    size_t low = 0, high = s_Pieces.size();
    while (low < high) {
        const size_t middle = low + (high - low) / 2;
        if (s_Pieces[middle].end > address) {
            high = middle;
        } else {
            low = middle + 1;
        }
    }
    return low;
}

/// The part of a piece inside [begin, end)
Piece Clip(const Piece& piece, uintptr_t begin, uintptr_t end) {
    return {piece.begin > begin ? piece.begin : begin, piece.end < end ? piece.end : end};
}

bool Reset(const Piece& piece) { return ResetWriteWatch(reinterpret_cast<void*>(piece.begin), piece.end - piece.begin) == 0; }

bool Query(uintptr_t address, MEMORY_BASIC_INFORMATION* pInfo) {
    return VirtualQuery(reinterpret_cast<void*>(address), pInfo, sizeof(*pInfo)) != 0 && pInfo->State != MEM_FREE;
}

bool IsPageRange(void* pAddress, size_t size) {
    const uintptr_t address = reinterpret_cast<uintptr_t>(pAddress);
    return address != 0 && size != 0 && ((address | size) & (kPageSize - 1)) == 0;
}

}  // namespace

Error WatchPages(void* pAddress, size_t size) {
    const uintptr_t begin = reinterpret_cast<uintptr_t>(pAddress), end = begin + size;
    if (!IsPageRange(pAddress, size) || end < begin) return Error::Invalid;
    const ScopedLock lock(s_Mutex);
    const size_t at = FindFirst(begin);
    if (at < s_Pieces.size() && s_Pieces[at].begin < end) return Error::Invalid;   // (overlaps a watched range)
    std::vector<Piece> added;
    for (uintptr_t address = begin; address < end;) {
        MEMORY_BASIC_INFORMATION info;
        if (!Query(address, &info)) return Error::Invalid;
        const void* pAllocation = info.AllocationBase;
        Piece piece{address, reinterpret_cast<uintptr_t>(info.BaseAddress) + info.RegionSize};
        while (piece.end < end && Query(piece.end, &info) && info.AllocationBase == pAllocation) {
            piece.end = reinterpret_cast<uintptr_t>(info.BaseAddress) + info.RegionSize;
        }
        piece = Clip(piece, begin, end);
        if (!Reset(piece)) return Error::Failed;   // (reserved without MEM_WRITE_WATCH)
        added.push_back(piece);
        address = piece.end;
    }
    s_Pieces.insert(s_Pieces.begin() + static_cast<ptrdiff_t>(at), added.begin(), added.end());
    return Error::None;
}

/// (the allocation keeps watching its writes; nothing asks any more)
Error UnwatchPages(void* pAddress, size_t size) {
    if (!IsPageRange(pAddress, size)) return Error::Invalid;
    const uintptr_t begin = reinterpret_cast<uintptr_t>(pAddress), end = begin + size;
    const ScopedLock lock(s_Mutex);
    const size_t first = FindFirst(begin);
    size_t last = first;
    while (last < s_Pieces.size() && s_Pieces[last].begin >= begin && s_Pieces[last].end <= end) ++last;
    if (last == first) return Error::Invalid;
    s_Pieces.erase(s_Pieces.begin() + static_cast<ptrdiff_t>(first), s_Pieces.begin() + static_cast<ptrdiff_t>(last));
    return Error::None;
}

// First every piece is read, without resetting, in windows of at most kWindow pages, so that one GetWriteWatch call returns
// all of a window's written pages, until `runs` is full; then the reported pages alone are reset. A write between the two is
// not lost: the caller copies the pages after this returns. A page not reported keeps its mark. An error only when a read
// was refused, and then nothing has been reset; a refused reset only reports those pages again
int64_t TakeWrittenPages(void* pAddress, size_t size, std::span<PageRun> runs) {
    if (!IsPageRange(pAddress, size) || runs.empty()) return static_cast<int64_t>(Error::Invalid);
    constexpr size_t kWindow = 256;
    void* written[kWindow];
    const uintptr_t begin = reinterpret_cast<uintptr_t>(pAddress), end = begin + size;
    size_t count = 0;
    bool isFull = false;
    const ScopedLock lock(s_Mutex);
    const size_t first = FindFirst(begin);
    for (size_t i = first; !isFull && i < s_Pieces.size() && s_Pieces[i].begin < end; ++i) {
        const Piece piece = Clip(s_Pieces[i], begin, end);
        for (uintptr_t at = piece.begin; !isFull && at < piece.end;) {
            const size_t window = piece.end - at < kWindow * kPageSize ? piece.end - at : kWindow * kPageSize;
            ULONG_PTR found = kWindow;
            DWORD unit = 0;
            if (GetWriteWatch(0, reinterpret_cast<void*>(at), window, written, &found, &unit) != 0 || unit == 0) {
                return static_cast<int64_t>(Error::Failed);
            }
            for (ULONG_PTR k = 0; k < found && !isFull; ++k) {
                const uint64_t page = reinterpret_cast<uintptr_t>(written[k]) - begin;
                if (count != 0 && runs[count - 1].end == page) {
                    runs[count - 1].end = page + unit;
                } else if (count < runs.size()) {
                    runs[count++] = {page, page + unit};
                } else {
                    isFull = true;
                }
            }
            at += window;
        }
    }
    size_t i = first;
    for (const PageRun& run : runs.first(count)) {   // (runs and pieces both ascend)
        const uintptr_t runBegin = begin + run.begin, runEnd = begin + run.end;
        while (i < s_Pieces.size() && s_Pieces[i].end <= runBegin) ++i;
        for (size_t k = i; k < s_Pieces.size() && s_Pieces[k].begin < runEnd; ++k) (void)Reset(Clip(s_Pieces[k], runBegin, runEnd));
    }
    return static_cast<int64_t>(count);
}

Error UseFallbackPageWatch(size_t /*writablePages*/) { return Error::Invalid; }   // (MEM_WRITE_WATCH is the only watch)

}  // namespace host
