// A block of the texture heap moved by its compaction (agl_HeapCompaction.cpp copies each block twice: into its work area
// and on to its new place). Most of the heap is never written, as the back end has the texels: a block's bytes are its
// header and zeros, and a plain copy of the zeros makes every page it writes resident, 2.1 GB after a few scene changes.
// The copy here gives the same bytes and writes only what is not zero
#include <algorithm>
#include <atomic>
#include <cstring>

#include "agl/agl_CompactibleHeap.h"
#include "engine/engine_Deviation.h"
#include "hos.h"
#include "nn/util/util_BitUtil.h"
#include "os.h"
#include "ounce/ounce_TextureStore.h"
#include "nn/gfx/gfx_Enum.h"
#include "vk_Storage.h"
#include "vk_address_map.h"

namespace ounce {

namespace {

std::atomic<s64> s_Blocks, s_Bytes, s_CopiedPages, s_LeftPages, s_ReleasedPages, s_ZeroedPages;

u64 GetPageSize() {
    static const u64 s_Size = os_page_size();
    return s_Size;
}

/// How much of the size bytes from p lies in p's page
u64 ClipToPage(const u8* p, u64 size) { return std::min(size, GetPageSize() - (reinterpret_cast<u64>(p) & (GetPageSize() - 1))); }

bool IsZero(const u8* p, u64 size) {
    constexpr u64 kStep = 64;
    static constexpr u8 s_Zeros[kStep] = {};
    for (; size >= kStep; p += kStep, size -= kStep) {
        if (std::memcmp(p, s_Zeros, kStep) != 0) return false;
    }
    return std::memcmp(p, s_Zeros, size) == 0;
}

/// Whether no memory is behind the bytes, a page's at most in length: they read zero, and are not read to find out
bool IsUnbacked(const u8* p, u64 size) {
    const u64 begin = nn::util::AlignDown(reinterpret_cast<u64>(p), GetPageSize());
    const u64 end = nn::util::AlignUp(reinterpret_cast<u64>(p) + size, GetPageSize());
    u8 pages[2] = {};
    if (os_mem_resident(reinterpret_cast<const void*>(begin), end - begin, pages) != 0) return false;
    return ((pages[0] | pages[1]) & 1u) == 0;
}

/// Whether the bytes read zero, no page without memory being read (that would map the zero page)
bool ReadsZero(const u8* p, u64 size) {
    while (size != 0) {
        const u64 part = ClipToPage(p, size);
        if (!IsUnbacked(p, part) && !IsZero(p, part)) return false;
        p += part;
        size -= part;
    }
    return true;
}

/// The part of one page of the destination made to read zero
void ClearPart(u8* pTo, u64 size) {
    if (IsUnbacked(pTo, size) || IsZero(pTo, size)) {
        ++s_LeftPages;
        return;
    }
    if (size == GetPageSize()) {
        hos_mem_discard(reinterpret_cast<u64>(pTo), size);
        ++s_ReleasedPages;
        return;
    }
    std::memset(pTo, 0, size);
    ++s_ZeroedPages;
}

}  // namespace

HeapCopyCounts GetHeapCopyCounts() {
    return {s_Blocks, s_Bytes, s_CopiedPages, s_LeftPages, s_ReleasedPages, s_ZeroedPages};
}

}  // namespace ounce

namespace agl {

using namespace ounce;

void CopyMovedBytes(u64 to, u64 from, u64 size) {
    if (size == 0) return;
    // DEVIATION(texture-storage-handed-over)
    OUNCE_DEVIATION(texture-storage-handed-over);
    vk::MoveStorage(vk::GetGpuAddress(to), vk::GetGpuAddress(from), size);
    ++s_Blocks;
    s_Bytes += static_cast<s64>(size);
    auto* pTo = reinterpret_cast<u8*>(to);
    const auto* pFrom = reinterpret_cast<const u8*>(from);
    if (to < from + size && from < to + size) {   // (the engine's blocks do not overlap; were they to, its copy's bytes)
        std::memmove(pTo, pFrom, size);
        return;
    }
    for (u64 left = size; left != 0;) {
        const u64 part = ClipToPage(pTo, left);
        if (ReadsZero(pFrom, part)) {
            ClearPart(pTo, part);
        } else {
            std::memcpy(pTo, pFrom, part);
            ++s_CopiedPages;
        }
        pTo += part;
        pFrom += part;
        left -= part;
    }
}

}  // namespace agl
