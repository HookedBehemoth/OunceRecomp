// The effects on a mix. The delay and the two reverbs against the SDK's own processing: what its functions (nn::audio::ProcessAuxDelay,
// ProcessAuxReverb and ProcessAuxI3dl2Reverb, run outside the game with tools/re/emu.py) made of the same noise, as a hash of every sample
#include <cmath>
#include <iterator>
#include <vector>

#include "src/audio/audio_AuxEffect.h"
#include "src/audio/audio_BiquadEffect.h"
#include "src/audio/audio_DelayEffect.h"
#include "src/audio/audio_FixedPoint.h"
#include "src/audio/audio_I3dl2Effect.h"
#include "src/audio/audio_ReverbEffect.h"
#include "test_harness.h"

using namespace nn::audio;
using namespace nn::audio::detail;

namespace {

constexpr int kChannelCounts[] = {1, 2, 4, 6};
constexpr int kFrames = 40, kChangeAt = 20;   ///< (then the next parameters)

/// The hash of what an effect makes of the noise; change(effect) before the frame kChangeAt
template <typename Effect, typename F>
u64 Hash(Effect& effect, int channelCount, F change) {
    u32 noise = 12345;
    u64 hash = 0xCBF29CE484222325;
    std::vector<Frame> buffers(static_cast<size_t>(channelCount));
    for (int frame = 0; frame < kFrames; ++frame) {
        if (frame == kChangeAt) change(effect);
        for (Frame& buffer : buffers) {
            for (f32& sample : buffer.samples) {
                noise = noise * 1103515245 + 12345;
                sample = static_cast<f32>(static_cast<s32>((noise >> 16) & 0x7FFF) - 16384) / 32768.0f;
            }
        }
        effect.Process(buffers);
        for (const Frame& buffer : buffers) {
            for (const f32 sample : buffer.samples) hash = (hash ^ static_cast<u32>(static_cast<s32>(sample * 32768.0f))) * 0x100000001B3;
        }
    }
    return hash;
}

struct ReverbCase {
    int earlyMode;
    f32 early, predelay;
    int lateMode;
    f32 late, decay, hfDecayRatio, coloration, reverb, out, dry;
};
constexpr ReverbCase kReverbs[] = {{0, 0.9f, 0, 0, 0.8f, 1.2f, 0.5f, 0.3f, 0.7f, 1, 1},
                                   {1, 0.6f, 12.5f, 1, 0.9f, 3.5f, 0.8f, 0, 0.5f, 0.8f, 0.5f},
                                   {2, 0.7f, 40, 2, 0.6f, 0.4f, 1, 0.9f, 0.9f, 0.7f, 0},
                                   {3, 0.5f, 300, 3, 1, 8, 0.2f, 0.5f, 0.3f, 1, 1},
                                   {4, 0, 0, 4, 1, 2.2f, 0.05f, 1, 1, 1, 0.25f}};
constexpr u64 kReverbHashes[4][5] = {
    {0xa26892a1a3a8e82bu, 0x83ffad57ce23c91au, 0xaff1fff33742291eu, 0x5c7d27ad80ccc75fu, 0x308ece1d18f18cffu},
    {0xeaad33f191b0658au, 0x35487f5eceaea1bau, 0xe7f98577ceb48af5u, 0x353a9a5e9b1bb93au, 0xda50612b3648dd6au},
    {0x5b048fde63b8c5cfu, 0x69903697251775ddu, 0xa1fbfc098bc8b57bu, 0xd979c64cee623569u, 0xc23dda81be23d5bau},
    {0xaf51fe3725dfccf3u, 0x550cd05874b6a6adu, 0x95ec5b5c2300a001u, 0x7a8b7affabc0cec6u, 0x3b9e8b8aa0bdd28du}};

void Set(ReverbEffect& reverb, const ReverbCase& from) {
    reverb.SetParameters({from.earlyMode, from.lateMode, q14::FromFloat(from.early), q14::FromFloat(from.predelay), q14::FromFloat(from.late), q14::FromFloat(from.decay),
                          q14::FromFloat(from.hfDecayRatio), q14::FromFloat(from.coloration), q14::FromFloat(from.reverb), q14::FromFloat(from.out), q14::FromFloat(from.dry)});
}

void TestReverb() {
    for (size_t count = 0; count < 4; ++count) {
        for (size_t i = 0; i < 5; ++i) {
            ReverbEffect reverb(0, kChannelCounts[count]);
            Set(reverb, kReverbs[i]);
            const u64 hash = Hash(reverb, kChannelCounts[count], [&](ReverbEffect& later) { Set(later, kReverbs[(i + 1) % 5]); });
            NN_TEST_CHECK(hash == kReverbHashes[count][i]);
            if (!(hash == kReverbHashes[count][i])) std::fprintf(stderr, "reverb %zu, %d channels: %llx\n", i, kChannelCounts[count], static_cast<unsigned long long>(hash));
        }
    }
}

constexpr I3dl2ReverbEffect::Parameters kI3dl2Reverbs[] = {
    {},
    {-1000, -100, -2602, 200, 1.49f, 0.007f, 0.011f, 0.83f, 100, 100, 5000, 1},
    {0, 0, 0, 0, 2.5f, 0, 0, 0.5f, 50, 0, 2000, 0},
    {-500, -6000, 300, -1500, 0.4f, 0.05f, 0.1f, 1.3f, 20, 30, 9000, 0.7f},
    {-300, -2500, -1000, 900, 12, 0.3f, 0.09f, 0.1f, 75, 80, 3000, 0.5f}};
constexpr u64 kI3dl2Hashes[4][5] = {
    {0xcacaaaa1f3b602efu, 0xb34f1cb8608ee92fu, 0x52acfa2b9820ff1u, 0x115c1705cac64e20u, 0xec34a5589895d051u},
    {0x31c2ed8e5aed7d1fu, 0x3172a70771e7eb16u, 0x5365a3fa4b9cfe29u, 0x358ccd364b50fee0u, 0xc2564d82dda830d9u},
    {0x44c36dfea257093bu, 0x6516df28c4f916e1u, 0xc8c7c5b355d87edu, 0xaabb042efba3b45cu, 0x3fac541b94083123u},
    {0x100d8380ec7a703bu, 0xfbb64a3c39eea563u, 0x82e154391a81c83du, 0x961c9f26b313ad1bu, 0x39172f8110a8f414u}};

void TestI3dl2Reverb() {
    for (size_t count = 0; count < 4; ++count) {
        for (size_t i = 0; i < 5; ++i) {
            I3dl2ReverbEffect reverb(0, kChannelCounts[count]);
            reverb.SetParameters(kI3dl2Reverbs[i]);
            const u64 hash = Hash(reverb, kChannelCounts[count], [&](I3dl2ReverbEffect& later) { later.SetParameters(kI3dl2Reverbs[(i + 1) % 5]); });
            NN_TEST_CHECK(hash == kI3dl2Hashes[count][i]);
            if (hash != kI3dl2Hashes[count][i]) std::fprintf(stderr, "I3DL2 reverb %zu, %d channels: %llx\n", i, kChannelCounts[count], static_cast<unsigned long long>(hash));
        }
    }
}

struct DelayCase {
    s64 time;   ///< ms
    f32 in, feedback, dry, channelSpread, lowPass;
};
constexpr DelayCase kDelays[] = {{20, 0.9f, 0.6f, 1, 0, 0}, {133, 0.5f, 0.95f, 0.7f, 0.5f, 0.4f}, {1, 1, 0.5f, 1, 1, 1}, {499, 1, 1, 0, 0.25f, 0.9f}};
constexpr u64 kDelayHashes[4][4] = {
    {0xe528945c411926fcu, 0x2a90dd07a6704db0u, 0x5c42cf29c1df9123u, 0x57cfa2269bee98beu},
    {0x1e73a21b08be0931u, 0x10689a0eb1d81842u, 0x52ca32f249718a75u, 0x3bc61d2bcfd93300u},
    {0x6e6877bcf6f03c8du, 0x1c8d8a9e4742bf56u, 0x8b241d2a3130c00bu, 0xb739c88c46864f55u},
    {0x54b8c522e70a8d5bu, 0x8cd8ad69bf76222fu, 0x419b681fc98c1730u, 0x3da319922a849f74u}};

void Set(DelayEffect& delay, const DelayCase& from) {
    delay.SetParameters({q14::FromFloat(from.in), q14::FromFloat(from.feedback), q14::FromFloat(from.dry), q14::FromFloat(from.channelSpread), q14::FromFloat(from.lowPass)});
}

void TestDelay() {
    for (size_t count = 0; count < 4; ++count) {
        for (size_t i = 0; i < 4; ++i) {
            DelayEffect delay(0, kChannelCounts[count], 500);
            delay.SetTime(kDelays[i].time);
            Set(delay, kDelays[i]);
            const u64 hash = Hash(delay, kChannelCounts[count], [&](DelayEffect& later) { Set(later, kDelays[(i + 1) % 4]); });
            NN_TEST_CHECK(hash == kDelayHashes[count][i]);
            if (!(hash == kDelayHashes[count][i])) std::fprintf(stderr, "delay %zu, %d channels: %llx\n", i, kChannelCounts[count], static_cast<unsigned long long>(hash));
        }
    }
    // Off: as it is, into the outputs; on again: without a past
    DelayEffect delay(0, 1, 500);
    const s8 input = 0, output = 1;
    delay.SetChannels(delay.MakeChannels(&input, &output, 1));
    delay.SetTime(5);
    delay.SetParameters({.in = q14::kOne});
    std::vector<Frame> buffers(2);
    const auto play = [&](f32 sample) {
        std::fill(std::begin(buffers[0].samples), std::end(buffers[0].samples), sample);
        buffers[1] = {};
        delay.Process(buffers);
        return buffers[1].samples[100];
    };
    NN_TEST_CHECK(play(0.5f) == 0.5f && play(0) == 0.5f);
    delay.SetEnabled(false);
    NN_TEST_CHECK(play(0.25f) == 0.25f && play(0) == 0);
    play(0.5f), delay.SetEnabled(true);
    NN_TEST_CHECK(play(0.25f) == 0.25f && play(0) == 0.25f);
}

struct Life {
    f32 loudest, last;   ///< in the noise and after it; in the last quarter of a second
};
/// A second of noise, up to a half, and silence after it
template <typename Effect>
Life Play(Effect& effect, int channelCount, int secondsOfSilence) {
    Life life = {};
    u32 noise = 12345;
    const int frames = (1 + secondsOfSilence) * 200;
    std::vector<Frame> buffers(static_cast<size_t>(channelCount));
    for (int frame = 0; frame < frames; ++frame) {
        for (Frame& buffer : buffers) {
            for (f32& sample : buffer.samples) {
                noise = noise * 1103515245 + 12345;
                sample = frame < 200 ? static_cast<f32>(static_cast<s32>((noise >> 16) & 0x7FFF) - 16384) / 32768.0f : 0.0f;
            }
        }
        effect.Process(buffers);
        for (const Frame& buffer : buffers) {
            for (const f32 sample : buffer.samples) {
                life.loudest = std::fmax(life.loudest, std::fabs(sample));
                if (frame >= frames - 50) life.last = std::fmax(life.last, std::fabs(sample));
            }
        }
    }
    return life;
}
/// Heard, not much louder than what went in, and gone (60 dB) at the end
void CheckLife(const char* pName, size_t index, const Life& life, f32 most) {
    const bool isGood = life.loudest > 0.01f && life.loudest < most && life.last < life.loudest / 1000;
    NN_TEST_CHECK(isGood);
    if (!isGood) std::fprintf(stderr, "%s %zu: %f, at the end %f\n", pName, index, static_cast<f64>(life.loudest), static_cast<f64>(life.last));
}

/// The values that the game sets, of its buses' settings
void TestGameValues() {
    constexpr I3dl2ReverbEffect::Parameters kRooms[] = {
        {-640, -400, -1398, -50, 6, 0, 0.002f, 1.3f, 90, 100, 4200, 0.4f},
        {-2000, -2000, -1000, 500, 2.6f, 0.205f, 0.024f, 1.788f, 71.403f, 80, 6266, 0},
        {-2000, -1000, -3684, -400, 1.4f, 0.053f, 0.02f, 1.788f, 41.372f, 74.054f, 5000, 0.8f},
        {-1500, -400, -2500, -100, 6, 0, 0.002f, 1.3f, 90, 100, 4200, 0},
        {-1000, -1800, -800, 800, 2.4f, 0.03f, 0.024f, 1.53f, 80, 100, 8000, 0},
        {-500, -500, 0, -250, 1, 0, 0, 1, 80, 70, 8000, 0},
        {-800, -2000, 0, 500, 0.8f, 0, 0, 0.7f, 50, 70, 4000, 0},
        {0, -4000, 0, 2000, 1.5f, 0, 0, 1, 100, 70, 2300, 0},
        {-800, -2000, 800, 1500, 4, 0.3f, 0.1f, 0.2f, 80, 60, 3500, 0},
        {0, -4420, 0, 2000, 2.2f, 0, 0, 0.76f, 62, 66, 4000, 0}};
    for (size_t i = 0; i < std::size(kRooms); ++i) {
        I3dl2ReverbEffect reverb(0, 6);
        reverb.SetParameters(kRooms[i]);
        CheckLife("I3DL2 reverb", i, Play(reverb, 6, 12), 4);
    }
    struct Voice {
        int channelCount;
        ReverbCase values;
    };
    constexpr Voice kVoices[] = {{2, {0, 0.21f, 20, 0, 0.18f, 1.8f, 0.5f, 0.5f, 1, 0.7f, 0.4f}},           // DekuTree
                                 {2, {1, 0, 0, 1, 0.2f, 1.9f, 0.7f, 1, 0.5f, 0.26f, 0.1f}},                // SageRoom, LargeRoom
                                 {2, {1, 0.17f, 0, 4, 0.43f, 1.5f, 0.8f, 0.22f, 0.6f, 0.3f, 0}},           // Phantom
                                 {1, {2, 0, 0, 4, 0.17f, 4, 0.1f, 0, 0.6f, 0.5f, 0.7f}},                   // SoundShower
                                 {2, {2, 0.36f, 150, 4, 0.3f, 3.5f, 0.1f, 0, 0.4f, 0.2f, 0.4f}},           // MedalGet
                                 {2, {1, 0.36f, 180, 4, 0.3f, 3.5f, 0.1f, 0, 0.5f, 0.25f, 0.4f}}};         // TwinrovaTransform
    for (size_t i = 0; i < std::size(kVoices); ++i) {
        ReverbEffect reverb(0, kVoices[i].channelCount);
        Set(reverb, kVoices[i].values);
        CheckLife("reverb", i, Play(reverb, kVoices[i].channelCount, 12), 1);
    }
    constexpr DelayCase kEchoes[] = {{400, 0.7f, 0.7f, 0.7f, 0.8f, 0}, {285, 0.85f, 0.4f, 0, 1, 0.3f}, {427, 0.6f, 0.5f, 1, 0.7f, 0.7f}};
    for (size_t i = 0; i < std::size(kEchoes); ++i) {
        DelayEffect delay(0, 6, 500);
        delay.SetTime(kEchoes[i].time);
        Set(delay, kEchoes[i]);
        CheckLife("delay", i, Play(delay, 6, 12), 2);
    }
    // Under water: a low pass, 800 Hz, Q 0.7 (the usual factors)
    const f64 angle = 2 * 3.14159265358979323846 * 800 / kSampleRate, width = std::sin(angle) / (2 * 0.7), sum = 1 + width;
    const f32 side = static_cast<f32>((1 - std::cos(angle)) / 2 / sum);
    BiquadEffect water(0);
    const s8 channels[] = {0, 1, 2, 3, 4, 5};
    water.SetChannels(water.MakeChannels(channels, channels, 6));
    water.SetParameter({true, {side, 2 * side, side}, {static_cast<f32>(2 * std::cos(angle) / sum), static_cast<f32>((width - 1) / sum)}});
    CheckLife("low pass", 0, Play(water, 6, 1), 0.5f);
}

/// Two channels, two frames in a ring: what the game has back is heard when the ring comes round
void TestAux() {
    AuxEffect aux(0, 24, 2 * 2 * kFrameSamples + 100);
    std::vector<Frame> buffers(3);
    const s8 inputs[] = {0, 1}, outputs[] = {1, 2};
    s32 samples[4 * kFrameSamples];
    NN_TEST_CHECK(aux.GetSampleCount() == 4 * kFrameSamples && aux.ReadSend(samples) == 0 && aux.WriteReturn(samples) == 0);
    aux.SetGameChannels(2);
    aux.SetChannels(aux.MakeChannels(inputs, outputs, 2));
    const auto play = [&](f32 first, f32 second) {
        std::fill(std::begin(buffers[0].samples), std::end(buffers[0].samples), first);
        std::fill(std::begin(buffers[1].samples), std::end(buffers[1].samples), second);
        aux.Process(buffers);
    };
    play(0.5f, 0.25f);
    NN_TEST_CHECK(buffers[0].samples[9] == 0.5f && buffers[1].samples[9] == 0 && buffers[2].samples[9] == 0);
    NN_TEST_CHECK(aux.ReadSend(samples) == 2 * kFrameSamples && samples[9] == 16384 && samples[kFrameSamples + 9] == 8192 && aux.ReadSend(samples) == 0);
    for (int i = 0; i < 2 * kFrameSamples; ++i) samples[i] /= 2;
    NN_TEST_CHECK(aux.WriteReturn({samples, 2 * kFrameSamples}) == 2 * kFrameSamples);
    play(0, 0);
    NN_TEST_CHECK(buffers[1].samples[9] == 0);
    play(0, 0);
    NN_TEST_CHECK(buffers[1].samples[9] == 0.25f && buffers[2].samples[9] == 0.125f);
    // Off: as it is; on again: from the rings' start
    aux.RewindGame(), aux.SetEnabled(false);
    play(0.125f, 0);
    NN_TEST_CHECK(buffers[1].samples[9] == 0.125f && buffers[2].samples[9] == 0.125f && aux.ReadSend(samples) == 0);
    aux.RewindGame(), aux.SetEnabled(true);
    play(0.75f, 0);
    NN_TEST_CHECK(aux.ReadSend(samples) == 2 * kFrameSamples && samples[0] == 24576);
    // The game may take it away once the renderer has had it off, and an update has said so
    aux.Publish(true);
    aux.asked.isEnabled = false, aux.SetEnabled(false), aux.Publish(true);
    NN_TEST_CHECK(!aux.IsRemovable());
    play(0, 0);
    NN_TEST_CHECK(!aux.IsRemovable());
    aux.Publish(true);
    NN_TEST_CHECK(aux.IsRemovable());
}

void TestBiquad() {
    BiquadEffect filter(0);
    const s8 input = 0, output = 1;
    filter.SetChannels(filter.MakeChannels(&input, &output, 1));
    filter.SetParameter({true, {0.5f, 0, 0}, {0.5f, 0}});
    std::vector<Frame> buffers(2);
    const auto play = [&](f32 first) {
        buffers[0] = {}, buffers[0].samples[0] = first;
        filter.Process(buffers);
    };
    play(1);
    NN_TEST_CHECK(buffers[1].samples[0] == 0.5f && buffers[1].samples[1] == 0.25f && buffers[1].samples[2] == 0.125f);
    filter.SetParameter({false, {0.5f, 0, 0}, {0.5f, 0}});
    play(0.75f);
    NN_TEST_CHECK(buffers[1].samples[0] == 0.75f && buffers[1].samples[1] == 0);
}

}  // namespace

int main() {
    NN_TEST_CHECK(q14::Divide(1280 << 14, 48 << 14) == 0x6AAAB && q14::Divide(-3, 0) == 0 && q14::Divide(-(5 << 14), 2 << 14) == -(5 << 13));
    TestReverb();
    TestI3dl2Reverb();
    TestDelay();
    TestGameValues();
    TestAux();
    TestBiquad();
    if (nn::test::g_Failures == 0) std::printf("test_effects: all passed\n");
    return nn::test::g_Failures != 0;
}
