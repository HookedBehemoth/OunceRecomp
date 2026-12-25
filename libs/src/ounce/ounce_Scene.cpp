#include "ounce_Scene.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>

#include "game_hooks.h"
#include "guest/guest_Thread.h"
#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "host/host_Thread.h"
#include "ounce/ounce_Diagnostics.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce_Bench.h"
#include "ounce_Player.h"
#include "vk_api.h"

namespace ounce {

namespace {

constexpr int kPacingSettled = 2;   // (pacing's choice)

constinit Scene s_Scene;

bool IsPacingSettled() { return host::GetSettings().Get(setting::PACING) == kPacingSettled; }

}  // namespace

Scene& GetScene() { return s_Scene; }

bool Scene::IsWatched() {
    static const bool s_IsWatched = Bench::IsOn() || IsPacingSettled() || *host::GetSettings().Get(setting::INPUT_SCENARIO) != 0;
    return s_IsWatched;
}

/// A line every 5 s at most, at a present or a file read: a test's run hangs when none has come for minutes, and only then
/// (ounce/core/src/run.rs), however slowly a busy PC takes it to its last present
void Scene::LogProgress() {
    constexpr int64_t kEveryNs = 5000000000;
    const int64_t now = host::NowNs();
    int64_t next = m_NextProgressNs.load(std::memory_order_relaxed);
    if (now < next || !m_NextProgressNs.compare_exchange_strong(next, now + kEveryNs, std::memory_order_relaxed)) return;
    host::Log("progress: %lld file reads", static_cast<long long>(GetFileReads()));
    host::FlushLog();
}

void Scene::OnFileRead() {
    if (!IsWatched()) return;
    m_FileReads.fetch_add(1, std::memory_order_relaxed);
    // (the sound's threads stream the music all the time, by the PC's clock, and nothing that the scene shows waits for it)
    static constinit thread_local int t_IsSound = -1;
    if (t_IsSound < 0) {
        const guest::Thread* pSelf = guest::Thread::Current();
        t_IsSound = pSelf != nullptr && std::strncmp(pSelf->GetName(), "Audio", 5) == 0;
    }
    if (t_IsSound != 0) m_SoundReads.fetch_add(1, std::memory_order_relaxed);
    LogProgress();
}

int Scene::FindGroup(const char* pName) {
    char name[sizeof(MessageGroup::name)];
    std::snprintf(name, sizeof(name), "%.*s", static_cast<int>(host::GetGroupNameLength(pName)), pName);
    const host::ScopedLock lock(m_GroupsMutex);
    const int count = m_GroupCount.load(std::memory_order_relaxed);
    for (int i = 0; i < count; ++i) {
        if (std::strcmp(m_Groups[i].name, name) == 0) return i;
    }
    if (count == kGroupsMost) host::Fatal("scene: more than %d groups of threads take messages", kGroupsMost);
    std::memcpy(m_Groups[count].name, name, sizeof(name));
    m_GroupCount.store(count + 1, std::memory_order_release);
    return count;
}
void Scene::OnMessage() {
    if (!IsWatched()) return;
    static constinit thread_local int t_Group = -1;
    if (t_Group < 0) {
        const guest::Thread* pSelf = guest::Thread::Current();
        t_Group = FindGroup(pSelf ? pSelf->GetName() : "host");
    }
    m_Groups[t_Group].count.fetch_add(1, std::memory_order_relaxed);
}

/// The resource system's work in a frame: the messages its loading threads took since the last present. In play they are quiet, but
/// for one a frame of the first two, now and then two (at no frame of the game's own), and a few of BaseProcCreateAndDelete's every 4 s. A map's load takes hundreds, and what it
/// asks for once the player is in play too (actors, models, effects): that is read from archives in memory, so no file read shows it
int64_t Scene::TakeResourceMessages() {
    struct Loader {
        const char* pGroup;
        int64_t usual, last;
    };
    static Loader s_Loaders[] = {{"Resource Control", 2, 0}, {"Resource Memory", 2, 0}, {"ARes Loading", 0, 0},
                                 {"GeneralFormatAsync", 0, 0}, {"ParallelDecompThread", 0, 0}, {"BaseProcCreateAndDelete", 0, 0}};
    int64_t work = 0;
    const int count = m_GroupCount.load(std::memory_order_acquire);
    for (Loader& loader : s_Loaders) {
        for (int i = 0; i < count; ++i) {
            if (std::strcmp(m_Groups[i].name, loader.pGroup) != 0) continue;
            const int64_t messages = m_Groups[i].count.load(std::memory_order_relaxed);
            work += std::max<int64_t>(messages - loader.last - loader.usual, 0);
            loader.last = messages;
        }
    }
    return work;
}
void Scene::LogMessages(const char* pWhen) {
    std::string line;
    const int count = m_GroupCount.load(std::memory_order_acquire);
    for (int i = 0; i < count; ++i) {
        const int64_t messages = m_Groups[i].count.load(std::memory_order_relaxed);
        if (messages != m_Groups[i].logged) line += std::string(" ") + m_Groups[i].name + " " + std::to_string(messages - m_Groups[i].logged) + ",";
        m_Groups[i].logged = messages;
    }
    host::Log("bench: messages %s:%s", pWhen, line.empty() ? " none" : line.c_str());
}

/// pacing=settled, every 600 presents: how many were not paced, and what held the others
void Scene::CountPaced(int64_t present) {
    constexpr int kEvery = 600;
    if (m_State.IsSettled()) ++m_Unpaced;
    for (int i = 0; i < kScenePartCount; ++i) m_Held[i] += !m_State.Has(static_cast<ScenePart>(i));
    if (present % kEvery != kEvery - 1) return;
    host::Log("scene: presents %lld to %lld: %lld unpaced; paced while not settled: play %lld, textures %lld, shaders %lld, streaming %lld, resources %lld",
              static_cast<long long>(present - (kEvery - 1)), static_cast<long long>(present), static_cast<long long>(m_Unpaced), static_cast<long long>(m_Held[0]),
              static_cast<long long>(m_Held[1]), static_cast<long long>(m_Held[2]), static_cast<long long>(m_Held[3]), static_cast<long long>(m_Held[4]));
    m_Unpaced = 0;
    std::ranges::fill(m_Held, 0);
}

void Scene::OnPresent(int64_t present) {
    LogProgress();
    int64_t draws, waiting, jobs;
    renderer_stats(&draws, &waiting, &jobs);
    const int64_t reads = GetFileReads() - m_SoundReads.load(std::memory_order_relaxed);
    m_State = {.settled = 0, .shaderJobs = jobs, .waitingDraws = waiting - m_WaitingDraws, .fileReads = reads - m_LastSceneReads, .resourceMessages = TakeResourceMessages()};
    m_WaitingDraws = waiting, m_LastSceneReads = reads;
    const auto note = [&](ScenePart part, bool isSettled) { m_State.settled |= isSettled ? SceneState::ToBit(part) : 0; };
    note(ScenePart::Play, !Bench::NeedsPlay() || GetPlayer().IsInPlay(present));
    note(ScenePart::Textures, game_textures_settled() != 0);
    note(ScenePart::Shaders, m_State.shaderJobs == 0 && m_State.waitingDraws == 0);
    note(ScenePart::Streaming, m_State.fileReads == 0);
    note(ScenePart::Resources, m_State.resourceMessages == 0);
    m_IsSettled.store(m_State.IsSettled(), std::memory_order_relaxed);
    if (IsPacingSettled()) CountPaced(present);
}

}  // namespace ounce
