#pragma once

#include "nn/os/os_ConditionVariable.h"
#include "nn/os/os_Mutex.h"

/// What the diagnostics' settings ask of nn::os' waits: which thread, and from where in the game as its context has it
namespace nn::os::detail {

struct WaitSettings {
    const MutexType* pWatchedMutex;   ///< mutex.watch, or null
    const char* pWhoThread;           ///< wait.who, or null
    u64 whoCaller;                    ///< wait.who_lr; 0: any
    bool isWaitLogged;                ///< log.waits
    bool isLongWaitLogged;            ///< log.long_waits
    bool isQueueLogged;               ///< log.queues
    bool isWakeLatencyLogged;         ///< log.wake_latency
};
const WaitSettings& ReadWaitSettings();
inline const WaitSettings& GetWaitSettings() {
    static const WaitSettings& s_Settings = ReadWaitSettings();
    return s_Settings;
}

inline bool IsWatched(const MutexType* pMutex) { return pMutex == GetWaitSettings().pWatchedMutex; }
void LogMutex(const char* pWhat, const MutexType* pMutex, const ConditionVariableType* pCondition = nullptr);
/// A thread waits on it with the watched mutex: its signals are logged from now on
void WatchCondition(const ConditionVariableType* pCondition);
void LogWatchedCondition(const char* pWhat, const ConditionVariableType* pCondition);

/// By thread and caller, every 5 s: how many waits, how long, the longest
void LogWait(const char* pKind, s64 tookNs);
void LogLongWait(const char* pWhat, const char* pKind, u64 event);
/// By thread, every 5 s
void LogQueueWait(s64 tookNs);
/// The first 400
void LogQueuePut(const char* pWhat, u64 queue, u64 value);

/// The thread of wait.who waits on the light event; who signals such an event, every 5 s
void NoteWhoWaits(u64 event);
void NoteWhoSignals(u64 event);

}  // namespace nn::os::detail
