#pragma once

#include <atomic>
#include <cstdlib>
#include <memory>
#include <utility>

#include "host/host_Mutex.h"
#include "nn/types.h"

struct SwsContext;

namespace nn::codec::detail {

/// Bytes of a picture, or none: out of memory a picture is left out, and the movie goes on
class PixelBuffer {
public:
    PixelBuffer() = default;
    /// Not zeroed
    static PixelBuffer Allocate(usize size) {
        PixelBuffer buffer;
        buffer.m_pData = static_cast<u8*>(std::malloc(size));
        if (buffer.m_pData) buffer.m_Size = size;
        s_TotalSize.fetch_add(static_cast<s64>(buffer.m_Size), std::memory_order_relaxed);
        return buffer;
    }
    PixelBuffer(PixelBuffer&& other) noexcept : m_pData(std::exchange(other.m_pData, nullptr)), m_Size(std::exchange(other.m_Size, 0)) {}
    PixelBuffer& operator=(PixelBuffer&& other) noexcept {
        std::swap(m_pData, other.m_pData);
        std::swap(m_Size, other.m_Size);
        return *this;
    }
    ~PixelBuffer() {
        s_TotalSize.fetch_sub(static_cast<s64>(m_Size), std::memory_order_relaxed);
        std::free(m_pData);
    }
    explicit operator bool() const { return m_pData != nullptr; }
    u8* Get() const { return m_pData; }

    static s64 GetTotalSize() { return s_TotalSize.load(std::memory_order_relaxed); }

private:
    static inline constinit std::atomic<s64> s_TotalSize{0};
    u8* m_pData = nullptr;
    usize m_Size = 0;
};

constexpr usize GetRgbaSize(int width, int height) { return static_cast<usize>(width) * static_cast<usize>(height) * 4; }
/// The luma rows, then the interleaved chroma rows
constexpr usize GetNv12Size(int width, int height) { return static_cast<usize>(width) * static_cast<usize>(height) * 3 / 2; }

/// A decoded picture
struct Picture {
    PixelBuffer rgba;   ///< none when it was decoded as NV12: its pool makes the RGBA if a reader wants it
    PixelBuffer nv12;
    int width = 0, height = 0;
    s64 time = 0;
    bool isEnd = false;   ///< the stream's end, no picture
};

struct ScalerDeleter {
    void operator()(SwsContext* pContext) const;
};
using Scaler = std::unique_ptr<SwsContext, ScalerDeleter>;

/// Images of one size, in the host's memory as RGBA and as NV12. The first one's picture is also written to the pool's
/// memory in the game, as the hardware does, until the game reads through ReadRgba or ReadNv12
class ImagePool {
public:
    struct Rectangle {
        int x, y, width, height;
    };
    struct Rows {
        u8* pData;
        u64 stride;   ///< 0: the rows follow each other
    };

    ImagePool(int width, int height, int count, bool isNv12, u8* pMemory, u64 memorySize);

    int GetWidth() const { return m_Width; }
    int GetHeight() const { return m_Height; }
    /// Into the first image, cut to its size
    void Store(const Picture& picture);
    void ReadRgba(u32 image, const Rectangle& rectangle, Rows out);
    void ReadNv12(u32 image, const Rectangle& rectangle, Rows luma, Rows chroma);

private:
    /// The first image's, if it was not made yet
    void MakeRgba();
    void WriteToGame();

    const int m_Width, m_Height, m_Count;
    const bool m_IsNv12;   ///< what the game's memory holds
    u8* const m_pMemory;
    const u64 m_MemorySize;
    PixelBuffer m_Rgba, m_Nv12;
    std::atomic<bool> m_IsReadByCalls{false};
    host::Mutex m_RgbaMutex;
    bool m_IsRgbaStale = false;
    Scaler m_pScaler;
};

}  // namespace nn::codec::detail
