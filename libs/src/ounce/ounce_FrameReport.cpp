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

/// The CPU time of the process's threads by group, those that ended too: a thread's name without its trailing digits
class CpuGroups {
public:
    struct Group {
        char name[20];
        int64_t ns;
        int64_t readyNs;   ///< ready to run, without a core
        bool hasReady;     ///< (the system says)
    };

    static CpuGroups Read() {
        CpuGroups groups;
        const auto add = [](void* pGroups, const host::ThreadUse& use) { static_cast<CpuGroups*>(pGroups)->Add(use); };
        host::VisitEndedThreads(add, &groups);
        host::VisitThreads(add, &groups);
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
        std::snprintf(name, sizeof(name), "%.15s", use.pName);   // (as Linux keeps it, also for a thread that ended)
        name[host::GetGroupNameLength(name)] = 0;
        Group* pGroup = Find(name);
        if (!pGroup) {
            if (m_Count == static_cast<int>(std::size(m_Groups))) return;
            pGroup = &m_Groups[m_Count++];
            std::memcpy(pGroup->name, name, sizeof(name));
            pGroup->ns = pGroup->readyNs = 0;
            pGroup->hasReady = false;
        }
        pGroup->ns += use.cpuNs;
        if (use.readyNs < 0) return;
        pGroup->readyNs += use.readyNs;
        pGroup->hasReady = true;
    }

    Group m_Groups[64];
    int m_Count = 0;
};

/// "cpu: <n> presents: <x> ms a frame in all, <y> ready without a core; by thread group: <name> <x> (<y>), ...": the busiest ten,
/// those that waited 0.5 ms for a core, and the renderer's sender (ounce test's frame cost reads it). A slow stretch with a high
/// <y>: other programs had the cores; with one near 0: the game waited for something of its own, or for the GPU
void ReportCpu(int64_t present, int frames) {
    static CpuGroups s_Before;
    const CpuGroups now = CpuGroups::Read();
    CpuGroups used = now;
    int64_t all = 0, allReady = 0;
    bool hasReady = false;
    for (CpuGroups::Group& group : used) {
        if (const CpuGroups::Group* pBefore = s_Before.Find(group.name)) {
            group.ns = std::max<int64_t>(group.ns - pBefore->ns, 0), group.readyNs = std::max<int64_t>(group.readyNs - pBefore->readyNs, 0);
        }
        all += group.ns, allReady += group.readyNs;
        hasReady |= group.hasReady;
    }
    s_Before = now;
    std::stable_sort(used.begin(), used.end(), [](const auto& a, const auto& b) { return a.ns > b.ns; });
    const auto toMs = [&](int64_t ns) { return static_cast<double>(ns) / 1e6 / frames; };
    constexpr double kLongReadyMs = 0.5;
    char line[1024] = "";
    size_t length = 0;
    int shown = 0;
    for (const CpuGroups::Group& group : used) {
        const bool isListed = (shown < 10 && group.ns > 0) || toMs(group.readyNs) >= kLongReadyMs;
        if ((!isListed && std::strcmp(group.name, "direct sender") != 0) || length >= sizeof(line)) continue;
        length += static_cast<size_t>(std::snprintf(line + length, sizeof(line) - length, "%s %s %.2f", length != 0 ? "," : "", group.name, toMs(group.ns)));
        if (group.hasReady && length < sizeof(line)) length += static_cast<size_t>(std::snprintf(line + length, sizeof(line) - length, " (%.2f)", toMs(group.readyNs)));
        ++shown;
    }
    char ready[48] = "";
    if (hasReady) std::snprintf(ready, sizeof(ready), ", %.2f ready without a core", toMs(allReady));
    host::Log("cpu: %lld presents: %.2f ms a frame in all%s; by thread group:%s", static_cast<long long>(present), toMs(all), ready, shown != 0 ? line : " none");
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
