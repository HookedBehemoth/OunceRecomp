#include "guest_ThreadPins.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace guest {

namespace {

/// The last physical core (its logical processors), kept for the renderer's replay thread; the game's threads run on the
/// others. The replay is on the frame's critical path, and on a core shared with game threads it ran about 1.7 times slower
/// than alone. Only on machines with 8 or more logical processors; 0: none
uint64_t ReadReservedCpus() {
    uint64_t cores[64];
    const int count = std::min(host::GetCoreMasks(cores, 64), 64);
    int processors = 0;
    uint64_t last = 0;
    for (int i = 0; i < count; ++i) {
        processors += std::popcount(cores[i]);
        last = std::max(last, cores[i]);
    }
    return processors >= 8 ? last : 0;
}

}  // namespace

void PinThread(host::Thread& thread, const char* pName) {
    static const uint64_t s_Reserved = ReadReservedCpus();
    if (s_Reserved != 0) {
        const uint64_t others = host::GetProcessAffinity() & ~s_Reserved;
        if (others != 0) thread.SetAffinity(others);
    }
    if (std::strstr(pName, "OptimizeChange")) {
        // OoT's OptimizeChangeBank (guest priority 27, a background thread) walks every placed object of the area by name,
        // again and again (Kokiri: some 344 names, 250k lookups a second). On the console it only gets the time nothing more
        // important wants; at the PC's normal priority it took the renderer's and the driver's cores and the frame waited
        // (Kokiri, RX 6600 and 5600G: 17-20 fps; lowest: 21-28)
        thread.SetPriority(host::ThreadPriority::Lowest);
    }
}

}  // namespace guest
