#include "codec_ImagePool.h"

#include <algorithm>
#include <cstring>

#include "host/host_Log.h"
#include "ounce/ounce_SettingKeys.h"

extern "C" {
#include <libswscale/swscale.h>
}

namespace nn::codec::detail {

namespace {

void CopyRows(u8* pTo, usize toStride, const u8* pFrom, usize fromStride, usize size, int count) {
    for (int row = 0; row < count; ++row) std::memcpy(pTo + static_cast<usize>(row) * toStride, pFrom + static_cast<usize>(row) * fromStride, size);
}

}  // namespace

void ScalerDeleter::operator()(SwsContext* pContext) const { sws_freeContext(pContext); }

ImagePool::ImagePool(int width, int height, int count, bool isNv12, u8* pMemory, u64 memorySize)
    : m_Width(width), m_Height(height), m_Count(count), m_IsNv12(isNv12), m_pMemory(pMemory), m_MemorySize(memorySize),
      m_Rgba(PixelBuffer::Allocate(GetRgbaSize(width, height) * static_cast<usize>(count))),
      m_Nv12(PixelBuffer::Allocate(GetNv12Size(width, height) * static_cast<usize>(count))) {
    // (black, not zeros: a buffer taken before the decoder's first picture is shown as it is, and NV12 zeros are bright green)
    const usize pixels = static_cast<usize>(width) * static_cast<usize>(height);
    for (int i = 0; m_Nv12 && i < count; ++i) {
        u8* pImage = m_Nv12.Get() + GetNv12Size(width, height) * static_cast<usize>(i);
        std::memset(pImage, 16, pixels);
        std::memset(pImage + pixels, 128, pixels / 2);
    }
    if (m_Rgba) {
        constexpr u8 kBlack[4] = {0, 0, 0, 255};
        for (usize i = 0; i < pixels * static_cast<usize>(count); ++i) std::memcpy(m_Rgba.Get() + i * 4, kBlack, 4);
    }
    if (host::GetSettings().Get(ounce::setting::LOG_VIDEO)) {
        host::Log("video: image pool %p: %dx%d%s, %d images, memory %p+%#llx", static_cast<const void*>(this), width, height, isNv12 ? " NV12" : "", count,
                  static_cast<const void*>(pMemory), static_cast<unsigned long long>(memorySize));
    }
}

void ImagePool::Store(const Picture& picture) {
    if (!m_Nv12 || !picture.nv12) return;
    const usize width = static_cast<usize>(m_Width), pictureWidth = static_cast<usize>(picture.width);
    const usize columns = std::min(width, pictureWidth);
    const int rows = std::min(m_Height, picture.height);
    if (picture.rgba && m_Rgba) CopyRows(m_Rgba.Get(), width * 4, picture.rgba.Get(), pictureWidth * 4, columns * 4, rows);
    CopyRows(m_Nv12.Get(), width, picture.nv12.Get(), pictureWidth, columns, rows);
    CopyRows(m_Nv12.Get() + width * static_cast<usize>(m_Height), width, picture.nv12.Get() + pictureWidth * static_cast<usize>(picture.height),
             pictureWidth, columns, rows / 2);
    {
        const host::ScopedLock lock(m_RgbaMutex);
        m_IsRgbaStale = !picture.rgba;
    }
    if (!m_IsReadByCalls.load(std::memory_order_relaxed)) WriteToGame();
}

void ImagePool::WriteToGame() {
    if (!m_pMemory) return;
    const usize rgbaSize = GetRgbaSize(m_Width, m_Height), nv12Size = GetNv12Size(m_Width, m_Height);
    if (!m_IsNv12 && m_MemorySize >= rgbaSize) {
        if (!m_Rgba) return;
        MakeRgba();
        std::memcpy(m_pMemory, m_Rgba.Get(), rgbaSize);
    } else if (m_MemorySize >= nv12Size) {
        std::memcpy(m_pMemory, m_Nv12.Get(), nv12Size);
    }
}

// (only when a reader wants it: made for every frame it was nearly half of the movie thread's time)
void ImagePool::MakeRgba() {
    const host::ScopedLock lock(m_RgbaMutex);
    if (!m_IsRgbaStale || !m_Rgba || !m_Nv12) return;
    m_IsRgbaStale = false;
    if (!m_pScaler) {
        m_pScaler.reset(sws_getContext(m_Width, m_Height, AV_PIX_FMT_NV12, m_Width, m_Height, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr));
    }
    if (!m_pScaler) return;
    const u8* pFrom[4] = {m_Nv12.Get(), m_Nv12.Get() + static_cast<usize>(m_Width) * static_cast<usize>(m_Height)};
    const int fromStrides[4] = {m_Width, m_Width};
    u8* pTo[4] = {m_Rgba.Get()};
    const int toStrides[4] = {m_Width * 4};
    sws_scale(m_pScaler.get(), pFrom, fromStrides, 0, m_Height, pTo, toStrides);
}

void ImagePool::ReadRgba(u32 image, const Rectangle& rectangle, Rows out) {
    if (!m_Rgba || image >= static_cast<u32>(m_Count) || !out.pData || rectangle.x >= m_Width) return;
    m_IsReadByCalls.store(true, std::memory_order_relaxed);
    if (image == 0) MakeRgba();
    const usize from = GetRgbaSize(m_Width, m_Height) * image + (static_cast<usize>(rectangle.y) * static_cast<usize>(m_Width) + static_cast<usize>(rectangle.x)) * 4;
    const usize stride = out.stride != 0 ? out.stride : static_cast<usize>(rectangle.width) * 4;
    CopyRows(out.pData, stride, m_Rgba.Get() + from, static_cast<usize>(m_Width) * 4, static_cast<usize>(std::min(rectangle.width, m_Width - rectangle.x)) * 4,
             std::min(rectangle.height, m_Height - rectangle.y));
}

void ImagePool::ReadNv12(u32 image, const Rectangle& rectangle, Rows luma, Rows chroma) {
    if (!m_Nv12 || image >= static_cast<u32>(m_Count) || rectangle.x >= m_Width) return;
    m_IsReadByCalls.store(true, std::memory_order_relaxed);
    const usize width = static_cast<usize>(m_Width), rowSize = static_cast<usize>(rectangle.width);
    const usize columns = static_cast<usize>(std::min(rectangle.width, m_Width - rectangle.x));
    const u8* pLuma = m_Nv12.Get() + GetNv12Size(m_Width, m_Height) * image;
    const u8* pChroma = pLuma + width * static_cast<usize>(m_Height);
    if (luma.pData) {
        CopyRows(luma.pData, luma.stride != 0 ? luma.stride : rowSize, pLuma + static_cast<usize>(rectangle.y) * width + static_cast<usize>(rectangle.x), width,
                 columns, std::min(rectangle.height, m_Height - rectangle.y));
    }
    if (chroma.pData) {
        CopyRows(chroma.pData, chroma.stride != 0 ? chroma.stride : rowSize,
                 pChroma + static_cast<usize>(rectangle.y / 2) * width + static_cast<usize>(rectangle.x & ~1), width, columns,
                 std::min(rectangle.height / 2, m_Height / 2 - rectangle.y / 2));
    }
}

}  // namespace nn::codec::detail
