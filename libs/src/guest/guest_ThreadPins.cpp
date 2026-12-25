#include "guest_ThreadPins.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ounce/ounce_SettingKeys.h"

namespace guest {

namespace {

/// "<name part>=<value>,...": the first part that a thread's name holds wins; "*" is in every name
///   threads.pin    a CPU mask, in hex. (The castle's MainThread and ModuleSystem workers each on a physical core of their
///                  own, the rest elsewhere, was slower than Windows' own scheduling: 63-68 against 69-71 fps)
///   threads.prio   a host::ThreadPriority, -2 to 2. (MainThread, ModuleSystem workers and BaseProc executors above
///                  normal: no change at the castle)
class NameValues {
public:
    NameValues(const char* pText, int base) {
        while (*pText && m_Count < kCapacity) {
            const size_t length = std::strcspn(pText, ",");
            const char* pValue = static_cast<const char*>(std::memchr(pText, '=', length));
            if (!pValue) break;
            Entry& entry = m_Entries[m_Count++];
            std::snprintf(entry.part, sizeof(entry.part), "%.*s", static_cast<int>(pValue - pText), pText);
            entry.value = std::strtoll(pValue + 1, nullptr, base);
            pText += length;
            if (*pText) ++pText;
        }
    }

    const long long* Find(const char* pName) const {
        for (int i = 0; i < m_Count; ++i) {
            if (std::strcmp(m_Entries[i].part, "*") == 0 || std::strstr(pName, m_Entries[i].part)) return &m_Entries[i].value;
        }
        return nullptr;
    }

private:
    static constexpr int kCapacity = 24;
    struct Entry {
        char part[40];
        long long value;
    };
    Entry m_Entries[kCapacity];
    int m_Count = 0;
};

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
    static const NameValues s_Pins(host::GetSettings().Get(ounce::setting::PIN), 16);
    static const NameValues s_Priorities(host::GetSettings().Get(ounce::setting::PRIO), 10);
    if (s_Reserved != 0) {
        const uint64_t others = host::GetProcessAffinity() & ~s_Reserved;
        if (others != 0) thread.SetAffinity(others);
    }
    if (const long long* pMask = s_Pins.Find(pName); pMask && *pMask != 0) thread.SetAffinity(static_cast<uint64_t>(*pMask));
    const long long* pPriority = s_Priorities.Find(pName);
    if (pPriority && *pPriority >= -2 && *pPriority <= 2) {
        thread.SetPriority(static_cast<host::ThreadPriority>(*pPriority));
    } else if (std::strstr(pName, "OptimizeChange")) {
        // OoT's OptimizeChangeBank (guest priority 27, a background thread) walks every placed object of the area by name,
        // again and again (Kokiri: some 344 names, 250k lookups a second). On the console it only gets the time nothing more
        // important wants; at the PC's normal priority it took the renderer's and the driver's cores and the frame waited
        // (Kokiri, RX 6600 and 5600G: 17-20 fps; lowest: 21-28)
        thread.SetPriority(host::ThreadPriority::Lowest);
    }
}

}  // namespace guest
