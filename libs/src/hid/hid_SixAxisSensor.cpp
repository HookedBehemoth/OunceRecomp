#include "nn/hid/hid_SixAxisSensor.h"

#include <algorithm>
#include <cstring>
#include <span>

#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "src/ounce/ounce_PlayerInput.h"

namespace nn::hid {

namespace {

using host::media::kMotionHistory;
using host::media::MotionSample;

constexpr s64 kIntervalNs = 5000000;
constexpr u32 kConnected = 1;
constexpr host::media::MotionState kAtRest{.accel = {0, 0, -1}, .gyro = {}, .rotation = {}, .direction = {1, 0, 0, 0, 1, 0, 0, 0, 1}};

/// The sampling numbers go up once a reading, as the hardware's do. Each switch between readings and a controller at rest moves
/// them a whole history past the last ones given out, so that no entry of one ever has a number that an entry of the other had
class Numbering {
public:
    /// The number of the newest entry
    s64 Next(std::span<const MotionSample> samples) {
        const host::ScopedLock lock(m_Mutex);
        if (samples.empty()) {
            m_Last += m_WasLive ? kMotionHistory : 1;
        } else {
            const s64 newest = samples.front().number;
            if (!m_WasLive || m_Base + newest < m_Last) m_Base = m_Last + kMotionHistory - newest;
            m_Last = m_Base + newest;
        }
        m_WasLive = !samples.empty();
        return m_Last;
    }

private:
    host::Mutex m_Mutex;
    s64 m_Last = 0, m_Base = 0;
    bool m_WasLive = false;
};
constinit Numbering s_Numbering;

SixAxisSensorState MakeState(const host::media::MotionState& motion, s64 intervalNs, s64 number) {
    SixAxisSensorState state{};
    state.deltaTimeNs = intervalNs, state.samplingNumber = number;
    std::copy_n(motion.accel, 3, state.acceleration);
    std::copy_n(motion.gyro, 3, state.angularVelocity);
    std::copy_n(motion.rotation, 3, state.angle);
    std::memcpy(state.direction, motion.direction, sizeof(state.direction));
    state.attributes = kConnected;
    return state;
}

}  // namespace

s32 GetSixAxisSensorHandles(SixAxisSensorHandle* pOut, s32 count, const u32&, NpadStyleSet) {
    constexpr s32 kMost = 16, kLeast = 3;
    constexpr u32 kFirstHandle = 0x100;
    const s32 asked = std::clamp(count, 0, kMost);
    for (s32 i = 0; i < asked; ++i) pOut[i].value = kFirstHandle + static_cast<u32>(i);
    [[maybe_unused]] static const bool s_IsLogged =
        (host::Log("hid: six-axis handles: %d asked for, %d reported", asked, std::max(asked, kLeast)), true);
    return std::max(asked, kLeast);
}

s32 GetSixAxisSensorStates(SixAxisSensorState* pOut, s32 count, const SixAxisSensorHandle&) {
    MotionSample samples[kMotionHistory];
    const s32 most = std::clamp(count, 0, kMotionHistory);
    const s32 live = most != 0 ? ounce::GetPlayerInput().ReadMotion({samples, static_cast<size_t>(most)}) : 0;
    const s64 newest = s_Numbering.Next({samples, static_cast<size_t>(live)});
    if (live == 0) {
        for (s32 i = 0; i < most; ++i) pOut[i] = MakeState(kAtRest, kIntervalNs, newest - i);
        return most;
    }
    for (s32 i = 0; i < live; ++i) {
        const MotionSample& sample = samples[i];
        pOut[i] = MakeState(sample.state, sample.intervalNs > 0 ? sample.intervalNs : kIntervalNs, newest - (samples[0].number - sample.number));
    }
    return live;
}

}  // namespace nn::hid
