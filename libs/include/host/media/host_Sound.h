#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

struct SDL_AudioStream;

namespace host::media {

enum class SampleFormat { S16, Float };

/// Gives the output its next samples: all of `out`, whole sample frames
using SoundSource = void (*)(void* pUser, std::span<uint8_t> out);

/// The system's default output, for the process's life. False: GetSdlError
bool OpenSoundOutput(int rate, int channels, SampleFormat format, SoundSource source, void* pUser);
/// The default output's channels (6 for 5.1); 2 when SDL cannot say
int GetSoundOutputChannels();

/// The system's default recording device, converted to the format asked for
class Microphone {
public:
    /// `format` is SDL's (SDL_AudioFormat). Not open: GetSdlError
    static Microphone Open(int rate, int channels, uint16_t format);

    Microphone() = default;
    Microphone(Microphone&& other) noexcept : m_pStream(std::exchange(other.m_pStream, nullptr)) {}
    Microphone& operator=(Microphone&& other) noexcept {
        std::swap(m_pStream, other.m_pStream);
        return *this;
    }
    ~Microphone();

    explicit operator bool() const { return m_pStream != nullptr; }
    /// Bytes ready
    int GetAvailable() const;
    /// Bytes read
    int Read(std::span<std::byte> out);

private:
    explicit Microphone(SDL_AudioStream* pStream) : m_pStream(pStream) {}

    SDL_AudioStream* m_pStream = nullptr;
};

}  // namespace host::media
