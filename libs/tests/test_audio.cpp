// The game's sound: its graph as the game builds and changes it, rendered a frame at a time; the output to a device that comes, goes,
// stalls or is not there; the renderer's thread; and the microphone
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <unistd.h>
#include <vector>

#include "child_process.h"
#include "host/media/host_Sdl.h"
#include "host/media/host_Sound.h"
#include "nn/audio/audio_Device.h"
#include "nn/audio/audio_Effect.h"
#include "nn/audio/audio_I3dl2Reverb.h"
#include "nn/audio/audio_InputStream.h"
#include "nn/audio/audio_Renderer.h"
#include "nn/audio/audio_Voice.h"
#include "settings_table.h"
#include "src/audio/audio_AuxEffect.h"
#include "src/audio/audio_Mixer.h"
#include "src/audio/audio_Output.h"
#include "src/audio/audio_Renderer.h"
#include "test_clock.h"
#include "test_harness.h"

using namespace nn::audio;
using detail::kFrameSamples;

// ---- the PC's sound ----
namespace {
struct Device {
    host::media::SoundSource source;
    void* pUser;
    int channelCount;
};
std::vector<Device> g_Devices;   ///< those that were opened
int g_DeviceChannels = 2;        ///< the most that one takes; 0: there is none

bool g_HasMicrophone = true;
std::vector<s16> g_Recorded;     ///< and not read
int g_MicrophoneOpenings = 0;
}  // namespace

namespace host::media {
bool OpenSoundOutput(int rate, int channels, SampleFormat format, SoundSource source, void* pUser) {
    NN_TEST_CHECK(rate == 48000 && format == SampleFormat::S16);
    if (channels > g_DeviceChannels) return false;
    g_Devices.push_back({source, pUser, channels});
    return true;
}
int GetSoundOutputChannels() { return g_DeviceChannels; }
const char* GetSdlError() { return "no device"; }
Microphone Microphone::Open(int rate, int channels, uint16_t format) {
    ++g_MicrophoneOpenings;
    NN_TEST_CHECK(rate == 48000 && channels == 1 && format == 0x8010);
    return g_HasMicrophone ? Microphone(reinterpret_cast<SDL_AudioStream*>(&g_Recorded)) : Microphone();
}
Microphone::~Microphone() {}
int Microphone::GetAvailable() const { return static_cast<int>(g_Recorded.size() * 2); }
int Microphone::Read(std::span<std::byte> out) {
    const size_t count = std::min(out.size() / 2, g_Recorded.size());
    std::memcpy(out.data(), g_Recorded.data(), count * 2);
    g_Recorded.erase(g_Recorded.begin(), g_Recorded.begin() + static_cast<std::ptrdiff_t>(count));
    return static_cast<int>(count * 2);
}
}  // namespace host::media

namespace {

constexpr AudioRendererHandle kRenderer{1};

// ---- a graph: a voice, one or more mixes, the speakers ----

FinalMixType g_Final;
std::vector<f32> g_Heard[6];   ///< by speaker, since the last Clear

void Update() { RequestUpdateAudioRenderer(kRenderer, nullptr); }
void Render(int frames = 1, int speakers = 6) {
    std::vector<s16> samples(static_cast<size_t>(kFrameSamples * speakers));
    for (int frame = 0; frame < frames; ++frame) {
        detail::GetMixer().Render(samples, speakers);
        for (size_t i = 0; i < samples.size(); ++i) g_Heard[i % static_cast<size_t>(speakers)].push_back(static_cast<f32>(samples[i]) / 32767.0f);
    }
}
void Clear() {
    for (std::vector<f32>& heard : g_Heard) heard.clear();
}
bool IsNear(f32 a, f32 b) { return std::fabs(a - b) < 1e-4f; }
/// The resampler is a sample behind
bool Heard(int speaker, size_t at, f32 value) { return g_Heard[speaker].size() > at + 1 && IsNear(g_Heard[speaker][at + 1], value); }

WaveBuffer MakeBuffer(const std::vector<f32>& samples, s32 start = 0, s32 end = -1) {
    return {.pBuffer = reinterpret_cast<const u8*>(samples.data()), .size = samples.size() * 4, .start = start, .end = end < 0 ? static_cast<s32>(samples.size()) : end,
            .isLooped = false, .isEndOfStream = false, .pContext = nullptr, .contextSize = 0};
}
/// A started one, of floats at 48 kHz, into the final mix's first buffers
VoiceType MakeVoice(int channelCount = 1) {
    VoiceType voice{};
    NN_TEST_CHECK(AcquireVoiceSlot(nullptr, &voice, 48000, channelCount, SampleFormat::PcmFloat, 0, nullptr, 0, nullptr));
    SetVoiceDestination(nullptr, &voice, &g_Final);
    for (s32 i = 0; i < channelCount; ++i) SetVoiceMixVolume(&voice, &g_Final, 1, i, i);
    SetVoicePlayState(&voice, VoiceType::PlayState::Started);
    return voice;
}
void EndVoice(VoiceType& voice) {
    ReleaseVoiceSlot(nullptr, &voice);
    Update();
    Clear();
}

void TestParameters() {
    AudioRendererParameter parameter;
    std::memset(&parameter, 0xA5, sizeof(parameter));
    InitializeAudioRendererParameter(&parameter);
    NN_TEST_CHECK(parameter.sampleRate == 48000 && parameter.sampleCount == 240 && parameter.mixBufferCount == 1 && parameter.subMixCount == 0 && parameter.voiceCount == 1);
    NN_TEST_CHECK(parameter.sinkCount == 1 && !parameter.isVoiceDropEnabled && parameter.splitterSendChannelCount == 0 && parameter.revision == 0x40764552);
    NN_TEST_CHECK(GetSampleByteSize(SampleFormat::PcmInt24) == 3 && GetSampleByteSize(SampleFormat::PcmFloat) == 4);
    NN_TEST_CHECK(RunInChild([] { GetSampleByteSize(SampleFormat::Adpcm); }).HasSaid("has no size"));
    u8 memory[16];
    MemoryPoolType pool, other;
    NN_TEST_CHECK(AcquireMemoryPool(nullptr, &pool, memory, 16) && AcquireMemoryPool(nullptr, &other, memory + 8, 8));
    NN_TEST_CHECK(GetMemoryPoolAddress(&pool) == memory && GetMemoryPoolSize(&other) == 8);
    ReleaseMemoryPool(nullptr, &pool);
    NN_TEST_CHECK(RunInChild([&] { GetMemoryPoolAddress(&pool); }).HasSaid("an object that is not acquired") && GetMemoryPoolSize(&other) == 8);
    ReleaseMemoryPool(nullptr, &other);
}

/// Nothing of a change is heard before the update, and the update has all of it
void TestUpdates() {
    const std::vector<f32> tone(1000, 0.5f);
    const WaveBuffer buffer = MakeBuffer(tone);
    VoiceType voice = MakeVoice();
    SetVoiceVolume(&voice, 0.5f);
    NN_TEST_CHECK(AppendWaveBuffer(&voice, &buffer));
    Render();
    NN_TEST_CHECK(Heard(0, 100, 0) && GetVoicePlayedSampleCount(&voice) == 0);
    Clear();
    Update();
    Render();
    NN_TEST_CHECK(Heard(0, 0, 0.25f) && Heard(0, 200, 0.25f) && Heard(1, 100, 0) && GetVoicePlayedSampleCount(&voice) == 240);
    // A volume is reached over a frame, one of a voice that starts at once
    SetVoiceVolume(&voice, 1);
    Update();
    Render(2);
    NN_TEST_CHECK(IsNear(g_Heard[0][240 + 119], 0.375f) && IsNear(g_Heard[0][240 + 239], 0.5f) && IsNear(g_Heard[0][600], 0.5f));
    // Its object names another voice at once; the change that waits still ends the right one
    ReleaseVoiceSlot(nullptr, &voice);
    NN_TEST_CHECK(!IsVoiceValid(&voice));
    voice = MakeVoice();
    Clear();
    Update();
    NN_TEST_CHECK(IsVoiceValid(&voice) && GetWaveBufferCount(&voice) == 0);
    Render();
    NN_TEST_CHECK(Heard(0, 10, 0));
    // Started and stopped before the renderer saw it: nothing is heard, and its buffer comes back
    NN_TEST_CHECK(AppendWaveBuffer(&voice, &buffer));
    SetVoicePlayState(&voice, VoiceType::PlayState::Stopped);
    SetVoicePlayState(&voice, VoiceType::PlayState::Started);
    SetVoicePlayState(&voice, VoiceType::PlayState::Stopped);
    NN_TEST_CHECK(GetWaveBufferCount(&voice) == 1 && !GetReleasedWaveBuffer(&voice));
    Update();
    Clear();
    Render();
    NN_TEST_CHECK(Heard(0, 10, 0) && GetWaveBufferCount(&voice) == 0 && GetReleasedWaveBuffer(&voice) == &buffer && !GetReleasedWaveBuffer(&voice));
    // Paused, it goes on where it was
    std::vector<f32> rising(1000);
    for (size_t i = 0; i < rising.size(); ++i) rising[i] = static_cast<f32>(i) / 1000;
    const WaveBuffer second = MakeBuffer(rising);
    NN_TEST_CHECK(AppendWaveBuffer(&voice, &second));
    SetVoicePlayState(&voice, VoiceType::PlayState::Started);
    Update();
    Render();
    SetVoicePlayState(&voice, VoiceType::PlayState::Paused);
    Update();
    Render();
    SetVoicePlayState(&voice, VoiceType::PlayState::Started);
    Update();
    Render();
    NN_TEST_CHECK(IsNear(g_Heard[0][3 * 240 + 1], 0.24f) && IsNear(g_Heard[0][2 * 240 + 1], 0));
    // A game that asks for no update has its changes after 50 ms
    detail::Mixer& mixer = detail::GetMixer();
    SetVoiceVolume(&voice, 0);
    const s64 now = host::NowNs();
    mixer.UpdateIfLate(now + 49000000);
    Render();
    NN_TEST_CHECK(g_Heard[0].back() > 0.4f);
    mixer.UpdateIfLate(now + 60000000);
    Render(2);
    NN_TEST_CHECK(g_Heard[0].back() == 0);
    EndVoice(voice);
}

/// Six voices that a thread feeds one after another: a buffer that is done in between counts until the update, or the last one would
/// get one more each pass until it is full and silent
void TestReleasedBuffers() {
    const std::vector<f32> short_(64, 0.1f);
    const WaveBuffer buffer = MakeBuffer(short_);
    VoiceType voices[6];
    for (VoiceType& voice : voices) {
        voice = MakeVoice();
        for (int i = 0; i < 4; ++i) NN_TEST_CHECK(AppendWaveBuffer(&voice, &buffer));
        NN_TEST_CHECK(GetWaveBufferCount(&voice) == 4);
    }
    Update();
    NN_TEST_CHECK(GetWaveBufferCount(&voices[0]) == 4);
    Render();   // (three are played whole)
    for (VoiceType& voice : voices) NN_TEST_CHECK(GetWaveBufferCount(&voice) == 4 && !GetReleasedWaveBuffer(&voice));
    Update();
    for (VoiceType& voice : voices) {
        NN_TEST_CHECK(GetWaveBufferCount(&voice) == 1 && !AppendWaveBuffer(&voice, &buffer));   // (one that played has its place until it is taken)
        for (int i = 0; i < 3; ++i) NN_TEST_CHECK(GetReleasedWaveBuffer(&voice) == &buffer);
        NN_TEST_CHECK(!GetReleasedWaveBuffer(&voice));
    }
    // No more than 4 wait, as the SDK has it
    int count = 1;
    while (AppendWaveBuffer(&voices[0], &buffer)) ++count;
    NN_TEST_CHECK(count == 4 && GetWaveBufferCount(&voices[0]) == 4);
    for (VoiceType& voice : voices) EndVoice(voice);
    // Without a destination it plays too
    VoiceType voice = MakeVoice();
    ClearVoiceDestination(nullptr, &voice);
    AppendWaveBuffer(&voice, &buffer);
    Update();
    Render();
    Update();
    NN_TEST_CHECK(g_Heard[0][10] == 0 && GetReleasedWaveBuffer(&voice) == &buffer);
    EndVoice(voice);
}

void TestLoopsAndStreams() {
    std::vector<f32> rising(100);
    for (size_t i = 0; i < rising.size(); ++i) rising[i] = static_cast<f32>(i) / 100;
    // A loop from 20 to 50, then what follows is never reached; a stream of two pieces, without a gap; at its end silence
    WaveBuffer loop = MakeBuffer(rising, 20, 50);
    loop.isLooped = true;
    VoiceType voice = MakeVoice();
    AppendWaveBuffer(&voice, &loop);
    Update();
    Render(2);
    bool isRight = true;
    for (size_t i = 0; i < 470; ++i) isRight = isRight && Heard(0, i, static_cast<f32>(20 + i % 30) / 100);
    NN_TEST_CHECK(isRight && GetWaveBufferCount(&voice) == 1 && GetVoicePlayedSampleCount(&voice) == 480);
    SetVoicePlayState(&voice, VoiceType::PlayState::Stopped);
    const WaveBuffer first = MakeBuffer(rising, 0, 60), second = MakeBuffer(rising, 60, 100);
    Update();
    SetVoicePlayState(&voice, VoiceType::PlayState::Started);
    AppendWaveBuffer(&voice, &first), AppendWaveBuffer(&voice, &second);
    Update();
    Clear();
    Render();
    isRight = true;
    for (size_t i = 0; i < 100; ++i) isRight = isRight && Heard(0, i, static_cast<f32>(i) / 100);
    NN_TEST_CHECK(isRight && Heard(0, 100, 0) && Heard(0, 200, 0));
    // One that ends past its memory, and a loop of nothing, are silence until the voice is stopped
    WaveBuffer wrong = MakeBuffer(rising, 90, 5000), empty = MakeBuffer(rising, 7, 7);
    empty.isLooped = true;
    Update();
    while (GetReleasedWaveBuffer(&voice)) {}
    for (const WaveBuffer* pBuffer : {&wrong, &empty}) {
        AppendWaveBuffer(&voice, pBuffer), AppendWaveBuffer(&voice, &first);
        Update();
        Clear();
        Render(2);
        NN_TEST_CHECK(Heard(0, 5, 0) && Heard(0, 30, 0) && GetWaveBufferCount(&voice) == 2);
        SetVoicePlayState(&voice, VoiceType::PlayState::Stopped);
        Update();
        while (GetReleasedWaveBuffer(&voice)) {}
        SetVoicePlayState(&voice, VoiceType::PlayState::Started);
    }
    EndVoice(voice);
    // Two channels at half the rate: a sample between two is halfway
    const std::vector<f32> pairs{0.2f, -0.2f, 0.4f, -0.4f, 0.6f, -0.6f};
    WaveBuffer both = MakeBuffer(pairs, 0, 3);
    voice = MakeVoice(2);
    SetVoicePitch(&voice, 0.5f);
    AppendWaveBuffer(&voice, &both);
    Update();
    Render();
    NN_TEST_CHECK(IsNear(g_Heard[0][3], 0.2f) && IsNear(g_Heard[0][4], 0.3f) && IsNear(g_Heard[0][5], 0.4f) && IsNear(g_Heard[1][4], -0.3f));
    EndVoice(voice);
}

void TestAdpcm() {
    // Without coefficients a sample is its nibble times the scale; with a pair that repeats the last one it is added to it
    const u8 blocks[16] = {0x0A, 0x12, 0x3F, 0, 0, 0, 0, 0, 0x1A, 0x10, 0, 0, 0, 0, 0, 0x01};
    AdpcmParameter parameter{};
    parameter.coefficients[2] = 2048;
    const AdpcmContext context{0, {1000, 0}};
    WaveBuffer buffer{.pBuffer = blocks, .size = 16, .start = 0, .end = 28, .isLooped = false, .isEndOfStream = false, .pContext = &context, .contextSize = sizeof(context)};
    VoiceType voice{};
    NN_TEST_CHECK(AcquireVoiceSlot(nullptr, &voice, 48000, 1, SampleFormat::Adpcm, 0, &parameter, sizeof(parameter), nullptr));
    parameter = {};   // (the game uses its memory again)
    SetVoiceDestination(nullptr, &voice, &g_Final);
    SetVoiceMixVolume(&voice, &g_Final, 1, 0, 0);
    SetVoicePlayState(&voice, VoiceType::PlayState::Started);
    AppendWaveBuffer(&voice, &buffer);
    Update();
    Render();
    const auto isSample = [](size_t at, int value) { return std::fabs(g_Heard[0][at + 1] - static_cast<f32>(value) / 32768) < 1e-4f; };
    NN_TEST_CHECK(isSample(0, 1024) && isSample(1, 2048) && isSample(2, 3072) && isSample(3, -1024) && isSample(4, 0));
    NN_TEST_CHECK(isSample(14, 1024) && isSample(15, 1024) && isSample(26, 1024) && isSample(27, 2048) && isSample(28, 0));
    EndVoice(voice);
}

/// The voice's two filters: an impulse's answer in closed form, which a sound carries into its next frame
void TestFilters() {
    std::vector<f32> impulse(480);
    impulse[0] = 1, impulse[238] = 1;
    const WaveBuffer buffer = MakeBuffer(impulse);
    VoiceType voice = MakeVoice();
    SetVoiceVolume(&voice, 0.5f);
    TBiquadFilterParameter<f32> parameter{true, {0.75f, 0.25f, 0.125f}, {0.5f, -0.25f}};
    SetVoiceBiquadFilterParameter(&voice, 0, parameter);
    parameter = {};   // (copied)
    AppendWaveBuffer(&voice, &buffer);
    Update();
    Render(2);
    const f32 answer[] = {0.75f, 0.625f, 0.25f, -0.03125f, -0.078125f};
    for (size_t i = 0; i < 5; ++i) NN_TEST_CHECK(Heard(0, i, answer[i] / 2) && Heard(0, 238 + i, answer[i] / 2));
    // Off and on: without a past
    SetVoiceBiquadFilterParameter(&voice, 0, parameter);
    AppendWaveBuffer(&voice, &buffer);
    Update();
    Clear();
    Render(2);
    NN_TEST_CHECK(Heard(0, 0, 0.5f) && Heard(0, 1, 0));
    // The second after the first
    SetVoiceBiquadFilterParameter(&voice, 0, {true, {0.5f, 0, 0}, {0, 0}});
    SetVoiceBiquadFilterParameter(&voice, 1, {true, {0.25f, 0, 0}, {0, 0}});
    AppendWaveBuffer(&voice, &buffer);
    Update();
    Clear();
    Render(1);
    NN_TEST_CHECK(Heard(0, 0, 0.0625f));
    // One that swings up without end is silent where it has no number
    SetVoiceBiquadFilterParameter(&voice, 0, {true, {1e30f, 0, 0}, {-1e30f, 1e30f}});
    AppendWaveBuffer(&voice, &buffer), AppendWaveBuffer(&voice, &buffer);
    Update();
    Clear();
    Render(2);
    NN_TEST_CHECK(g_Heard[0][100] == 0 && g_Heard[0][300] == 0);
    EndVoice(voice);
}

void TestMixes() {
    const std::vector<f32> tone(4800, 0.5f);
    const WaveBuffer buffer = MakeBuffer(tone);
    // A voice through a splitter into two sub mixes, the one into the other, that into the final one
    SubMixType first{}, second{};
    SplitterType splitter{};
    NN_TEST_CHECK(AcquireSubMix(nullptr, &second, 48000, 2) && AcquireSubMix(nullptr, &first, 48000, 2) && AcquireSplitter(nullptr, &splitter, 48000, 1, 2));
    SetSubMixDestination(nullptr, &second, &first), SetSubMixDestination(nullptr, &first, &g_Final);
    SetSubMixMixVolume(&second, &first, 0.5f, 0, 1), SetSubMixMixVolume(&first, &g_Final, 1, 0, 0), SetSubMixMixVolume(&first, &g_Final, 0.5f, 1, 1);
    SetSubMixVolume(&second, 0.5f);
    SetSplitterDestination(nullptr, &splitter, 0, &first), SetSplitterDestination(nullptr, &splitter, 1, &second);
    SetSplitterMixVolume(&splitter, 0, &first, 0.5f, 0, 0), SetSplitterMixVolume(&splitter, 1, &second, 1, 0, 0);
    VoiceType voice = MakeVoice();
    SetVoiceDestination(nullptr, &voice, &splitter);
    AppendWaveBuffer(&voice, &buffer);
    Update();
    Render();
    NN_TEST_CHECK(Heard(0, 100, 0.25f) && Heard(1, 100, 0.0625f) && Heard(2, 100, 0));
    // A filter on the way to the one mix, and not to the other
    SetSplitterBiquadFilterParameter(&splitter, 0, &first, 1, {true, {0.5f, 0, 0}, {0, 0}});
    Update();
    Clear();
    Render();
    NN_TEST_CHECK(Heard(0, 100, 0.125f) && Heard(1, 100, 0.0625f));
    // The final mix's volume, and two speakers: the centre is in both, the rear left in the left
    SetVoiceDestination(nullptr, &voice, &g_Final);
    SetVoiceMixVolume(&voice, &g_Final, 0, 0, 0), SetVoiceMixVolume(&voice, &g_Final, 1, 0, 2);
    SetFinalMixVolume(&g_Final, 0.5f);
    Update();
    Clear();
    Render(1, 2);
    NN_TEST_CHECK(Heard(0, 100, 0.25f * 0.7071f) && Heard(1, 100, 0.25f * 0.7071f));
    SetVoiceMixVolume(&voice, &g_Final, 0, 0, 2), SetVoiceMixVolume(&voice, &g_Final, 1, 0, 4);
    Update();
    Clear();
    Render(2, 2);
    NN_TEST_CHECK(Heard(0, 300, 0.25f * 0.7071f) && Heard(1, 300, 0));
    SetFinalMixVolume(&g_Final, 1);
    // Mixes that lead in a circle end too; a released one takes nothing, and an empty splitter does nothing
    SetSubMixDestination(nullptr, &first, &second);
    ReleaseSplitter(nullptr, &splitter), ReleaseSplitter(nullptr, &splitter);
    SetSplitterMixVolume(&splitter, 0, &first, 1, 0, 0);
    SetVoiceDestination(nullptr, &voice, &first);
    Update();
    Render();
    ReleaseSubMix(nullptr, &first), ReleaseSubMix(nullptr, &second);
    Update();
    Clear();
    Render();
    NN_TEST_CHECK(Heard(0, 100, 0));
    // The limiter: one gain for all, at once
    VoiceType loud = MakeVoice(2);
    SetVoiceMixVolume(&loud, &g_Final, 0.5f, 1, 1);
    const std::vector<f32> pairs(4800, 0.8f);
    const WaveBuffer both = MakeBuffer(pairs, 0, 2400);
    AppendWaveBuffer(&loud, &both);
    SetLightLimiterInputGain(nullptr, 2), SetLightLimiterThreshold(nullptr, 0.8f), SetLightLimiterOutputGain(nullptr, 0.5f), SetLightLimiterEnabled(nullptr, true);
    Update();
    Clear();
    Render();
    NN_TEST_CHECK(IsLightLimiterEnabled(nullptr) && Heard(0, 100, 0.4f) && Heard(1, 100, 0.2f));
    SetLightLimiterEnabled(nullptr, false);
    EndVoice(loud);
    EndVoice(voice);
}

/// Two effects on a mix one after the other, through the functions that the game calls
void TestEffects() {
    AudioRendererParameter parameter;
    InitializeAudioRendererParameter(&parameter);
    const u64 size = GetRequiredBufferSizeForAuxSendReturnBuffer(&parameter, 2, 1);
    NN_TEST_CHECK(size == 480 * 4 + 0x80 && GetRequiredBufferSizeForAuxSendReturnBuffer(&parameter, 5, 6) == 7200 * 4 + 0x80);
    const std::vector<f32> tone(4800, 0.5f);
    const WaveBuffer buffer = MakeBuffer(tone);
    VoiceType voice = MakeVoice();
    AppendWaveBuffer(&voice, &buffer);
    BiquadFilterType filter{};
    AuxType aux{};
    const s8 channel = 0;
    NN_TEST_CHECK(AddBiquadFilter(nullptr, &filter, &g_Final) == 0 && AddAux(nullptr, &aux, &g_Final, nullptr, nullptr, size) == 0 && GetAuxSampleCount(&aux) == 480);
    // Until the game has said which channels, and until its update, the mix goes through
    Update();
    Clear();
    Render();
    NN_TEST_CHECK(Heard(0, 100, 0.5f));
    SetBiquadFilterInputOutput(&filter, &channel, &channel, 1), SetAuxInputOutput(&aux, &channel, &channel, 1);
    SetBiquadFilterParameter(&filter, {true, {0.5f, 0, 0}, {0, 0}});
    Render();
    NN_TEST_CHECK(Heard(0, 300, 0.5f));
    Update();
    Clear();
    s32 samples[480];
    Render();   // (the filter was there first: the aux has the filtered)
    NN_TEST_CHECK(ReadAuxSendBuffer(&aux, samples, 480) == 240 && samples[100] == 8192 && Heard(0, 100, 0));
    for (s32& sample : samples) sample = 4096;
    NN_TEST_CHECK(WriteAuxReturnBuffer(&aux, samples, 240) == 240);
    Render(2);
    NN_TEST_CHECK(Heard(0, 300, 0) && Heard(0, 500, 0.125f));
    NN_TEST_CHECK(!IsAuxRemovable(&aux) && !IsBiquadFilterRemovable(&filter) && IsBiquadFilterEnabled(&filter));
    // Off for the game at once, for the renderer with the update
    SetAuxEnabled(&aux, false), SetBiquadFilterEnabled(&filter, false);
    NN_TEST_CHECK(!IsAuxEnabled(&aux) && !IsBiquadFilterEnabled(&filter));
    Update();
    NN_TEST_CHECK(IsAuxRemovable(&aux) && IsBiquadFilterRemovable(&filter));
    Clear();
    Render();
    NN_TEST_CHECK(Heard(0, 100, 0.5f));
    RemoveAux(nullptr, &aux, &g_Final), RemoveBiquadFilter(nullptr, &filter, &g_Final);
    NN_TEST_CHECK(!IsAuxRemovable(&aux) && RunInChild([&] { GetAuxSampleCount(&aux); }).HasSaid("an object that is not acquired"));

    // The delay's and the reverb's values as the game gives them
    DelayType delay{};
    ReverbType reverb{};
    NN_TEST_CHECK(AddDelay(nullptr, &delay, nullptr, 0, &g_Final, 100000000, 1) == 0 && AddReverb(nullptr, &reverb, nullptr, 0, &g_Final, 1) == 0);
    SetDelayTime(&delay, 5000000), SetDelayInGain(&delay, 0.5f), SetDelayDryGain(&delay, 0);
    SetReverbDryGain(&reverb, 0.5f), SetReverbOutGain(&reverb, 1), SetReverbReverbGain(&reverb, 1);
    NN_TEST_CHECK(GetDelayTime(&delay) == 5000000 && IsReverbEnabled(&reverb));
    s8 in = 5, out = 5;
    s32 count = 0;
    GetReverbInputOutput(&reverb, &in, &out, &count, 1);
    NN_TEST_CHECK(count == 1 && in == 0 && out == 0);
    Update();
    Clear();
    Render(2);
    NN_TEST_CHECK(Heard(0, 100, 0) && Heard(0, 300, 0.125f));
    NN_TEST_CHECK(RunInChild([&] { SetReverbEarlyMode(&reverb, static_cast<ReverbType::EarlyMode>(5)); }).HasSaid("a reverb's mode 5"));
    RemoveDelay(nullptr, &delay, &g_Final), RemoveReverb(nullptr, &reverb, &g_Final);
    EndVoice(voice);
}

void TestReverb() {
    SubMixType mix{};
    NN_TEST_CHECK(AcquireSubMix(nullptr, &mix, 48000, 2));
    SetSubMixDestination(nullptr, &mix, &g_Final);
    SetSubMixMixVolume(&mix, &g_Final, 1, 0, 0);
    std::vector<f32> impulse(48000);
    impulse[0] = 1;
    const WaveBuffer buffer = MakeBuffer(impulse);
    VoiceType voice = MakeVoice();
    SetVoiceDestination(nullptr, &voice, &mix);
    AppendWaveBuffer(&voice, &buffer);
    // On from the start; one that was removed is none
    I3dl2ReverbType reverb{}, other{};
    NN_TEST_CHECK(!IsI3dl2ReverbRemovable(&reverb) && AddI3dl2Reverb(nullptr, &reverb, nullptr, 0, &mix, 2) == 0 && IsI3dl2ReverbEnabled(&reverb));
    NN_TEST_CHECK(AddI3dl2Reverb(nullptr, &other, nullptr, 0, &mix, 2) == 0 && !IsI3dl2ReverbRemovable(&other));
    SetI3dl2ReverbEnabled(&other, false);
    NN_TEST_CHECK(IsI3dl2ReverbRemovable(&other));
    RemoveI3dl2Reverb(nullptr, &other, &mix);
    NN_TEST_CHECK(!IsI3dl2ReverbRemovable(&other));
    NN_TEST_CHECK(GetI3dl2ReverbRoomGain(&reverb) == -1045 && GetI3dl2ReverbLateReverbDecayTime(&reverb) == 1000000000);
    SetI3dl2ReverbRoomGain(&reverb, 0), SetI3dl2ReverbReflectionsGain(&reverb, 0), SetI3dl2ReverbDryGain(&reverb, 0.5f);
    SetI3dl2ReverbRoomHfGain(&reverb, 0), SetI3dl2ReverbReflectionDelayTime(&reverb, 0), SetI3dl2ReverbEnabled(&reverb, true);
    const s8 inputs[2] = {0, 1}, outputs[2] = {0, 1};
    s8 in[4] = {}, out[4] = {};
    s32 count = 0;
    SetI3dl2ReverbInputOutput(&reverb, inputs, outputs, 2);
    GetI3dl2ReverbInputOutput(&reverb, in, out, &count, 4);
    NN_TEST_CHECK(count == 2 && in[1] == 1 && out[1] == 1 && GetI3dl2ReverbDryGain(&reverb) == 0.5f);
    Update();
    Render(300);
    // The dry sound, the first reflection on the left 27 samples later, and a tail that falls
    f32 early = 0, late = 0;
    for (size_t i = 2000; i < 6000; ++i) early += std::fabs(g_Heard[0][i]), late += std::fabs(g_Heard[0][i + 60000]);
    NN_TEST_CHECK(Heard(0, 0, 0.5f) && Heard(0, 26, 0) && Heard(0, 27, 0.670958f) && early > 0.1f && late < early / 10);
    RemoveI3dl2Reverb(nullptr, &reverb, &mix);
    Update();
    Clear();
    Render(1);
    NN_TEST_CHECK(g_Heard[0][100] == 0);
    ReleaseSubMix(nullptr, &mix);
    EndVoice(voice);
}

// ---- the output ----

/// What the device takes, `count` samples of each channel
std::vector<s16> Take(const Device& device, int count) {
    std::vector<s16> samples(static_cast<size_t>(count * device.channelCount) + 1, 0x5555);
    device.source(device.pUser, {reinterpret_cast<uint8_t*>(samples.data()), (samples.size() - 1) * 2});
    NN_TEST_CHECK(samples.back() == 0x5555);
    samples.pop_back();
    return samples;
}
class Player {
public:
    detail::Output output;

    /// `count` frames, each sample another
    void Play(int count) {
        std::vector<s16> frame(static_cast<size_t>(kFrameSamples * output.GetChannelCount()));
        for (int i = 0; i < count; ++i, ++m_Played) {
            for (size_t k = 0; k < frame.size(); ++k) frame[k] = Get(m_Played, k);
            output.Play(frame);
        }
    }
    /// A frame that begins what is due, and one after the device has opened or not
    void PlayOpening() {
        Play(1);
        while (output.IsOpening()) usleep(100);
        Play(1);
    }
    static s16 Get(int frame, size_t at) { return static_cast<s16>(frame * 31 + static_cast<int>(at) + 1); }
    /// Whether samples[at...] are these frames
    bool Has(const std::vector<s16>& samples, size_t at, int first, int count) const {
        const size_t size = static_cast<size_t>(kFrameSamples * output.GetChannelCount());
        for (size_t i = 0; i < size * static_cast<size_t>(count); ++i) {
            if (samples[at + i] != Get(first + static_cast<int>(i / size), i % size)) return false;
        }
        return true;
    }

private:
    int m_Played = 0;
};
bool IsSilent(const std::vector<s16>& samples, size_t from = 0) {
    return std::all_of(samples.begin() + static_cast<std::ptrdiff_t>(from), samples.end(), [](s16 sample) { return sample == 0; });
}

/// Each case in a process of its own, whose log is looked at
void TestOutput(const std::string& folder) {
    const auto run = [](void (*play)(Player& player), const char* pSaid) {
        NN_TEST_CHECK([&] {
            const ChildEnd end = RunInChild([&] {
                static Player s_Player;
                s_Player.output.Open();
                play(s_Player);
                _exit(nn::test::g_Failures != 0);
            });
            if (!end.HasExited(0)) std::fprintf(stderr, "%s", end.said.c_str());
            return end.HasExited(0) && end.HasSaid(pSaid);
        }());
    };
    ounce_test::g_Values[SET_AUDIO].number = 1;
    run([](Player& player) {   // In pieces of any size; behind: silence
        NN_TEST_CHECK(g_Devices.size() == 1 && player.output.GetChannelCount() == 2);
        NN_TEST_CHECK(IsSilent(Take(g_Devices[0], 77)));
        player.Play(6);
        std::vector<s16> taken;
        for (const int count : {100, 501, 1, 838}) {
            const std::vector<s16> part = Take(g_Devices[0], count);
            taken.insert(taken.end(), part.begin(), part.end());
        }
        NN_TEST_CHECK(player.Has(taken, 0, 0, 6));
        player.Play(3);   // (a block is two frames)
        taken = Take(g_Devices[0], 1000);
        NN_TEST_CHECK(player.Has(taken, 0, 6, 2) && IsSilent(taken, 960));
        player.Play(1);
        NN_TEST_CHECK(player.Has(Take(g_Devices[0], 480), 0, 8, 2));
    }, "audio: output on the default device, stereo");
    run([](Player& player) {   // A device that is behind: what it has no room for is dropped, what it has stays
        player.Play(25);
        const std::vector<s16> taken = Take(g_Devices[0], 21 * kFrameSamples);
        NN_TEST_CHECK(player.Has(taken, 0, 0, 20) && IsSilent(taken, 20 * 480));
        player.Play(2);
        NN_TEST_CHECK(player.Has(Take(g_Devices[0], 480), 0, 25, 2));
    }, "stereo for the game (the default output has 2 channels)");
    run([](Player& player) {   // Deaf for 1.5 s: left, and the default one opened, six times at most. The old one plays silence
        player.Play(20);
        for (int i = 1; i <= 10; ++i) {
            player.Play(1);
            test_clock::SleepMs(1600);
            player.PlayOpening();
            const size_t opened = static_cast<size_t>(std::min(i, 6)) + 1;
            NN_TEST_CHECK(g_Devices.size() == opened);
            if (i > 6) continue;
            player.Play(20);
            NN_TEST_CHECK(IsSilent(Take(g_Devices[opened - 2], 480)));
        }
        NN_TEST_CHECK(!IsSilent(Take(g_Devices.back(), 480)));
    }, "took no sound for 1.5 s");
    run([](Player& player) {
        g_DeviceChannels = 0;
        test_clock::SleepMs(1);
        player.Play(40);
        NN_TEST_CHECK(g_Devices.size() == 1);
    }, "");
    g_DeviceChannels = 0;
    run([](Player& player) {
        player.Play(400);
        NN_TEST_CHECK(g_Devices.empty());
    }, "the default device did not open as stereo (no device)");
    run([](Player& player) {   // One that comes later is tried after 3 s, then after 6
        test_clock::SleepMs(3100);
        player.PlayOpening();
        g_DeviceChannels = 2;
        test_clock::SleepMs(5900);
        player.PlayOpening();
        NN_TEST_CHECK(g_Devices.empty());
        test_clock::SleepMs(200);
        player.PlayOpening();
        NN_TEST_CHECK(g_Devices.size() == 1);
        player.Play(2);
        NN_TEST_CHECK(!IsSilent(Take(g_Devices[0], 480)));
    }, "audio: output on the default device, stereo");
    g_DeviceChannels = 6;
    run([](Player& player) {
        player.Play(4);
        NN_TEST_CHECK(player.output.GetChannelCount() == 6 && player.Has(Take(g_Devices[0], 960), 0, 0, 4));
    }, "5.1 for the game (the default output has 6 channels)");
    g_DeviceChannels = 2;
    ounce_test::g_Values[SET_AUDIO_OUTPUT].number = 2;
    run([](Player& player) {
        NN_TEST_CHECK(player.output.GetChannelCount() == 2 && g_Devices.size() == 1 && player.output.GetSpeakerCount() == 6);
        player.Play(2);
        NN_TEST_CHECK(player.Has(Take(g_Devices[0], 480), 0, 0, 2));
    }, "the device took no 5.1: stereo instead");
    // Sound off: the file alone, whole whenever the process ends
    const std::string file = folder + "/dump.wav";
    ounce_test::g_Values[SET_AUDIO_OUTPUT].number = 0;
    ounce_test::g_Values[SET_AUDIO].number = 0;
    ounce_test::g_Values[SET_AUDIO_DUMP].pText = file.c_str();
    run([](Player& player) {
        player.Play(450);
        NN_TEST_CHECK(g_Devices.empty());
        _exit(nn::test::g_Failures != 0);
    }, "");
    ounce_test::g_Values[SET_AUDIO_DUMP].pText = "";
    std::ifstream in(file, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(in), {}};
    u32 size = 0, rate = 0;
    if (bytes.size() > 44) std::memcpy(&size, &bytes[40], 4), std::memcpy(&rate, &bytes[24], 4);
    s16 sample = 0;
    if (bytes.size() > 960 + 46) std::memcpy(&sample, &bytes[44 + 960 + 2], 2);
    NN_TEST_CHECK(bytes.starts_with("RIFF") && size == 400 * 960 && rate == 48000 && bytes.size() >= 44 + size && sample == Player::Get(1, 1));
}

// ---- the renderer's thread ----

/// Two seconds of a clock that stands still for a while after 100 frames, and of a game that updates so long after each frame: the
/// frames that were rendered by then, or -1 when some of an aux's ring of five was played twice
int CountFrames(s64 stallMs, s64 answerMs) {
    constexpr s64 kMs = 1000000;
    detail::AuxEffect aux(0, 1, 5 * kFrameSamples);
    const s8 channel = 0;
    aux.SetGameChannels(1);
    aux.SetChannels(aux.MakeChannels(&channel, &channel, 1));
    detail::Frame buffer = {};
    detail::FrameSchedule schedule(0, 5 * kMs);
    s64 updateAt = -1;
    int frames = 0, framesSinceUpdate = 0;
    for (s64 now = 0; now < 2000 * kMs;) {
        const s64 next = now + std::max<s64>(schedule.GetWait(now, framesSinceUpdate), 0);
        if (updateAt >= 0 && updateAt <= next) {
            now = std::max(now, updateAt), updateAt = -1, framesSinceUpdate = 0;
            s32 samples[5 * kFrameSamples];
            aux.WriteReturn({samples, static_cast<size_t>(aux.ReadSend(samples))});
            continue;
        }
        now = next;
        schedule.Begin(now);
        aux.Process({&buffer, 1});
        ++frames, ++framesSinceUpdate;
        if (updateAt < 0) updateAt = now + answerMs * kMs;
        if (frames == 100) now += stallMs * kMs;
    }
    return aux.GetStats().ends_with(" 0 and 0 lost") ? frames : -1;
}
/// What is owed is rendered as fast as the game follows. After a long sleep of the PC: anew from then
void TestStall() {
    NN_TEST_CHECK(CountFrames(0, 1) == 400 && CountFrames(400, 1) == 400 && CountFrames(400, 4) == 400);
    NN_TEST_CHECK(CountFrames(4000, 1) == 100);
}

void TestRenderer() {
    static nn::os::SystemEvent s_Event;
    AudioRendererHandle handle{};
    test_clock::Expect();
    NN_TEST_CHECK(OpenAudioRenderer(&handle, &s_Event, {}, nullptr, 0) == 0 && handle.value != 0);
    const auto waits = [](s64 ns) { return nn::os::TimedWaitSystemEvent(&s_Event.base, ns); };
    NN_TEST_CHECK(!waits(20000000) && GetAudioRendererElapsedFrameCount(nullptr) == 0);
    StartAudioRenderer(handle);
    for (int i = 0; i < 10; ++i) NN_TEST_CHECK(waits(1000000000));
    NN_TEST_CHECK(GetAudioRendererElapsedFrameCount(nullptr) >= 10);
    StopAudioRenderer(handle);
    waits(20000000);
    const s64 count = GetAudioRendererElapsedFrameCount(nullptr);
    NN_TEST_CHECK(!waits(30000000) && GetAudioRendererElapsedFrameCount(nullptr) == count);
    StartAudioRenderer(handle);
    NN_TEST_CHECK(waits(1000000000));
    CloseAudioRenderer(handle);
    waits(0);
    NN_TEST_CHECK(!waits(30000000));   // (the event is the game's again)
}

// ---- the microphone ----

void TestInput() {
    AudioDeviceName names[2];
    NN_TEST_CHECK(ListVirtualInputDevices(names, 0) == 0 && ListVirtualInputDevices(names, 2) == 1 && std::strcmp(names[0].name, "MainAudioIn") == 0);
    NN_TEST_CHECK(GetTrueRawAudioInputDevice(&names[1]) == 0 && std::strcmp(names[1].name, "RawAudioIn") == 0);
    const StreamFormat format{SampleFormat::PcmInt16, 1, 48000};
    InputStreamType streams[5] = {};
    for (int i = 0; i < 4; ++i) NN_TEST_CHECK(OpenInputStream(&streams[i], nullptr, 0, names[i % 2], format, 1000) == 0);
    NN_TEST_CHECK(OpenInputStream(&streams[4], nullptr, 0, names[0], format, 1000) != 0);
    NN_TEST_CHECK(RunInChild([&] { StartInputStream(&streams[4]); }).HasSaid("an input stream that is not open"));
    const auto record = [](int first, int count) {
        for (int i = 0; i < count; ++i) g_Recorded.push_back(static_cast<s16>(first + i));
    };
    const auto read = [&](int stream, int count) {
        std::vector<s16> samples(static_cast<size_t>(count) + 1, 0x5555);
        const int got = ReadInputStream(&streams[stream], reinterpret_cast<u8*>(samples.data()), count);
        NN_TEST_CHECK(samples[static_cast<size_t>(got)] == 0x5555 || got == count);
        samples.resize(static_cast<size_t>(got));
        return samples;
    };
    const auto isRun = [](const std::vector<s16>& samples, int first, size_t count) {
        bool isRight = samples.size() == count;
        for (size_t i = 0; isRight && i < count; ++i) isRight = samples[i] == static_cast<s16>(first + static_cast<int>(i));
        return isRight;
    };
    // Two started ones of a format share the microphone; each has all of it, the newest that fit
    NN_TEST_CHECK(StartInputStream(&streams[0]) == 0 && StartInputStream(&streams[1]) == 0 && g_MicrophoneOpenings == 1 && GetInputStreamState(&streams[0]) == 2);
    record(100, 700);
    NN_TEST_CHECK(GetInputStreamFilledFrameCount(&streams[0]) == 700 && GetInputStreamFilledFrameCount(&streams[2]) == 0);
    NN_TEST_CHECK(isRun(read(0, 256), 100, 256));
    record(800, 700);
    NN_TEST_CHECK(isRun(read(0, 5000), 500, 1000) && isRun(read(1, 5000), 500, 1000) && read(0, 10).empty());
    record(0, 9000);   // (the game did not read for a while)
    NN_TEST_CHECK(isRun(read(1, 5000), 8000, 1000));
    PurgeInputStream(&streams[0]);
    NN_TEST_CHECK(GetInputStreamFilledFrameCount(&streams[0]) == 0);
    record(1, 5);
    StopInputStream(&streams[0]), StartInputStream(&streams[0]);
    NN_TEST_CHECK(isRun(read(0, 100), 1, 5) && g_MicrophoneOpenings == 1);
    NN_TEST_CHECK(GetInputStreamStatistics(&streams[0], true).values[1] == 0);
    // It stops sending: after 2 s silence at its rate, and tried again after 3 s, then 6 s; back, it is heard again
    test_clock::SleepMs(2001);
    g_HasMicrophone = false;
    NN_TEST_CHECK(read(0, 1000).empty());
    test_clock::SleepMs(10);
    const std::vector<s16> silence = read(0, 1000);
    NN_TEST_CHECK(silence.size() >= 470 && silence.size() <= 490 && silence[0] == 0 && silence.back() == 0);
    test_clock::SleepMs(3000);
    read(0, 1000);
    NN_TEST_CHECK(g_MicrophoneOpenings == 2);
    test_clock::SleepMs(5900);
    read(0, 1000);
    NN_TEST_CHECK(g_MicrophoneOpenings == 2);
    g_HasMicrophone = true;
    test_clock::SleepMs(200);
    record(7, 50);
    PurgeInputStream(&streams[0]);
    NN_TEST_CHECK(g_MicrophoneOpenings == 3);
    record(9, 50);
    NN_TEST_CHECK(isRun(read(0, 1000), 9, 50));
    for (int i = 0; i < 4; ++i) CloseInputStream(&streams[i]);
    NN_TEST_CHECK(OpenInputStream(&streams[4], nullptr, 0, names[0], format, 1000) == 0);
    CloseInputStream(&streams[4]);
}

}  // namespace

int main() {
    ounce_test::RegisterSettings();
    ounce_test::g_Values[SET_AUDIO].number = 0;
    char folder[] = "/tmp/test_audio.XXXXXX";
    if (!mkdtemp(folder)) return 1;
    AcquireFinalMix(nullptr, &g_Final, 6);
    const s8 inputs[6] = {0, 1, 2, 3, 4, 5};
    AddDeviceSink(nullptr, nullptr, &g_Final, inputs, 6, "MainAudioOut");
    TestParameters();
    TestUpdates();
    TestReleasedBuffers();
    TestLoopsAndStreams();
    TestAdpcm();
    TestFilters();
    TestMixes();
    TestEffects();
    TestReverb();
    TestOutput(folder);
    TestStall();
    TestInput();
    TestRenderer();
    std::filesystem::remove_all(folder);
    if (nn::test::g_Failures == 0) std::printf("test_audio: all passed\n");
    return nn::test::g_Failures != 0;
}
