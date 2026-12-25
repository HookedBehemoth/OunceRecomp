#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "host/host_Mutex.h"

namespace ounce {

/// What has to come to rest before a scene's frames compare from run to run
enum class ScenePart {
    Play,        ///< the player is in play: updated in the last presents, with no map loading and no event playing
    Textures,    ///< the game streams no textures (docs/direct/texture-streaming.md)
    Shaders,     ///< no shader job is queued or runs, and no draw was skipped for a shader that is not ready
    Streaming,   ///< the game read no file since the last present, but for its sound
    Resources,   ///< the resource system's threads were given no work
};
inline constexpr int kScenePartCount = 5;

struct SceneState {
    unsigned settled = 0;   ///< a bit a ScenePart
    int64_t shaderJobs = 0;
    int64_t waitingDraws = 0, fileReads = 0, resourceMessages = 0;   ///< since the last present

    static constexpr unsigned kAll = (1u << kScenePartCount) - 1;
    static constexpr unsigned ToBit(ScenePart part) { return 1u << static_cast<int>(part); }
    bool Has(ScenePart part) const { return (settled & ToBit(part)) != 0; }
    bool IsSettled() const { return settled == kAll; }
};

/// The scene at each present, for a benchmark, for pacing=settled and for a scenario's wait_until settled: nothing is counted
/// without one of them
class Scene {
public:
    static bool IsWatched();

    /// Any thread: the game reads a file, or one of its worker threads took a message from its queue
    void OnFileRead();
    void OnMessage();

    /// The Presentation Thread, at each present; in a run whose loads are held the main thread, at each frame's end once the
    /// loaders are idle (HoldForLoads)
    void OnPresent(int64_t present);
    const SceneState& GetState() const { return m_State; }
    int64_t GetFileReads() const { return m_FileReads.load(std::memory_order_relaxed); }
    /// To the log: the messages that each group of threads took since the last call
    void LogMessages(const char* pWhen);

    /// Any thread: all of it was settled at the last present
    bool IsSettled() const { return m_IsSettled.load(std::memory_order_relaxed); }

private:
    /// Threads whose names differ in their last digits alone
    struct MessageGroup {
        char name[24];
        std::atomic<int64_t> count;
        int64_t logged;
    };
    static constexpr int kGroupsMost = 64;

    void LogProgress();
    int FindGroup(const char* pName);
    int64_t TakeResourceMessages();
    void CountPaced(int64_t present);

    std::atomic<int64_t> m_FileReads{0}, m_SoundReads{0}, m_NextProgressNs{0};
    host::Mutex m_GroupsMutex;
    MessageGroup m_Groups[kGroupsMost]{};
    std::atomic<int> m_GroupCount{0};
    std::atomic<bool> m_IsSettled{false};

    // OnPresent's thread's
    SceneState m_State;
    int64_t m_WaitingDraws = 0, m_LastSceneReads = 0;
    int64_t m_Unpaced = 0, m_Held[kScenePartCount]{};
};
Scene& GetScene();

}  // namespace ounce
