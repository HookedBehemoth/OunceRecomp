#pragma once

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ounce {

/// bench=<frames>[,<ready frames>[,<GPU frames>[,noplay]]]: a benchmark run, for numbers that compare between runs. The game steps
/// 1/60 s a frame whatever the wall time (games/oot/patches/frame_rate.c) and nothing paces its presents (ounce_Presents.cpp). Once
/// every part of the scene (ounce_Scene.h) has been settled for <ready frames> presents in a row, <frames> more are measured. Then
/// bench.csv is written in the working folder (the run's), a summary logged, and the process ends with code 0.
///
/// noplay: also where no player is in play. <GPU frames>: the first of the measured ones by pass (libs/src/vk/vk_passtime.h; 0: only
/// debug.pstats=bench's present)
struct BenchRequest {
    int frames = 0;   ///< 0: no benchmark
    int readyFrames = 60;
    int gpuFrames = -1;   ///< -1: none asked for
    bool needsPlay = true;

    static BenchRequest Parse(const char* pText);
};

/// Counts presents in a row
struct ReadyCount {
    int count = 0;

    /// Whether these are enough
    bool Add(bool isSettled, int needed) {
        count = isSettled ? count + 1 : 0;
        return count >= needed;
    }
};

struct FrameSummary {
    double total = 0, mean = 0, median = 0, p99 = 0, most = 0;

    static FrameSummary Of(std::vector<double> frames);
};

/// The frames whose game step was not 1/60 s, of the steps in 60ths. The game's clock is read at the present, which races the game's
/// thread: a frame stepped a little before its present shows as 2 steps and the next as 0. So a frame counts when its step is no
/// whole number, or when the sum has differed from the frames' count for two frames in a row (a step missed or doubled for good)
int64_t CountOffSteps(std::span<const double> steps);

/// The CPU time of the process's threads, by what they do
class CpuTimes {
public:
    /// As of now
    static CpuTimes Take();
    /// To the log: what was used since `before`, over so many frames
    void LogSince(const CpuTimes& before, int frames) const;

private:
    struct Thread {
        std::string name;
        int64_t cpuNs, drawNs;
    };
    void LogGroups(const CpuTimes& before) const;
    void LogParts(const CpuTimes& before, int frames) const;

    std::map<uint32_t, Thread> m_Threads;   ///< by the system's id
};

class Bench {
public:
    static const BenchRequest& GetRequest();
    static bool IsOn() { return GetRequest().frames != 0; }
    static bool NeedsPlay() { return GetRequest().needsPlay; }

    /// The Presentation Thread, at each present, after the scene's
    void OnPresent(int64_t present, int64_t nowNs);

private:
    /// Since the start
    struct Totals {
        int64_t nowNs, draws, waitingDraws, fileReads, lists, listCalls;
        double clock;   ///< the game's, in 60ths
    };
    struct Frame {
        Totals used;
        int64_t shaderJobs;
    };

    void Wait(int64_t present);
    [[noreturn]] void Finish();
    bool WriteTable() const;

    ReadyCount m_Ready;
    int64_t m_Seen = 0, m_InPlaySince = -1;
    int64_t m_Unsettled[5]{};   ///< by ScenePart: the presents at which it was not
    bool m_IsMeasuring = false;
    double m_ReadySeconds = 0;
    CpuTimes m_CpuBefore;
    Totals m_Last{};
    std::vector<Frame> m_Frames;
};
Bench& GetBench();

}  // namespace ounce
