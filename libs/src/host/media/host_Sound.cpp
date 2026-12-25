#include "host/media/host_Sound.h"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <memory>
#include <new>

#include "host/media/host_Sdl.h"

namespace host::media {

namespace {

struct Output {
    SoundSource source;
    void* pUser;
    int frameSize;   ///< bytes a sample frame, all channels
};

void SDLCALL GiveMore(void* pUser, SDL_AudioStream* pStream, int wanted, int /*total*/) {
    const Output& output = *static_cast<const Output*>(pUser);
    uint8_t buffer[4096];
    // (whole sample frames at a time: SDL3 takes no part of one. 4096 bytes is not whole 5.1 frames, 12 bytes each: every
    // piece was refused and 5.1 played silence)
    const int most = static_cast<int>(sizeof(buffer)) / output.frameSize * output.frameSize;
    while (wanted > 0) {
        const int size = wanted < most ? wanted : most;
        output.source(output.pUser, {buffer, static_cast<size_t>(size)});
        SDL_PutAudioStreamData(pStream, buffer, size);
        wanted -= size;
    }
}

}  // namespace

bool OpenSoundOutput(int rate, int channels, SampleFormat format, SoundSource source, void* pUser) {
    // (the device's buffer: the mixer's frame, 480 samples, unless the environment names another)
    if (!std::getenv("SDL_AUDIO_DEVICE_SAMPLE_FRAMES")) SetSdlHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "480");
    if (!StartSdl(SDL_INIT_AUDIO)) return false;
    const bool isS16 = format == SampleFormat::S16;
    std::unique_ptr<Output> output(new (std::nothrow) Output{source, pUser, channels * (isS16 ? 2 : 4)});
    if (!output) return false;
    const SDL_AudioSpec spec{isS16 ? SDL_AUDIO_S16LE : SDL_AUDIO_F32LE, channels, rate};
    SDL_AudioStream* pStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, GiveMore, output.get());
    if (!pStream || !SDL_ResumeAudioStreamDevice(pStream)) return false;
    (void)output.release();   // (the stream's, for the process's life)
    return true;
}

int GetSoundOutputChannels() {
    if (!StartSdl(SDL_INIT_AUDIO)) return 2;
    SDL_AudioSpec spec{};
    int frames = 0;
    const bool isKnown = SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &frames);
    return isKnown && spec.channels > 0 ? spec.channels : 2;
}

Microphone Microphone::Open(int rate, int channels, uint16_t format) {
    if (!StartSdl(SDL_INIT_AUDIO)) return {};
    const SDL_AudioSpec spec{static_cast<SDL_AudioFormat>(format), channels, rate};
    Microphone microphone(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &spec, nullptr, nullptr));
    if (microphone && !SDL_ResumeAudioStreamDevice(microphone.m_pStream)) return {};   // (one that does not start did not open)
    return microphone;
}

Microphone::~Microphone() {
    if (m_pStream) SDL_DestroyAudioStream(m_pStream);
}

int Microphone::GetAvailable() const { return m_pStream ? SDL_GetAudioStreamAvailable(m_pStream) : 0; }

int Microphone::Read(std::span<std::byte> out) {
    if (!m_pStream || out.empty()) return 0;
    const int length = SDL_GetAudioStreamData(m_pStream, out.data(), static_cast<int>(out.size()));
    return length > 0 ? length : 0;
}

}  // namespace host::media
