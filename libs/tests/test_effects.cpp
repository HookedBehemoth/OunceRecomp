// The effects on a mix. The delay and the reverb against the SDK's own processing: what its functions (nn::audio::ProcessAuxDelay and
// ProcessAuxReverb, run outside the game with tools/re/emu.py) made of the same noise, as a hash of every sample
#include <cmath>
#include <vector>

#include "src/audio/audio_AuxEffect.h"
#include "src/audio/audio_BiquadEffect.h"
#include "src/audio/audio_DelayEffect.h"
#include "src/audio/audio_FixedPoint.h"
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

void TestReverb() {
    const auto set = [](ReverbEffect& reverb, const ReverbCase& from) {
        reverb.SetParameters({from.earlyMode, from.lateMode, q14::FromFloat(from.early), q14::FromFloat(from.predelay), q14::FromFloat(from.late), q14::FromFloat(from.decay),
                              q14::FromFloat(from.hfDecayRatio), q14::FromFloat(from.coloration), q14::FromFloat(from.reverb), q14::FromFloat(from.out), q14::FromFloat(from.dry)});
    };
    for (size_t count = 0; count < 4; ++count) {
        for (size_t i = 0; i < 5; ++i) {
            ReverbEffect reverb(0, kChannelCounts[count]);
            set(reverb, kReverbs[i]);
            const u64 hash = Hash(reverb, kChannelCounts[count], [&](ReverbEffect& later) { set(later, kReverbs[(i + 1) % 5]); });
            NN_TEST_CHECK(hash == kReverbHashes[count][i]);
            if (!(hash == kReverbHashes[count][i])) std::fprintf(stderr, "reverb %zu, %d channels: %llx\n", i, kChannelCounts[count], static_cast<unsigned long long>(hash));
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

void TestDelay() {
    const auto set = [](DelayEffect& delay, const DelayCase& from) {
        delay.SetParameters({q14::FromFloat(from.in), q14::FromFloat(from.feedback), q14::FromFloat(from.dry), q14::FromFloat(from.channelSpread), q14::FromFloat(from.lowPass)});
    };
    for (size_t count = 0; count < 4; ++count) {
        for (size_t i = 0; i < 4; ++i) {
            DelayEffect delay(0, kChannelCounts[count], 500);
            delay.SetTime(kDelays[i].time);
            set(delay, kDelays[i]);
            const u64 hash = Hash(delay, kChannelCounts[count], [&](DelayEffect& later) { set(later, kDelays[(i + 1) % 4]); });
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
    TestDelay();
    TestAux();
    TestBiquad();
    if (nn::test::g_Failures == 0) std::printf("test_effects: all passed\n");
    return nn::test::g_Failures != 0;
}
