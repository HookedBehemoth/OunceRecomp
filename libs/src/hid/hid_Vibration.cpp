#include "nn/hid/hid_Vibration.h"

#include <algorithm>
#include <bit>

#include "hid_VibrationMotors.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "host/media/host_Gamepads.h"

namespace nn::hid {

namespace {

constexpr u8 kFullKeyStyleIndex = 3;

/// The two sides' values on their way to the host's controllers
class Vibrator {
public:
    void Send(const VibrationDeviceHandle& handle, const VibrationValue& value) {
        const host::ScopedLock lock(m_Mutex);
        const int side = handle.deviceIndex & 1;
        Note(handle, value);
        host::media::Gamepads& gamepads = host::media::GetGamepads();
        gamepads.SetVibration(side != 0 ? host::media::Gamepads::Side::Right : host::media::Gamepads::Side::Left,
                              {value.amplitudeLow, value.frequencyLow, value.amplitudeHigh, value.frequencyHigh});
        m_Motors[side] = detail::ToMotors(value);
        gamepads.SetMotors(std::max(m_Motors[0].heavy, m_Motors[1].heavy), std::max(m_Motors[0].light, m_Motors[1].light));
    }

private:
    /// To the log: the first values that can be felt, then a count now and then
    void Note(const VibrationDeviceHandle& handle, const VibrationValue& value) {
        constexpr f32 kFelt = 0.01f;
        constexpr s64 kEvery = 4096;
        const f32 strongest = std::max(value.amplitudeLow, value.amplitudeHigh);
        m_Strongest = std::max(m_Strongest, strongest);
        if (strongest > kFelt && m_LoggedCount < 6) {
            ++m_LoggedCount;
            host::Log("hid: vibration #%lld: handle %08x, low %.2f @ %.0f Hz, high %.2f @ %.0f Hz", static_cast<long long>(m_Count), std::bit_cast<u32>(handle),
                      value.amplitudeLow, value.frequencyLow, value.amplitudeHigh, value.frequencyHigh);
        }
        if (++m_Count % kEvery != 0) return;
        host::Log("hid: %lld vibration values, strongest %.2f since the last count", static_cast<long long>(m_Count), m_Strongest);
        m_Strongest = 0;
    }

    host::Mutex m_Mutex;
    detail::MotorStrengths m_Motors[2]{};
    s64 m_Count = 0;
    int m_LoggedCount = 0;
    f32 m_Strongest = 0;
};
constinit Vibrator s_Vibrator;

}  // namespace

s32 GetVibrationDeviceHandles(VibrationDeviceHandle* pOut, s32 count, const u32& id, NpadStyleSet) {
    const s32 written = std::clamp(count, 0, 2);
    for (s32 i = 0; i < written; ++i) pOut[i] = {kFullKeyStyleIndex, static_cast<u8>(id), static_cast<u8>(i), 0};
    return written;
}
u32 GetVibrationDeviceInfo(VibrationDeviceInfo* pOut, const VibrationDeviceHandle& handle) { return detail::GetVibrationDeviceInfo(pOut, handle); }
void SendVibrationValue(const VibrationDeviceHandle& handle, const VibrationValue& value) { s_Vibrator.Send(handle, value); }

u32 detail::GetVibrationDeviceInfo(VibrationDeviceInfo* pOut, const VibrationDeviceHandle& handle) {
    const bool isRight = (handle.deviceIndex & 1) != 0;
    *pOut = {VibrationDeviceInfo::Type::LinearResonantActuator, isRight ? VibrationDeviceInfo::Position::Right : VibrationDeviceInfo::Position::Left};
    return 0;
}
u32 detail::SendVibrationValue(const VibrationDeviceHandle& handle, const VibrationValue& value) {
    s_Vibrator.Send(handle, value);
    return 0;
}
u32 detail::SendVibrationValues(const VibrationDeviceHandle* pHandles, const VibrationValue* pValues, s32 count) {
    for (s32 i = 0; i < count; ++i) s_Vibrator.Send(pHandles[i], pValues[i]);
    return 0;
}
u32 detail::EnqueueVibrationValue(const VibrationDeviceHandle& handle, const VibrationValue& value) { return detail::SendVibrationValue(handle, value); }
u32 detail::GetActualVibrationValue(VibrationValue* pOut, const VibrationDeviceHandle&) {
    *pOut = {0, 160, 0, 320};
    return 0;
}
u32 detail::IsVibrationPermitted(bool* pOut) {
    *pOut = true;
    return 0;
}
u32 detail::IsVibrationDeviceMounted(bool* pOut, const VibrationDeviceHandle&) {
    *pOut = true;
    return 0;
}
u32 detail::GetActualVibrationGcErmCommand(u32* pOut, const VibrationDeviceHandle&) {
    *pOut = 0;
    return 0;
}

}  // namespace nn::hid
