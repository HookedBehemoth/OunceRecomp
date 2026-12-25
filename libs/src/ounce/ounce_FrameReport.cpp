#include "ounce_FrameReport.h"

#include <algorithm>
#include <cstring>
#include <iterator>

#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "host/host_Thread.h"
#include "host/media/host_Window.h"
#include "ounce/ounce_SettingKeys.h"

namespace ounce {

namespace {

constexpr int64_t kSecond = 1000000000;

/// The CPU time of the process's threads by group: a thread's name without its trailing digits
class CpuGroups {
public:
    struct Group {
        char name[20];
        int64_t ns;
    };

    static CpuGroups Read() {
        CpuGroups groups;
        host::VisitThreads([](void* pGroups, const host::ThreadUse& use) { static_cast<CpuGroups*>(pGroups)->Add(use); }, &groups);
        return groups;
    }
    Group* begin() { return m_Groups; }
    Group* end() { return m_Groups + m_Count; }
    Group* Find(const char* pName) {
        Group* pGroup = std::ranges::find_if(*this, [&](const Group& group) { return std::strcmp(group.name, pName) == 0; });
        return pGroup != end() ? pGroup : nullptr;
    }

private:
    void Add(const host::ThreadUse& use) {
        char name[sizeof(Group::name)];
        std::snprintf(name, sizeof(name), "%s", use.pName);
        for (size_t length = std::strlen(name); length != 0 && std::strchr("0123456789 _-", name[length - 1]); --length) name[length - 1] = 0;
        Group* pGroup = Find(name);
        if (!pGroup) {
            if (m_Count == static_cast<int>(std::size(m_Groups))) return;
            pGroup = &m_Groups[m_Count++];
            std::memcpy(pGroup->name, name, sizeof(name));
            pGroup->ns = 0;
        }
        pGroup->ns += use.cpuNs;
    }

    Group m_Groups[64];
    int m_Count = 0;
};

/// "cpu: <n> presents: <x> ms a frame in all; by thread group: <name> <ms>, ...": the busiest ten and the renderer's sender
/// (ounce test's frame cost reads it)
void ReportCpu(int64_t present, int frames) {
    static CpuGroups s_Before;
    const CpuGroups now = CpuGroups::Read();
    CpuGroups used = now;
    int64_t all = 0;
    for (CpuGroups::Group& group : used) {
        if (const CpuGroups::Group* pBefore = s_Before.Find(group.name)) group.ns = std::max<int64_t>(group.ns - pBefore->ns, 0);
        all += group.ns;
    }
    s_Before = now;
    std::stable_sort(used.begin(), used.end(), [](const auto& a, const auto& b) { return a.ns > b.ns; });
    char line[1024] = "";
    size_t length = 0;
    int shown = 0;
    for (const CpuGroups::Group& group : used) {
        const bool isListed = shown < 10 && group.ns > 0;
        if ((!isListed && std::strcmp(group.name, "direct sender") != 0) || length >= sizeof(line)) continue;
        length += static_cast<size_t>(std::snprintf(line + length, sizeof(line) - length, "%s %s %.2f", length != 0 ? "," : "", group.name,
                                                    static_cast<double>(group.ns) / 1e6 / frames));
        ++shown;
    }
    host::Log("cpu: %lld presents: %.2f ms a frame in all; by thread group:%s", static_cast<long long>(present), static_cast<double>(all) / 1e6 / frames,
              shown != 0 ? line : " none");
}

/// How far apart the presents of the last seconds came, in buckets: which frames missed their vsync
class IntervalReport {
public:
    void Add(int64_t present, int64_t nowNs, const FramePace& pace) {
        if (m_LastNs != 0) {
            const auto isBelow = [interval = nowNs - m_LastNs](int64_t limit) { return interval < limit; };
            ++m_Counts[std::ranges::find_if(kLimits, isBelow) - std::begin(kLimits)];
        }
        m_LastNs = nowNs;
        if (m_StartNs == 0) m_StartNs = nowNs;
        ++m_Frames;
        if (nowNs - m_StartNs < 5 * kSecond) return;
        const double seconds = static_cast<double>(nowNs - m_StartNs) / 1e9;
        const host::Settings& settings = host::GetSettings();
        if (settings.Get(setting::DBG_LOGVI) || settings.Get(setting::DBG_LOGALL)) {
            host::Log("vi: %lld frames presented (%.1f fps over the last %.1f s, interval %d)", static_cast<long long>(present), m_Frames / seconds, seconds,
                      pace.interval);
        }
        // (shown faster than what they are paced to, the frames are as fast as the PC makes them)
        host::Log("vi: present intervals: <15.5 ms %d, 15.5-17.8 %d, 17.8-22 %d, 22-30 %d, 30-40 %d, over 40 %d; paced to %.1f fps "
                  "(cap %d, display %.2f Hz, the game asks %d)",
                  m_Counts[0], m_Counts[1], m_Counts[2], m_Counts[3], m_Counts[4], m_Counts[5], 1e9 / static_cast<double>(pace.periodNs), pace.cap,
                  host::media::GetWindow().GetRefreshMhz() / 1000.0, pace.gameRate);
        std::ranges::fill(m_Counts, 0);
        m_StartNs = nowNs;
        m_Frames = 0;
    }

private:
    static constexpr int64_t kLimits[] = {15500000, 17800000, 22000000, 30000000, 40000000};

    int m_Counts[std::size(kLimits) + 1]{};
    int m_Frames = 0;
    int64_t m_StartNs = 0, m_LastNs = 0;
};

}  // namespace

PresentTrace::PresentTrace(const char* pPath) {
    if (*pPath == 0) return;
    m_pFile = std::fopen(pPath, "w");
    if (!m_pFile) {
        host::Log("vi: could not open present trace %s", pPath);
        return;
    }
    std::setvbuf(m_pFile, nullptr, _IOFBF, size_t{64} << 10);
    std::fputs("frame,return_ns,interval_ns\n", m_pFile);
}
PresentTrace::~PresentTrace() {
    if (m_pFile) std::fclose(m_pFile);
}

void PresentTrace::Add(int64_t frame, int64_t nowNs) {
    if (!m_pFile) return;
    if (m_LastNs == 0) m_WrittenNs = nowNs;
    std::fprintf(m_pFile, "%lld,%lld,%lld\n", static_cast<long long>(frame), static_cast<long long>(nowNs),
                 static_cast<long long>(m_LastNs != 0 ? nowNs - m_LastNs : 0));
    m_LastNs = nowNs;
    if (nowNs - m_WrittenNs < kSecond) return;
    std::fflush(m_pFile);
    m_WrittenNs = nowNs;
}

void ReportPresent(int64_t present, int64_t nowNs, const FramePace& pace) {
    constexpr int kCpuFrames = 600;
    static PresentTrace& s_Trace = *new PresentTrace(host::GetSettings().Get(setting::PRESENT_TRACE));   // (kept: the process may end during a present)
    static IntervalReport s_Intervals;
    if (present % kCpuFrames == 0) ReportCpu(present, kCpuFrames);
    s_Trace.Add(present, nowNs);
    s_Intervals.Add(present, nowNs, pace);
}

}  // namespace ounce
