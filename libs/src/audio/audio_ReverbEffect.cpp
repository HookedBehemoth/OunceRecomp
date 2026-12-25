#include "audio_ReverbEffect.h"

#include <array>
#include <cmath>

#include "audio_FixedPoint.h"

namespace nn::audio::detail {

namespace {

using q14::Divide;
using q14::Multiply;
constexpr s32 kOne = q14::kOne;

/// q14 ms, by mode: the tables that the SDK's UpdateReverbEffectParameter reads
constexpr s32 kEarlyDelays[ReverbEffect::kEarlyModes][11] = {   // (the last: of the late sound)
    {0, 57344, 45875, 63897, 44236, 219545, 129433, 137625, 162201, 196608, 204800},
    {0, 193331, 90112, 183500, 170393, 624230, 363724, 484966, 347340, 406323, 655360},
    {0, 679936, 335872, 676659, 0, 483328, 553779, 740556, 766771, 0, 819200},
    {542310, 709427, 373555, 620953, 244121, 578355, 293273, 560332, 0, 709427, 819200},
    {},
};
constexpr s32 kEarlyGains[ReverbEffect::kEarlyModes][10] = {
    {11468, 11141, 11468, 11141, 11468, 11141, 11468, 11141, 11141, 11141},
    {11468, 11141, 11468, 11141, 11468, 11141, 11141, 11141, 11141, 11141},
    {8192, 11468, 11468, 11141, 8192, 11141, 11141, 11468, 11141, 0},
    {15237, 15073, 14254, 14090, 15400, 13271, 13107, 12615, 12451, 10649},
    {},
};
constexpr s32 kLateDelays[ReverbEffect::kLateModes][4] = {
    {883970, 1297491, 1904456, 2140001}, {883970, 1297491, 1904456, 2795361}, {81920, 163840, 81920, 163840}, {770539, 1163264, 1687552, 2785280}, {883970, 1297491, 1904456, 2795361}};
constexpr s32 kAllPassDelays[ReverbEffect::kLateModes][4] = {
    {114688, 147456, 212992, 278528}, {114688, 147456, 212992, 278528}, {16384, 16384, 16384, 16384}, {114688, 114688, 212992, 147456}, {114688, 147456, 212992, 278528}};
constexpr int kMostPredelay = 350, kCentreDelay = 5;   ///< ms

/// Of a time in q14 ms
constexpr int GetSamples(s64 time) { return q14::Round((time * ((kSampleRate / 1000) << 14)) >> 14); }

/// 10^x, from a table with what is between its points on a line
s32 PowerOf10(s32 x) {
    constexpr s32 kLeast = -0x15332;
    static const std::array<s32, 257> s_Table = [] {
        std::array<s32, 257> table;
        for (int i = 0; i < 257; ++i) table[static_cast<size_t>(i)] = static_cast<s32>(1073741824.0 * std::pow(10.0, -5.3 * i / 255));
        return table;
    }();
    if (x >= 0) return kOne;
    if (x < kLeast) return 0;
    const s64 at = static_cast<s64>(x) * -791378;   // (the table's points for each 1 of x, q14)
    const size_t index = static_cast<size_t>(at >> 28);
    const s32 part = static_cast<s32>(at >> 14) & (kOne - 1), from = s_Table[index], step = s_Table[index + 1] - from;
    return (from + Multiply(step, part)) >> 16;
}

/// Newton's, seven steps at most
s32 SquareRoot(s32 value) {
    if (value == 0) return 0;
    s32 root = value;
    if (value >= 2 * kOne) root = value >> 1;
    else if (value <= 0x10) root = value << 6;
    else if (value <= 0x40) root = value << 5;
    else if (value <= 0x100) root = value << 4;
    else if (value <= 0x400) root = value << 3;
    else if (value <= 0x1000) root = value << 2;
    else if (value <= 0x2000) root = value << 1;
    for (int i = 0; i < 7; ++i) {
        const s32 next = (Divide(value, root) + root) >> 1;
        if (next == root) break;
        root = next;
    }
    return root;
}

}  // namespace

ReverbEffect::ReverbEffect(int onMix, int channelCount) : MixEffect(kTag, onMix, channelCount), m_Early(GetSamples(kMostPredelay << 14)), m_Centre(GetSamples(kCentreDelay << 14)) {
    constexpr int kLongest = 1;   // (the late mode with the longest lines)
    for (int i = 0; i < kLines; ++i) {
        m_Lines[i].delay = DelayLine(GetSamples(kLateDelays[kLongest][i]));
        m_Lines[i].allPass = DelayLine(GetSamples(kAllPassDelays[kLongest][i]));
    }
}

void ReverbEffect::Update() {
    m_IsChanged = false;
    const s32* pDelays = kEarlyDelays[m_Parameters.earlyMode];
    const int most = m_Early.GetCapacity();
    const auto getDelay = [&](int i) { return static_cast<int>(std::clamp<s64>(GetSamples(static_cast<s64>(pDelays[i]) + m_Parameters.predelay), 0, most)); };
    for (int i = 0; i < kTaps; ++i) {
        m_TapDelays[i] = std::min(getDelay(i) + 1, most);
        m_TapGains[i] = Multiply(m_Parameters.early, kEarlyGains[m_Parameters.earlyMode][i]);
    }
    if (GetChannelCount() == 2) m_TapGains[4] >>= 1, m_TapGains[5] >>= 1;
    m_LateDelay = std::min(getDelay(10) + 1, most);
    UpdateLate();
}

void ReverbEffect::UpdateLate() {
    constexpr s32 kCosine = 0x32c5;   // (of the angle that 5 kHz turn by in a sample)
    for (int i = 0; i < kLines; ++i) {
        Line& line = m_Lines[i];
        line.delay.SetLength(GetSamples(kLateDelays[m_Parameters.lateMode][i]));
        line.allPass.SetLength(GetSamples(kAllPassDelays[m_Parameters.lateMode][i]));
        line.allPassGain = Multiply(kOne - m_Parameters.coloration, 0x2666);
        line.last = 0;

        // What is left after one way through the line: 1/1000 (-60 dB) after the decay time. The high frequencies' part by a pole
        const s32 lineSamples = (line.delay.GetLength() + line.allPass.GetLength()) * -3 * kOne;
        const s32 decaySamples = Multiply((kSampleRate / 1000) << 14, m_Parameters.decay);
        const s32 decay = Divide(lineSamples, decaySamples), ratio = m_Parameters.hfDecayRatio;
        line.damping = 0;
        if (ratio < 0x3fae) {   // (0.995)
            const s32 high = PowerOf10(Multiply(Divide(decay, 10 * kOne), Divide(Divide(kOne, ratio) * 2 - 2 * kOne, 100 * kOne))), rest = kOne - high;
            if (rest != 0) {
                const s32 middle = 2 * kOne - Multiply(kCosine, high << 1);
                const s32 root = SquareRoot(static_cast<s32>(Multiply(middle, middle) - (((static_cast<s64>(rest) * rest) >> 12) & ~s64{3})));
                line.damping = Divide(middle - root, rest * 2);
            }
        }
        line.gain = Multiply(Multiply(PowerOf10(Divide(decay, 1000 * kOne)), kOne - line.damping), 0x2d41);
    }
}

void ReverbEffect::Apply(std::span<Frame> buffers) {
    if (m_IsNew) {
        m_IsNew = false;
        Update();
        m_Early.Clear(), m_Centre.Clear();
        for (Line& line : m_Lines) line.delay.Clear(), line.allPass.Clear();
    } else if (m_IsChanged) {
        Update();
    }
    const int count = GetChannelCount();
    if (count != 1 && count != 2 && count != 4 && count != 6) return PassThrough(buffers);

    Samples samples[kMostInputs];
    for (int channel = 0; channel < count; ++channel) Read(buffers, channel, samples[channel]);
    for (int i = 0; i < kFrameSamples; ++i) {
        s32 taps[kTaps];
        for (int tap = 0; tap < kTaps; ++tap) taps[tap] = Multiply(m_TapGains[tap], m_Early.ReadBack(m_TapDelays[tap]));

        s64 in = 0;
        if (count == 6) {   // (summed, then cut; the others' parts are cut each)
            for (int channel = 0; channel < count; ++channel) in += samples[channel][i];
            in = Multiply(m_Parameters.reverb, in * 64);
        } else {
            for (int channel = 0; channel < count; ++channel) in += Multiply(m_Parameters.reverb, static_cast<s64>(samples[channel][i]) * 64);
        }
        m_Early.Write(static_cast<s32>(in));

        // The four lines into each other
        const s32 late = Multiply(m_Parameters.late, m_Early.ReadBack(m_LateDelay));
        for (Line& line : m_Lines) line.last = Multiply(line.damping, line.last) + Multiply(line.delay.Read(), line.gain);
        const s32 l0 = m_Lines[0].last, l1 = m_Lines[1].last, l2 = m_Lines[2].last, l3 = m_Lines[3].last;
        const s32 into[kLines] = {late + l1 + l2, late - l0 - l3, late + l0 - l3, late + l1 - l2};
        s32 out[kLines];
        for (int k = 0; k < kLines; ++k) {
            Line& line = m_Lines[k];
            const s32 passed = line.allPass.Read(), kept = into[k] - Multiply(passed, line.allPassGain);
            line.allPass.Write(kept);
            out[k] = passed + Multiply(line.allPassGain, kept);
            line.delay.Write(out[k]);
        }

        s32 wet[kMostInputs] = {};
        switch (count) {
            case 1:
                for (const s32 tap : taps) wet[0] += tap;
                for (const s32 line : out) wet[0] += line;
                break;
            case 2:
                wet[0] = taps[0] + taps[1] + taps[4] + taps[6] + taps[7] + out[0] + out[2];
                wet[1] = taps[2] + taps[3] + taps[5] + taps[8] + taps[9] + out[1] + out[3];
                break;
            case 4:
                wet[0] = taps[0] + taps[1] + taps[4] + out[0], wet[1] = taps[2] + taps[3] + taps[5] + out[1];
                wet[2] = taps[6] + taps[7] + out[2], wet[3] = taps[8] + taps[9] + out[3];
                break;
            default: {   // front left, right, centre, low, rear left, right
                s32 all = 0;
                for (const s32 tap : taps) all += tap;
                wet[0] = taps[0] + taps[1] + out[0], wet[1] = taps[2] + taps[3] + out[1];
                wet[2] = taps[4] + taps[5] + m_Centre.Read();
                wet[3] = Multiply(all, 0xccc) + out[3];
                wet[4] = taps[6] + taps[7] + out[2], wet[5] = taps[8] + taps[9] + out[3];
                m_Centre.Write((out[2] - out[3]) >> 1);
            }
        }
        for (int channel = 0; channel < count; ++channel) {
            samples[channel][i] = Multiply(m_Parameters.dry, samples[channel][i]) + (Multiply(m_Parameters.out, wet[channel]) >> 6);
        }
    }
    for (int channel = 0; channel < count; ++channel) Write(buffers, channel, samples[channel]);
}

}  // namespace nn::audio::detail
