#include "guest/guest_Context.h"

#include <cstring>

#include "guest/guest_Memory.h"
#include "guest/guest_Thread.h"
#include "guest/hos_guest.h"
#include "guest_Image.h"

constinit thread_local HosCallSite hos_call_site{};

namespace guest {

namespace {

/// Whether a word is an address that a call of the game's returns to: it lies in the image, after a BL, a BLR or a BLRAA
bool IsReturnAddress(uint64_t word) {
    if (word < hos_image_base + 4 || word >= hos_image_end || (word & 3) != 0) return false;
    uint32_t call;
    std::memcpy(&call, reinterpret_cast<const uint8_t*>(hos_image_mem) + (word - 4 - hos_image_base), sizeof call);
    return (call & 0xFC000000) == 0x94000000 || (call & 0xFFFFFC1F) == 0xD63F0000 || (call & 0xFEFFF800) == 0xD63F0800;
}

}  // namespace

/// The frames are not chained: x29 is the caller's, which a call does not hand over. But each function stores its x30 beside
/// it as AAPCS64's frame record has them, 16 bytes aligned, and a word that passes IsReturnAddress there is almost surely one.
/// (One that a finished call left in a frame's unused part shows too)
int Thread::CopyCallFrames(uint64_t* pOut, int capacity) {
    constexpr uint64_t kMostScanned = 0x40000;   // (a stack's)
    int count = 0;
    for (const HosCallSite* pSite = &hos_call_site; pSite && count < capacity; pSite = pSite->outer) {
        if (pSite->lr != 0) pOut[count++] = pSite->lr;
        if (pSite->sp == 0) continue;
        const uint64_t end = pSite->top - pSite->sp > kMostScanned ? pSite->sp + kMostScanned : pSite->top;
        for (uint64_t at = (pSite->sp + 15) & ~uint64_t{15}; at + 16 <= end && count < capacity && GetMemory().Contains(at, 16); at += 16) {
            const uint64_t word = At<uint64_t>(at + 8);
            if (IsReturnAddress(word) && (count == 0 || pOut[count - 1] != word)) pOut[count++] = word;
        }
    }
    return count;
}

}  // namespace guest
