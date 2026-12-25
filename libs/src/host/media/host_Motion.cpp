#include "host/media/host_Motion.h"

#include <cmath>
#include <cstring>

namespace host::media {

namespace {

constexpr float kGravity = 9.80665f;
constexpr float kTau = 6.28318531f;

constexpr float kStillGyro = 0.015f;     ///< rad/s, summed over three axes (about 0.009 on each)
constexpr float kStillAccel = 0.0173f;   ///< G, the same way (0.01 on each)
constexpr float kStillSeconds = 0.5f;
constexpr float kWindowSeconds = 0.2f;

float Length(const float (&v)[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

float Clamp(float value, float limit) { return value < -limit ? -limit : value > limit ? limit : value; }

template <int N>
void Copy(float (&to)[N], const float (&from)[N]) {
    std::memcpy(to, from, sizeof(to));
}

/// A quaternion (x, y, z, w) turned at Eden's filter rate for `period` seconds
void Integrate(float (&quaternion)[4], const float (&rate)[3], float period) {
    float q1 = quaternion[3], q2 = quaternion[0], q3 = quaternion[1], q4 = quaternion[2];
    const float gx = rate[1], gy = rate[0], gz = rate[2];
    const float pa = q2, pb = q3, pc = q4;
    q1 = q1 + (-q2 * gx - q3 * gy - q4 * gz) * (0.5f * period);
    q2 = pa + (q1 * gx + pb * gz - pc * gy) * (0.5f * period);
    q3 = pb + (q1 * gy - pa * gz + pc * gx) * (0.5f * period);
    q4 = pc + (q1 * gz + pa * gy - pb * gx) * (0.5f * period);
    const float n = std::sqrt(q1 * q1 + q2 * q2 + q3 * q3 + q4 * q4);
    if (n > 0) {
        quaternion[3] = q1 / n;
        quaternion[0] = q2 / n;
        quaternion[1] = q3 / n;
        quaternion[2] = q4 / n;
    }
}

/// The orientation's matrix, Eden's GetOrientation (its quaternion's matrix, with its sign changes)
void ToDirection(const float (&quaternion)[4], float (&out)[9]) {
    const float x = -quaternion[1], y = -quaternion[0], z = -quaternion[3], w = -quaternion[2];
    const float x2 = x * x, y2 = y * y, z2 = z * z, xy = x * y, wz = w * z, xz = x * z, wy = w * y, yz = y * z, wx = w * x;
    const float direction[9] = {1 - 2 * (y2 + z2), 2 * (xy + wz),     -(2 * (xz - wy)),
                                2 * (xy - wz),     1 - 2 * (x2 + z2), -(2 * (yz + wx)),
                                -(2 * (xz + wy)),  -(2 * (yz - wx)),  1 - 2 * (x2 + y2)};
    Copy(out, direction);
}

}  // namespace

void MotionFilter::Reset() {
    *this = {};
    m_Orientation[2] = -1;   // (Eden's ResetQuaternion: {0, 0, -1, 0})
    m_Reported[2] = -1;
    m_Up[2] = 1;
    m_State.accel[2] = -1;
    m_State.direction[0] = m_State.direction[4] = m_State.direction[8] = 1;
}

/// Eden's swap of the axes, in rad/s
void MotionFilter::GetFilterRate(const float (&gyro)[3], float (&rate)[3]) const {
    rate[0] = m_IsAccelerometerOnly ? 0 : gyro[1] * kTau;
    rate[1] = m_IsAccelerometerOnly ? 0 : -gyro[0] * kTau;
    rate[2] = m_IsAccelerometerOnly ? 0 : -gyro[2] * kTau;
}

/// Mahony's filter on the real orientation, Eden's UpdateOrientation (gain 10: the settling of
/// SetOrientationFromAccelerometer). The feedback it added to the rate is in `correction` (rad/s, the filter's frame), so
/// that the reported orientation can lose the same drift
void MotionFilter::Correct(const float (&accel)[3], const float (&gyro)[3], float period, float gain, float (&correction)[3]) {
    const float q1 = m_Orientation[3], q2 = m_Orientation[0], q3 = m_Orientation[1], q4 = m_Orientation[2];
    const float length = Length(accel);
    float rate[3];
    GetFilterRate(gyro, rate);
    if (gain > 1) rate[0] = rate[1] = rate[2] = 0;
    correction[0] = correction[1] = correction[2] = 0;
    if ((length >= 0.75f && length <= 1.25f) || gain > 1) {
        const float ax = -accel[0] / length, ay = accel[1] / length, az = -accel[2] / length;
        const float vx = 2.0f * (q2 * q4 - q1 * q3);
        const float vy = 2.0f * (q1 * q2 + q3 * q4);
        const float vz = q1 * q1 - q2 * q2 - q3 * q3 + q4 * q4;
        const float error[3] = {az * vx - ax * vz, ay * vz - az * vy, ax * vy - ay * vx};
        Copy(m_Error, error);
        if (gain <= 1 && Length(error) >= 0.05f) {
            for (int i = 0; i < 3; ++i) m_ErrorSum[i] += error[i];
        } else if (gain <= 1) {
            std::memset(m_ErrorSum, 0, sizeof(m_ErrorSum));
        }
        const float kp = 0.3f, ki = 0.005f;
        const float wp = gain > 1 ? 10 : m_IsAccelerometerOnly ? 35 : 1, wi = gain > 1 ? 5 : m_IsAccelerometerOnly ? 10 : 1;
        for (int i = 0; i < 3; ++i) correction[i] = wp * kp * error[i] + wi * ki * m_ErrorSum[i];
    }
    for (int i = 0; i < 3; ++i) rate[i] += correction[i];
    Integrate(m_Orientation, rate, period);
}

/// Stillness: a short window's spread of both sensors, and about 1 G. While it lasts, the gyroscope's mean is its bias
void MotionFilter::LearnBias(const float (&accel)[3], const float (&gyro)[3], float interval, float length) {
    if (!m_HasReading) {
        Copy(m_GyroMean, gyro);
        Copy(m_AccelMean, accel);
        m_GyroVariance = 0.01f;
        m_AccelVariance = 0.01f;
        m_LengthMean = length;
        m_HasReading = true;
    } else if (interval > 0) {
        const float k = interval / (kWindowSeconds + interval);
        float gyroSpread = 0, accelSpread = 0;
        for (int i = 0; i < 3; ++i) {
            const float dg = (gyro[i] - m_GyroMean[i]) * kTau, da = accel[i] - m_AccelMean[i];
            m_GyroMean[i] += (gyro[i] - m_GyroMean[i]) * k;
            m_AccelMean[i] += da * k;
            gyroSpread += dg * dg;
            accelSpread += da * da;
        }
        m_GyroVariance += (gyroSpread - m_GyroVariance) * k;
        m_AccelVariance += (accelSpread - m_AccelVariance) * k;
        m_LengthMean += (length - m_LengthMean) * k;
    }
    const bool isStill = m_GyroVariance < kStillGyro * kStillGyro && m_AccelVariance < kStillAccel * kStillAccel &&
                         m_LengthMean > 0.9f && m_LengthMean < 1.1f;
    m_StillSeconds = isStill ? m_StillSeconds + interval : 0;
    if (m_StillSeconds >= kStillSeconds && interval > 0) {   // (fast at first, then slowly)
        const float k = interval / ((m_Bias.seconds < 2 ? 0.25f : 3.0f) + interval);
        for (int i = 0; i < 3; ++i) m_Bias.rate[i] += (m_GyroMean[i] - m_Bias.rate[i]) * k;
        m_Bias.seconds += interval;
    }
}

/// Eden's ResetOrientation: a filter that lost track (its error over 0.1) is set again from the accelerometer once the pad
/// has lain face up and still for 900 readings
void MotionFilter::RecoverWhenLost(const float (&accel)[3], const float (&gyro)[3], float length) {
    if (!(Length(m_Error) >= 0.1f) || m_IsAccelerometerOnly) return;
    if (!(Length(gyro) < 0.05f && length > 0.9f && length < 1.1f && accel[2] <= -0.9f)) {
        m_LostReadings = 0;
        return;
    }
    if (++m_LostReadings <= 900) return;
    m_Orientation[0] = m_Orientation[1] = m_Orientation[3] = 0;
    m_Orientation[2] = -1;
    std::memset(m_ErrorSum, 0, sizeof(m_ErrorSum));
    float correction[3];
    for (int i = 0; i < 100 && Length(m_Error) >= 0.01f; ++i) Correct(accel, gyro, 0.015f, 10, correction);
    Copy(m_Reported, m_Orientation);
    m_LostReadings = 0;
}

bool MotionFilter::Update(const float (&accel)[3], const float (&gyro)[3], float interval, const MotionTuning& tuning) {
    if (!(interval >= 0)) interval = 0;
    if (m_HasReading && std::memcmp(accel, m_LastAccel, sizeof(accel)) == 0 && std::memcmp(gyro, m_LastGyro, sizeof(gyro)) == 0) {
        m_PendingInterval += interval;
        return false;
    }
    Copy(m_LastAccel, accel);
    Copy(m_LastGyro, gyro);
    interval += m_PendingInterval;
    m_PendingInterval = 0;

    // The Switch's frame and units (Eden's sdl_driver.cpp), clamped as Eden clamps them
    float a[3] = {-accel[0] / kGravity, accel[2] / kGravity, -accel[1] / kGravity};
    float g[3] = {gyro[0] / kTau, -gyro[2] / kTau, gyro[1] / kTau};
    for (float& axis : a) axis = Clamp(axis, 7);
    const float length = Length(a);

    LearnBias(a, g, interval, length);
    for (int i = 0; i < 3; ++i) g[i] = Clamp(g[i] - m_Bias.rate[i], 5);
    if (Length(g) < (m_Threshold > 0 ? m_Threshold : kThresholdStandard)) {
        g[0] = g[1] = g[2] = 0;
    } else {
        m_IsAccelerometerOnly = false;
    }

    // The turn and the tilt: the angular velocity's part about the world's up, and the rest, each tuned (the up from the
    // accelerometer, smoothed)
    if (length > 0.65f && length < 1.35f) {
        const float k = interval / (0.1f + interval);
        for (int i = 0; i < 3; ++i) m_Up[i] += (-a[i] / length - m_Up[i]) * k;
        const float n = Length(m_Up);
        if (n > 0.001f) {
            for (float& axis : m_Up) axis /= n;
        }
    }
    float tuned[3];   // (what the game is handed; g stays real for the filter)
    const float turn = g[0] * m_Up[0] + g[1] * m_Up[1] + g[2] * m_Up[2];
    for (int i = 0; i < 3; ++i) tuned[i] = tuning.turn * turn * m_Up[i] + tuning.tilt * (g[i] - turn * m_Up[i]);

    if (interval > kLongestInterval) interval = 0;
    for (int i = 0; i < 3; ++i) m_State.rotation[i] += tuned[i] * interval;
    RecoverWhenLost(a, g, length);
    if (interval > 0) {
        // The real filter, then the reported orientation: the tuned rates plus the real filter's correction, so it loses the
        // gyroscope's drift but keeps a scaled or inverted move (gravity pulls the real one only). While only the
        // accelerometer has been seen the two settle together
        const bool isSettling = m_IsAccelerometerOnly;
        float correction[3];
        Correct(a, g, interval, 1, correction);
        if (isSettling) {
            Copy(m_Reported, m_Orientation);
        } else {
            // The tuning in the world's frame: the real rate taken to the world by the real orientation, its vertical part
            // (the turn) and the rest (the tilt) scaled, and brought back to the pad by the reported one, so a scaled turn
            // while tilted turns the reported one about its own vertical and does not tip it. Both matrices take the world
            // to the pad: their third column is the world's up seen from the pad
            float real[9], reported[9], world[3], local[3], rate[3];
            ToDirection(m_Orientation, real);
            ToDirection(m_Reported, reported);
            for (int i = 0; i < 3; ++i) world[i] = real[i] * g[0] + real[3 + i] * g[1] + real[6 + i] * g[2];
            world[0] *= tuning.tilt;
            world[1] *= tuning.tilt;
            world[2] *= tuning.turn;
            for (int i = 0; i < 3; ++i) {
                local[i] = reported[3 * i] * world[0] + reported[3 * i + 1] * world[1] + reported[3 * i + 2] * world[2];
            }
            GetFilterRate(local, rate);
            for (int i = 0; i < 3; ++i) rate[i] += correction[i];
            Integrate(m_Reported, rate, interval);
        }
    }
    Copy(m_State.accel, a);
    Copy(m_State.gyro, tuned);
    ToDirection(m_Reported, m_State.direction);
    return true;
}

}  // namespace host::media
