#include "nn/hid/hid_Npad.h"

#include <algorithm>
#include <atomic>
#include <iterator>

#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "src/ounce/ounce_PlayerInput.h"

namespace nn::hid {

namespace {

constexpr u32 kPlayerNo1 = 0, kFullKeyStyle = 1, kConnected = 1;

/// To the log, once: which controllers the game reads, and when it stopped reading for a while
class ReadLog {
public:
    void Note(u32 id, guest::ReturnAddress caller) {
        const host::ScopedLock lock(m_Mutex);
        const unsigned long long lr = static_cast<unsigned long long>(caller);
        if (id == kPlayerNo1) {
            constexpr s64 kLongNs = 2000000000;
            const s64 now = host::NowNs();
            if (m_LastNs != 0 && now - m_LastNs > kLongNs) {
                host::Log("hid: the game read no controller for %.1f s (lr %#llx)", static_cast<f64>(now - m_LastNs) / 1e9, lr);
            }
            m_LastNs = now;
        }
        if (std::find(m_Ids, m_Ids + m_Count, id) != m_Ids + m_Count || m_Count == std::size(m_Ids)) return;
        m_Ids[m_Count++] = id;
        host::Log("hid: the game reads npad %#x (%s, lr %#llx)", id, id == kPlayerNo1 ? "No.1" : "not connected", lr);
    }

private:
    host::Mutex m_Mutex;
    u32 m_Ids[16]{};
    size_t m_Count = 0;
    s64 m_LastNs = 0;
};
constinit ReadLog s_ReadLog;
constinit std::atomic<s64> s_SamplingNumber{0};

/// All `count` entries have the state now
template <typename T>
s32 GetStates(T* pOut, s32 count, u32 id, guest::ReturnAddress caller) {
    s_ReadLog.Note(id, caller);
    const bool isConnected = id == kPlayerNo1;
    const ounce::PadState pad = isConnected ? ounce::GetPlayerInput().ReadPad() : ounce::PadState{};
    const s64 number = ++s_SamplingNumber;
    for (s32 i = 0; i < count; ++i) {
        pOut[i] = T{{number - i, pad.buttons, {pad.sticks[0], pad.sticks[1]}, {pad.sticks[2], pad.sticks[3]}, isConnected ? kConnected : 0, 0}};
    }
    return count;
}

}  // namespace

s32 GetNpadStates(NpadFullKeyState* pOut, s32 count, const u32& id, guest::ReturnAddress caller) { return GetStates(pOut, count, id, caller); }
s32 GetNpadStates(NpadHandheldState* pOut, s32 count, const u32& id, guest::ReturnAddress caller) { return GetStates(pOut, count, id, caller); }
s32 GetNpadStates(NpadJoyDualState* pOut, s32 count, const u32& id, guest::ReturnAddress caller) { return GetStates(pOut, count, id, caller); }
s32 GetNpadStates(NpadJoyLeftState* pOut, s32 count, const u32& id, guest::ReturnAddress caller) { return GetStates(pOut, count, id, caller); }
s32 GetNpadStates(NpadJoyRightState* pOut, s32 count, const u32& id, guest::ReturnAddress caller) { return GetStates(pOut, count, id, caller); }

u32 GetNpadStyleSet(const u32& id) { return id == kPlayerNo1 ? kFullKeyStyle : 0; }

u32 ShowControllerSupport(ControllerSupportResultInfo* pOut, const ControllerSupportArg&) {
    *pOut = {.playerCount = 1, .reserved = {}, .selectedId = kPlayerNo1};
    return 0;
}

}  // namespace nn::hid
