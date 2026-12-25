#include "audio_I3dl2Effect.h"

#include <cmath>

#include "audio_FixedPoint.h"
#include "host/host_Log.h"

namespace nn::audio::detail {

namespace {

constexpr f32 kRate = kSampleRate;
constexpr int kMostEarly = 400;   ///< ms

/// The part of the late sound's time that an echo comes after, and its gain
constexpr f32 kTapTimes[20] = {0.017136f, 0.059154f, 0.161733f, 0.390186f, 0.425262f, 0.455411f, 0.689737f, 0.74591f, 0.833844f, 0.859502f,
                               0.0f, 0.075024f, 0.168788f, 0.299901f, 0.337443f, 0.371903f, 0.599011f, 0.716741f, 0.817859f, 0.851664f};
constexpr f32 kTapGains[20] = {0.670958f, 0.610273f, 1.0f, 0.356801f, 0.683607f, 0.659781f, 0.519391f, 0.24712f, 0.459452f, 0.450214f,
                               0.641963f, 0.54879f, 0.929252f, 0.382704f, 0.728672f, 0.697942f, 0.546396f, 0.245628f, 0.452136f, 0.440424f};
constexpr int kFirstEcho = 10;   ///< (the one that has no time of its own)

constexpr f32 kLeastDelays[4] = {5, 6, 13, 14}, kMostDelays[4] = {45.7042007f, 82.7817001f, 149.938293f, 271.575806f};   ///< ms, by the density
constexpr int kAllPassDelays[4][2] = {{17, 19}, {13, 11}, {9, 10}, {7, 6}};   ///< ms
constexpr int kCentreDelay = 5;                                               ///< ms

/// Cut, and held at the ends of the range
s32 ToWhole(f32 value) {
    if (std::isnan(value)) host::Fatal("nn::audio: the I3DL2 reverb has a value that is no number");
    if (value >= 2147483648.0f) return INT32_MAX;
    return value <= -2147483648.0f ? INT32_MIN : static_cast<s32>(value);
}
s32 ToQ14(f32 value) { return ToWhole(value * 16384.0f); }
/// Of a time in ms
int GetSamples(f32 time) { return q14::Round((static_cast<s64>(ToQ14(time)) * ((kSampleRate / 1000) << 14)) >> 14); }
constexpr int GetSamples(int time) { return time * (kSampleRate / 1000); }

f32 GetPowerOf10(f32 exponent) { return q14::ToFloat(q14::PowerOf10(ToQ14(exponent))); }
/// Of the sum of two gains in mB
f32 GetGain(f32 first, f32 second) { return GetPowerOf10(std::fmin(first + second, 5000.0f) / 2000.0f); }

}  // namespace

// ---- the lines ----

void I3dl2ReverbEffect::Way::SetDelay(int samples) {
    const int size = static_cast<int>(m_Samples.size());
    if (samples < 0 || samples >= size) return;
    m_Delay = samples;
    m_WriteAt = (m_ReadAt + samples) % size;
}

f32 I3dl2ReverbEffect::Line::Filter(f32 sample) {
    const f32 value = std::fma(in, sample, state);
    state = std::fma(lastOut, value, lastIn * sample);
    return value;
}

f32 I3dl2ReverbEffect::Line::Diffuse(f32 sample, f32 gain) {
    f32 allPassGain = gain;
    for (Way& way : allPasses) {
        const f32 passed = way.Read(), kept = std::fma(-passed, allPassGain, sample);
        way.Write(kept);
        sample = std::fma(kept, allPassGain, passed);
        allPassGain = gain * -0.9f;
    }
    delay.Write(sample);
    return sample;
}

I3dl2ReverbEffect::I3dl2ReverbEffect(int onMix, int channelCount) : MixEffect(kTag, onMix, channelCount), m_Early(GetSamples(kMostEarly) + 1), m_Centre(GetSamples(kCentreDelay)) {
    for (int i = 0; i < kLines; ++i) {
        m_Lines[i].delay = Way(GetSamples(kMostDelays[i]));
        for (int k = 0; k < 2; ++k) m_Lines[i].allPasses[k] = Way(GetSamples(kAllPassDelays[i][k]));
    }
}

void I3dl2ReverbEffect::Clear() {
    m_Damped = 0;
    m_Early.Clear(), m_Centre.Clear();
    for (Line& line : m_Lines) {
        line.delay.Clear(), line.allPasses[0].Clear(), line.allPasses[1].Clear();
        line.state = 0;
    }
}

// ---- the parameters ----

void I3dl2ReverbEffect::Update() {
    m_IsChanged = false;
    UpdateLowPass();
    const int most = m_Early.GetCapacity() - 1;
    const f32 late = std::fma(m_Parameters.lateDelay, 0.9998f, 0.02f) * 1000.0f;
    for (int i = 0; i < kTaps; ++i) m_TapDelays[i] = std::clamp(GetSamples(std::fma(late, kTapTimes[i], m_Parameters.reflectionDelay * 1000.0f)), 0, most);
    m_LateDelay = std::clamp(GetSamples((m_Parameters.reflectionDelay + m_Parameters.lateDelay) * 1000.0f), 0, most);
    m_EarlyGain = GetGain(m_Parameters.room, m_Parameters.reflections);
    m_LateGain = GetGain(m_Parameters.room, m_Parameters.reverb);
    m_AllPassGain = m_Parameters.diffusion * 0.6f * 0.01f;
    for (int i = 0; i < kLines; ++i) UpdateLine(i);
}

/// One pole, with the room's gain at the reference frequency
void I3dl2ReverbEffect::UpdateLowPass() {
    constexpr f32 kMostLast = 0.99722546f;
    const f32 gain = GetPowerOf10(m_Parameters.roomHf / 2000.0f);
    m_LowPassIn = 1, m_LowPassLast = 0;
    if (gain >= 1.0f) return;
    const f32 cosine = q14::ToFloat(q14::Sine(static_cast<s32>(static_cast<u32>(ToQ14(m_Parameters.hfReference * 256.0f / kRate)) + q14::kQuarterTurn)));
    const f32 middle = std::fma(gain * -2.0f, cosine, 2.0f), rest = 1.0f - gain;
    const f32 root = q14::ToFloat(q14::SquareRoot(ToQ14(std::fma(middle, middle, rest * -4.0f * rest))));
    m_LowPassLast = std::fmin((middle - root) / (rest + rest), kMostLast);
    m_LowPassIn = 1.0f - m_LowPassLast;
}

/// What is left after one way round: -60 dB after the decay time, and for the high frequencies after a part of it
void I3dl2ReverbEffect::UpdateLine(int index) {
    constexpr f32 kMost = 0.7071f;
    Line& line = m_Lines[index];
    line.delay.SetDelay(GetSamples(std::fma(m_Parameters.density / 100.0f, kMostDelays[index] - kLeastDelays[index], kLeastDelays[index])));
    const f32 round = static_cast<f32>(line.allPasses[0].GetDelay() + line.delay.GetDelay() + line.allPasses[1].GetDelay());
    const f32 low = round * -60.0f / (m_Parameters.decay * kRate), high = low / m_Parameters.hfDecayRatio;
    const f32 ratio = GetPowerOf10((high - low) / 40.0f), gain = GetPowerOf10((low + high) / 40.0f) * kMost;
    const s32 angle = ToQ14(m_Parameters.hfReference * 0.5f * 128.0f / kRate);
    const f32 cotangent = q14::ToFloat(q14::Sine(static_cast<s32>(static_cast<u32>(angle) + q14::kQuarterTurn))) / q14::ToFloat(q14::Sine(angle));
    const f32 sum = ratio + cotangent;
    line.lastOut = (cotangent - ratio) / sum;
    line.in = gain * std::fma(cotangent, ratio, 1.0f) / sum;
    line.lastIn = gain * std::fma(-cotangent, ratio, 1.0f) / sum;
}

// ---- a sample ----

void I3dl2ReverbEffect::ApplyTo(int count, const s32 (&in)[kMostInputs], s32 (&out)[kMostInputs]) {
    f32 taps[kTaps];
    for (int i = 0; i < kTaps; ++i) taps[i] = m_Early.ReadBack(m_TapDelays[i] + 1);
    const f32 late = m_Early.ReadBack(m_LateDelay + 1) * m_LateGain;

    s32 sum = 0;   // (a sum that is too large comes round, as the SDK's)
    for (int channel = 0; channel < count; ++channel) sum = static_cast<s32>(static_cast<u32>(sum) + static_cast<u32>(in[channel]));
    m_Damped = std::fma(m_LowPassLast, m_Damped, static_cast<f32>(sum) / 65536.0f * m_LowPassIn);
    m_Early.Write(m_Damped);

    f32 lines[kLines];
    for (int i = 0; i < kLines; ++i) lines[i] = m_Lines[i].Filter(m_Lines[i].delay.Read());
    const f32 into[kLines] = {late + (lines[1] + lines[2]), late + (-lines[0] - lines[3]), late + (lines[0] - lines[3]), late + (lines[1] - lines[2])};
    for (int i = 0; i < kLines; ++i) lines[i] = m_Lines[i].Diffuse(into[i], m_AllPassGain);

    // The echoes by speaker. (the first one is added last when it comes at once)
    const bool isFirstLast = m_TapDelays[kFirstEcho] < 4;
    const auto add = [&](std::initializer_list<int> which) {
        f32 echoes = 0;
        for (const int tap : which) {
            if (tap != kFirstEcho || !isFirstLast) echoes = std::fma(taps[tap], kTapGains[tap], echoes);
        }
        return echoes;
    };
    const auto addWithFirst = [&](std::initializer_list<int> which) { return isFirstLast ? std::fma(taps[kFirstEcho], kTapGains[kFirstEcho], add(which)) : add(which); };
    f32 echoes[kMostInputs] = {}, tails[kMostInputs] = {};
    switch (count) {
        case 1:
            echoes[0] = addWithFirst({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19});
            break;
        case 2:
            echoes[0] = add({0, 1, 2, 7, 8, 9, 13, 14, 15, 16}), echoes[1] = addWithFirst({3, 4, 5, 6, 10, 11, 12, 17, 18, 19});
            tails[0] = lines[0], tails[1] = lines[1];
            break;
        case 4:
            echoes[0] = add({0, 1, 2, 13, 14, 15, 16}), echoes[1] = addWithFirst({3, 4, 5, 6, 10, 11, 12});
            echoes[2] = add({7, 8, 9}), echoes[3] = add({17, 18, 19});
            for (int i = 0; i < 4; ++i) tails[i] = lines[i];
            break;
        default:   // front left, right, centre, low, rear left, right
            echoes[0] = add({1, 2, 13, 14, 15, 16}), echoes[1] = addWithFirst({3, 4, 5, 6, 10, 11, 12});
            echoes[2] = taps[0] * kTapGains[0];
            echoes[4] = add({7, 8, 9}), echoes[5] = add({17, 18, 19});
            echoes[3] = echoes[0] + echoes[1] + echoes[2] + echoes[4] + echoes[5];
            tails[0] = lines[0], tails[1] = lines[1], tails[3] = tails[5] = lines[3], tails[4] = lines[2];
            tails[2] = m_Centre.Read();
            m_Centre.Write((lines[2] - lines[3]) * 0.5f);
    }
    for (int channel = 0; channel < count; ++channel) {
        constexpr s32 kMost = 1 << 23;
        f32 value = std::fma(echoes[channel], m_EarlyGain, static_cast<f32>(in[channel]) / 65536.0f * m_Parameters.dry);
        if (count == 1) value += lines[0] + lines[1];
        else value += tails[channel];
        out[channel] = std::clamp(ToWhole(value * 65536.0f), -kMost, kMost - 1);
    }
}

void I3dl2ReverbEffect::Apply(std::span<Frame> buffers) {
    if (m_IsNew || m_IsChanged) Update();
    if (m_IsNew) m_IsNew = false, Clear();
    const int count = GetChannelCount();
    if (count != 1 && count != 2 && count != 4 && count != 6) return PassThrough(buffers);

    Samples samples[kMostInputs];
    for (int channel = 0; channel < count; ++channel) Read(buffers, channel, samples[channel]);
    for (int i = 0; i < kFrameSamples; ++i) {
        s32 in[kMostInputs] = {}, out[kMostInputs];
        for (int channel = 0; channel < count; ++channel) in[channel] = samples[channel][i];
        ApplyTo(count, in, out);
        for (int channel = 0; channel < count; ++channel) samples[channel][i] = out[channel];
    }
    for (int channel = 0; channel < count; ++channel) Write(buffers, channel, samples[channel]);
}

}  // namespace nn::audio::detail
