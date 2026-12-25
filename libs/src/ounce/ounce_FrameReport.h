#pragma once

#include <cstdint>
#include <cstdio>

namespace ounce {

/// present_trace=<csv>: when each present returned, not when the GPU was done or the display showed it. Written out once a
/// second and at the process's end: a forced stop can lose the last second
class PresentTrace {
public:
    /// "": none
    explicit PresentTrace(const char* pPath);
    ~PresentTrace();
    PresentTrace(const PresentTrace&) = delete;
    PresentTrace& operator=(const PresentTrace&) = delete;

    void Add(int64_t frame, int64_t nowNs);

private:
    std::FILE* m_pFile = nullptr;
    int64_t m_LastNs = 0, m_WrittenNs = 0;
};

/// What the frames are paced to, for the report
struct FramePace {
    int64_t periodNs;
    int cap;
    int gameRate;   ///< what the game asks for under a variable refresh; 0: nothing
    int interval;   ///< vsyncs a frame
};

/// The lines about the presents, on the thread that presents: every 600 the CPU time by thread group, every 5 s how far apart
/// they came
void ReportPresent(int64_t present, int64_t nowNs, const FramePace& pace);

}  // namespace ounce
