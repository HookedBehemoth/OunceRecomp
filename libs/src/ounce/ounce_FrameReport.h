#pragma once

#include <cstdint>

namespace ounce {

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
