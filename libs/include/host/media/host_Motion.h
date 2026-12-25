#pragma once

#include <cstdint>

namespace host::media {

/// A controller's motion sensors as the Switch reports its six-axis state
struct MotionState {
    float accel[3];       ///< G, the Switch's frame
    float gyro[3];        ///< turns a second
    float rotation[3];    ///< turns
    float direction[9];   ///< rows: the orientation
};

/// One reading: `number` counts the readings, `intervalNs` is the time since the one before
struct MotionSample {
    MotionState state;
    int64_t number;
    int64_t intervalNs;
};
inline constexpr int kMotionHistory = 32;

/// How the player set motion: how far the state turns for a turn of the pad
struct MotionTuning {
    float turn;   ///< about the world's up; 1: as the pad turns, below 0: the other way
    float tilt;   ///< the rest
};

/// Eden's (and yuzu's) motion, the emulators OoT aims right with: SDL's readings turned into the Switch's frame and units, and
/// the state built as the console builds it, so the game gets what it gets on hardware and does its own aiming (it recenters
/// on the camera each time it aims; how the pad is held does not matter):
/// - acceleration in G and angular velocity in turns a second, in the Switch's frame (Eden's sdl_driver.cpp: x = -X, y = Z,
///   z = -Y for the accelerometer, x = X, y = -Z, z = Y for the gyroscope, of SDL's +X right, +Y out of the face buttons, +Z
///   toward the player), so a pad lying face up reads (0, 0, -1) G;
/// - the rotation: the angular velocity summed;
/// - the direction: the pad's orientation as a 3x3 matrix, from Mahony's filter (the gyroscope integrated as a quaternion,
///   pulled toward the measured gravity: kp 0.3, ki 0.005), Eden's motion_input.cpp line for line.
///
/// The gyroscope's resting rate (its bias) is learned while the pad lies still (both sensors steady) and taken off, and rates
/// under the threshold count as none, as the console's zero-drift modes do. The tuning scales the angular velocity before it
/// is used; at 1 and 1 the state is Eden's own.
///
/// The filter, the frame and the orientation matrix follow Eden's src/hid_core/frontend/motion_input.cpp and
/// src/input_common/drivers/sdl_driver.cpp (Copyright 2020 yuzu Emulator Project, GPL-2.0-or-later; Copyright 2026 Eden
/// Emulator Project, GPL-3.0-or-later), as this project is GPL-3.0.
class MotionFilter {
public:
    /// The console's zero-drift modes, turns a second
    static constexpr float kThresholdTight = 0.002f, kThresholdStandard = 0.007f, kThresholdLoose = 0.01f;
    /// A longer gap between two readings is a stall: no rotation comes of it (Eden's)
    static constexpr float kLongestInterval = 0.1f;

    /// The gyroscope's bias as learned so far, which a pad keeps while another one has motion
    struct Bias {
        float rate[3];   ///< turns a second, the Switch's frame
        float seconds;   ///< of stillness it was learned from; 0: nothing yet
    };

    /// Reset comes before the first Update
    constexpr MotionFilter() = default;

    void Reset();
    void SetThreshold(float turnsPerSecond) { m_Threshold = turnsPerSecond; }
    const Bias& GetBias() const { return m_Bias; }
    void SetBias(const Bias& bias) { m_Bias = bias; }

    /// SDL's accelerometer (m/s^2) and gyroscope (rad/s), `interval` seconds after the last reading. False: a repeat of the
    /// last one, which is none (its time goes into the next)
    bool Update(const float (&accel)[3], const float (&gyro)[3], float interval, const MotionTuning& tuning);
    const MotionState& GetState() const { return m_State; }

private:
    void LearnBias(const float (&accel)[3], const float (&gyro)[3], float interval, float length);
    void Correct(const float (&accel)[3], const float (&gyro)[3], float period, float gain, float (&correction)[3]);
    void GetFilterRate(const float (&gyro)[3], float (&rate)[3]) const;
    void RecoverWhenLost(const float (&accel)[3], const float (&gyro)[3], float length);

    float m_Orientation[4]{};   ///< x, y, z, w (Eden's order): the real one, Eden's filter on the real rates
    float m_Reported[4]{};      ///< the one handed out: from the tuned rates, with the real filter's drift correction
    float m_Error[3]{}, m_ErrorSum[3]{};
    Bias m_Bias{};
    float m_StillSeconds = 0;
    float m_GyroMean[3]{}, m_AccelMean[3]{}, m_GyroVariance = 0, m_AccelVariance = 0, m_LengthMean = 0;   ///< a short window's
    bool m_HasReading = false, m_IsAccelerometerOnly = true;
    int m_LostReadings = 0;
    float m_LastAccel[3]{}, m_LastGyro[3]{}, m_PendingInterval = 0;
    float m_Threshold = 0;   ///< (0: the standard one)
    float m_Up[3]{};   ///< the world's up in the Switch's frame, from the accelerometer, smoothed
    MotionState m_State{};
};

}  // namespace host::media
