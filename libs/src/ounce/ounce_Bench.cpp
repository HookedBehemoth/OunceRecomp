#include "ounce_Bench.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <numeric>

#include "host/host_Log.h"
#include "host/host_Process.h"
#include "host/host_Settings.h"
#include "host/host_Thread.h"
#include "ounce/ounce_DrawTime.h"
#include "ounce/ounce_FrameTime.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce_Scene.h"
#include "vk_CommandList.h"
#include "vk_Renderer.h"

namespace ounce {

namespace {

static_assert(kScenePartCount == 5);   // (Bench::m_Unsettled)

double ToSeconds(int64_t ns) { return static_cast<double>(ns) / 1e9; }

}  // namespace

BenchRequest BenchRequest::Parse(const char* pText) {
    BenchRequest request;
    request.frames = std::max(std::atoi(pText), 0);
    const char* pReady = std::strchr(pText, ',');
    const char* pGpu = pReady ? std::strchr(pReady + 1, ',') : nullptr;
    if (pReady && std::atoi(pReady + 1) > 0) request.readyFrames = std::atoi(pReady + 1);
    if (pGpu) {
        // (the stamps are read a few presents after the frames they are of: within the measured ones)
        constexpr int kStampFrames = 8;
        request.gpuFrames = std::clamp(std::atoi(pGpu + 1), 0, std::max(request.frames - kStampFrames, 0));
        request.needsPlay = std::strstr(pGpu, ",noplay") == nullptr;
    }
    return request;
}

FrameSummary FrameSummary::Of(std::vector<double> frames) {
    if (frames.empty()) return {};
    std::ranges::sort(frames);
    const size_t count = frames.size();
    const double total = std::accumulate(frames.begin(), frames.end(), 0.0);
    return {.total = total, .mean = total / static_cast<double>(count), .median = frames[count / 2], .p99 = frames[std::min(count * 99 / 100, count - 1)], .most = frames.back()};
}

int64_t CountOffSteps(std::span<const double> steps) {
    int64_t off = 0;
    int inARow = 0;
    double ahead = 0;
    for (const double step : steps) {
        ahead += step - 1;
        inARow = ahead != 0 ? inARow + (step == static_cast<double>(static_cast<int64_t>(step))) : 0;
        if (step != static_cast<double>(static_cast<int64_t>(step)) || inARow >= 2) ++off;
    }
    return off;
}

CpuTimes CpuTimes::Take() {
    CpuTimes times;
    host::VisitThreads(
        [](void* pContext, const host::ThreadUse& use) {
            static_cast<CpuTimes*>(pContext)->m_Threads[use.id] = {use.pName, use.cpuNs, GetDrawTimeNs(use.id)};
        },
        &times);
    return times;
}

/// The busiest groups of threads first (a group: the names that differ in their last digits alone)
void CpuTimes::LogGroups(const CpuTimes& before) const {
    constexpr size_t kShown = 10;
    constexpr double kLeast = 0.005;
    std::map<std::string, int64_t> groups;
    int64_t all = 0;
    for (const auto& [id, thread] : m_Threads) {
        const auto old = before.m_Threads.find(id);
        const int64_t used = thread.cpuNs - (old != before.m_Threads.end() ? old->second.cpuNs : 0);
        groups[thread.name.substr(0, host::GetGroupNameLength(thread.name.c_str()))] += used;
        all += used;
    }
    std::vector<std::pair<std::string, int64_t>> sorted(groups.begin(), groups.end());
    std::ranges::stable_sort(sorted, [](const auto& left, const auto& right) { return left.second > right.second; });
    std::string line;
    for (size_t i = 0; i < std::min(sorted.size(), kShown) && ToSeconds(sorted[i].second) > kLeast; ++i) {
        char part[64];
        std::snprintf(part, sizeof(part), "%s %s %.2f", i != 0 ? "," : "", sorted[i].first.c_str(), ToSeconds(sorted[i].second));
        line += part;
    }
    host::Log("bench: CPU %.2f s over the frames, by thread group:%s", ToSeconds(all), line.empty() ? " none" : line.c_str());
}

/// The parts of a frame's work: guest draw, the game's recordings of command buffers with the host's part of them; host draw, the
/// renderer's own threads; guest logic, what else the game's frame threads do; other, every other thread
void CpuTimes::LogParts(const CpuTimes& before, int frames) const {
    constexpr std::string_view kFrameThreads[] = {"sead::MainThrea", "ModuleSystemWor", "BaseProcExecuto", "NavMesh"};
    double logic = 0, guestDraw = 0, hostDraw = 0, other = 0;
    for (const auto& [id, thread] : m_Threads) {
        const auto old = before.m_Threads.find(id);
        const bool isNew = old == before.m_Threads.end();
        const auto cpu = static_cast<double>(thread.cpuNs - (isNew ? 0 : old->second.cpuNs)), draw = static_cast<double>(thread.drawNs - (isNew ? 0 : old->second.drawNs));
        const std::string_view name = thread.name;
        if (name.starts_with("direct ")) {
            hostDraw += cpu;
            continue;
        }
        guestDraw += draw;
        const bool isFrames = std::ranges::any_of(kFrameThreads, [&](std::string_view start) { return name.starts_with(start); });
        (isFrames ? logic : other) += std::max(cpu - draw, 0.0);   // (the system counts a thread's time in ticks: the last can be short)
    }
    const double nsAFrame = 1e6 * std::max(frames, 1);
    host::Log("bench: CPU a frame: guest logic %.3f ms, guest draw %.3f ms, host draw %.3f ms, other %.3f ms", logic / nsAFrame, guestDraw / nsAFrame, hostDraw / nsAFrame,
              other / nsAFrame);
}

void CpuTimes::LogSince(const CpuTimes& before, int frames) const {
    LogGroups(before);
    LogParts(before, frames);
}

const BenchRequest& Bench::GetRequest() {
    static const BenchRequest s_Request = BenchRequest::Parse(host::GetSettings().Get(setting::BENCH));
    return s_Request;
}
Bench& GetBench() {
    static Bench* const s_pBench = new Bench;
    return *s_pBench;
}

void Bench::Wait(int64_t present) {
    const BenchRequest& request = GetRequest();
    const SceneState& scene = GetScene().GetState();
    if (m_Seen % 60 == 0) {
        char when[64];
        std::snprintf(when, sizeof(when), "waiting, 60 frames to present %lld", static_cast<long long>(present));
        GetScene().LogMessages(when);
    }
    // (shaders made ahead of any draw take minutes after a change of the recompiler: the picture does not wait for them)
    const s64 needed = vk::GetRendererCounts().neededShaderJobs;
    const bool isReady = (scene.settled | (needed == 0 ? SceneState::ToBit(ScenePart::Shaders) : 0)) == SceneState::kAll;
    for (int i = 0; i < kScenePartCount; ++i) m_Unsettled[i] += !scene.Has(static_cast<ScenePart>(i));
    if (!scene.Has(ScenePart::Play)) m_InPlaySince = -1;
    else if (m_InPlaySince < 0) m_InPlaySince = present;
    if (m_Ready.Add(isReady, request.readyFrames)) {
        m_ReadySeconds = host::GetLogSeconds();
        host::Log("bench: ready at %.2f s since the start (present %lld, in play since present %lld; %d frames settled in a row), %d frames to run; "
                  "frames not settled before: in play %lld, textures %lld, shaders %lld, streaming %lld, resources %lld",
                  m_ReadySeconds, static_cast<long long>(present), static_cast<long long>(m_InPlaySince), request.readyFrames, request.frames,
                  static_cast<long long>(m_Unsettled[0]), static_cast<long long>(m_Unsettled[1]), static_cast<long long>(m_Unsettled[2]), static_cast<long long>(m_Unsettled[3]),
                  static_cast<long long>(m_Unsettled[4]));
        if (scene.shaderJobs != 0)
            host::Log("bench: %lld shader jobs that no draw waits for are left: they take CPU time from the frames measured", static_cast<long long>(scene.shaderJobs));
        m_Frames.reserve(static_cast<size_t>(request.frames));
        MeasureDrawTime();
        m_CpuBefore = CpuTimes::Take();
        if (request.gpuFrames >= 0) vk::MeasurePasses(static_cast<s32>(request.gpuFrames));
        m_IsMeasuring = true;
    } else if (m_Seen % 600 == 0) {
        host::Log("bench: not ready at present %lld: in play %d, texture work %s, shader jobs %lld, file reads %lld, resource messages %lld",
                  static_cast<long long>(present), scene.Has(ScenePart::Play), scene.Has(ScenePart::Textures) ? "none" : "pending", static_cast<long long>(scene.shaderJobs),
                  static_cast<long long>(scene.fileReads), static_cast<long long>(scene.resourceMessages));
    }
}

void Bench::OnPresent(int64_t present, int64_t nowNs) {
    Totals now{};
    now.draws = vk::GetRendererCounts().draws;
    const vk::ListCounts lists = vk::GetListCounts();
    now.lists = lists.begun, now.listCalls = lists.called;
    now.nowNs = nowNs, now.fileReads = GetScene().GetFileReads(), now.clock = GetGameClock();
    ++m_Seen;
    if (!m_IsMeasuring) {
        Wait(present);
    } else {
        m_Frames.push_back({{.nowNs = now.nowNs - m_Last.nowNs,
                             .draws = now.draws - m_Last.draws,
                             .fileReads = now.fileReads - m_Last.fileReads,
                             .lists = now.lists - m_Last.lists,
                             .listCalls = now.listCalls - m_Last.listCalls,
                             .clock = now.clock - m_Last.clock},
                            vk::GetRendererCounts().shaderJobs});
        if (m_Frames.size() == static_cast<size_t>(GetRequest().frames)) Finish();
    }
    m_Last = now;
}

bool Bench::WriteTable() const {
    std::FILE* pFile = std::fopen("bench.csv", "w");
    if (!pFile) return false;
    std::fputs("frame,wall_ms,game_step,draws,shader_jobs,fs_reads,lists_made,list_calls\n", pFile);
    for (size_t i = 0; i < m_Frames.size(); ++i) {
        const auto& [used, jobs] = m_Frames[i];
        std::fprintf(pFile, "%zu,%.4f,%.4f,%lld,%lld,%lld,%lld,%lld\n", i, static_cast<double>(used.nowNs) / 1e6, used.clock, static_cast<long long>(used.draws),
                     static_cast<long long>(jobs), static_cast<long long>(used.fileReads), static_cast<long long>(used.lists),
                     static_cast<long long>(used.listCalls));
    }
    const bool isWritten = std::ferror(pFile) == 0;
    return std::fclose(pFile) == 0 && isWritten;
}

void Bench::Finish() {
    if (!WriteTable()) host::Fatal("bench: bench.csv cannot be written");
    std::vector<double> ms, steps;
    int64_t draws = 0;
    for (const Frame& frame : m_Frames) {
        ms.push_back(static_cast<double>(frame.used.nowNs) / 1e6), steps.push_back(frame.used.clock);
        draws += frame.used.draws;
    }
    const FrameSummary summary = FrameSummary::Of(ms);
    host::Log("bench: %zu frames in %.3f s (ready at %.2f s): frame mean %.3f ms, median %.3f, p99 %.3f, max %.3f; %.1f draws a frame; game steps not 1/60 s: %lld",
              ms.size(), summary.total / 1e3, m_ReadySeconds, summary.mean, summary.median, summary.p99, summary.most, static_cast<double>(draws) / static_cast<double>(ms.size()),
              static_cast<long long>(CountOffSteps(steps)));
    CpuTimes::Take().LogSince(m_CpuBefore, static_cast<int>(ms.size()));
    host::FlushLog();
    host::ExitProcess(0);
}

}  // namespace ounce
