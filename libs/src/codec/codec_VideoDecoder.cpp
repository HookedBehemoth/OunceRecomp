#include "codec_VideoDecoder.h"

#include <algorithm>
#include <climits>
#include <cstring>

#include "guest/guest_Memory.h"
#include "host/host_Log.h"
#include "nn/gs/gs_VideoFences.h"
#include "ounce/ounce_SettingKeys.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
}

namespace nn::codec::detail {

namespace {

bool IsLogged() {
    static const bool s_IsLogged = host::GetSettings().Get(ounce::setting::LOG_VIDEO);
    return s_IsLogged;
}

const char* GetName(VideoCodec codec) { return codec == VideoCodec::Av1 ? "AV1" : "VP9"; }

/// The ready events, which are in memory that is never freed: a gone decoder's goes to the next one
class ReadyEvents {
public:
    os::SystemEventType* Take() {
        {
            const host::ScopedLock lock(m_Mutex);
            if (!m_Spare.empty()) {
                os::SystemEventType* pEvent = m_Spare.back();
                m_Spare.pop_back();
                return pEvent;
            }
        }
        return reinterpret_cast<os::SystemEventType*>(guest::GetMemory().AllocateSystem(sizeof(os::SystemEventType), 16));
    }
    void GiveBack(os::SystemEventType* pEvent) {
        const host::ScopedLock lock(m_Mutex);
        m_Spare.push_back(pEvent);
    }

private:
    host::Mutex m_Mutex;
    std::vector<os::SystemEventType*> m_Spare;
};
constinit ReadyEvents s_ReadyEvents;

void CopyPlane(u8* pTo, int width, int height, const AVFrame& frame, int plane) {
    for (int y = 0; y < height; ++y) {
        std::memcpy(pTo + static_cast<usize>(y) * static_cast<usize>(width), frame.data[plane] + static_cast<ptrdiff_t>(y) * frame.linesize[plane],
                    static_cast<usize>(width));
    }
}

/// A number for %lld, whatever the system's 64-bit type is
template <typename T>
long long ToLog(T value) {
    return static_cast<long long>(value);
}

void InterleaveChroma(u8* pTo, int width, int height, const AVFrame& frame) {
    for (int y = 0; y < height / 2; ++y) {
        u8* pRow = pTo + static_cast<usize>(y) * static_cast<usize>(width);
        const u8* pU = frame.data[1] + static_cast<ptrdiff_t>(y) * frame.linesize[1];
        const u8* pV = frame.data[2] + static_cast<ptrdiff_t>(y) * frame.linesize[2];
        for (int x = 0; x < width / 2; ++x) pRow[2 * x] = pU[x], pRow[2 * x + 1] = pV[x];
    }
}

}  // namespace

void VideoDecoder::PacketDeleter::operator()(AVPacket* pPacket) const { av_packet_free(&pPacket); }
void VideoDecoder::FrameDeleter::operator()(AVFrame* pFrame) const { av_frame_free(&pFrame); }
void VideoDecoder::ContextDeleter::operator()(AVCodecContext* pContext) const { avcodec_free_context(&pContext); }

VideoDecoder::VideoDecoder(VideoCodec codec, int width, int height) {
    // (the FFmpeg linked in has these two: its own VP9 decoder, and dav1d, as its own AV1 one needs the hardware's)
    const AVCodec* pCodec = codec == VideoCodec::Av1 ? avcodec_find_decoder_by_name("libdav1d") : avcodec_find_decoder(AV_CODEC_ID_VP9);
    if (pCodec) m_pContext.reset(avcodec_alloc_context3(pCodec));
    if (m_pContext) m_pContext->thread_count = codec == VideoCodec::Av1 ? 4 : 2;   // (1080p AV1)
    if (!m_pContext || avcodec_open2(m_pContext.get(), pCodec, nullptr) < 0) host::Fatal("video: the %s decoder did not open", GetName(codec));
    m_pFrame.reset(av_frame_alloc());
    static constinit std::atomic<int> s_LogCount{0};
    if (s_LogCount.fetch_add(1, std::memory_order_relaxed) < 4) {
        host::Log("video: %s decoder %s ready (%dx%d)", GetName(codec), pCodec->name, width, height);
    }
    m_Worker = host::ThreadRef::StartMethod<&VideoDecoder::Work>(this, 0, "video");
    if (!m_Worker) host::Fatal("video: the decoder's thread did not start");
}

VideoDecoder::~VideoDecoder() {
    {
        const host::ScopedLock lock(m_Mutex);
        m_IsStopping = true;
    }
    m_Changed.Broadcast();
    m_Worker->Join();
    for (const Waiting& waiting : m_Waiting) gs::GetVideoFences().Reach(waiting.fence);
    if (m_pReady) s_ReadyEvents.GiveBack(m_pReady);
}

void VideoDecoder::Register(u32 index, const std::shared_ptr<ImagePool>& pPool) {
    if (index >= kBuffers) return;
    const host::ScopedLock lock(m_Mutex);
    Buffer& buffer = m_Buffers[index];
    buffer.pPool = pPool;
    if (pPool) buffer.isOut = false;
}

// ---- the worker ----

void VideoDecoder::Work() {
    m_Mutex.Lock();
    for (;;) {
        while (!m_IsStopping && (m_Flushing != 0 || m_Inputs.empty() || m_Outputs.size() >= kDecodeAhead)) m_Changed.Wait(m_Mutex);
        if (m_IsStopping) break;
        Packet pPacket = std::move(m_Inputs.front());
        m_Inputs.pop_front();
        if (pPacket) --m_InputCount;
        const u32 flushCount = m_FlushCount;
        m_IsDecoding = true;
        m_Mutex.Unlock();
        Decode(pPacket.get());
        m_Mutex.Lock();
        m_IsDecoding = false;
        if (flushCount == m_FlushCount) {
            for (Picture& picture : m_Decoded) m_Outputs.push_back(std::move(picture));
            if (!pPacket) {
                m_SubmitsToLog = 8;   // (data after the end: a restart)
                m_Outputs.emplace_back().isEnd = true;
            }
        }
        m_Decoded.clear();
        FillWaiting();
        Update();
    }
    m_Mutex.Unlock();
}

void VideoDecoder::Decode(AVPacket* pPacket) {
    if (avcodec_send_packet(m_pContext.get(), pPacket) == AVERROR(EAGAIN)) {   // (full: its pictures out first)
        TakePictures();
        avcodec_send_packet(m_pContext.get(), pPacket);
    }
    TakePictures();
    if (!pPacket) avcodec_flush_buffers(m_pContext.get());   // (a stream after the end starts again)
}

void VideoDecoder::TakePictures() {
    while (avcodec_receive_frame(m_pContext.get(), m_pFrame.get()) == 0) {
        if (m_pFrame->width > 0 && m_pFrame->height > 0) {
            Picture picture = MakePicture(*m_pFrame);
            if (picture.nv12) m_Decoded.push_back(std::move(picture));
        }
        av_frame_unref(m_pFrame.get());
    }
}

/// Without its NV12 when there is no memory
Picture VideoDecoder::MakePicture(const AVFrame& frame) {
    const int width = frame.width, height = frame.height;
    const usize pixels = static_cast<usize>(width) * static_cast<usize>(height);
    const bool isNv12 = frame.format == AV_PIX_FMT_NV12;
    Picture picture;
    picture.width = width, picture.height = height, picture.time = frame.pts;
    picture.nv12 = PixelBuffer::Allocate(GetNv12Size(width, height));
    if (!isNv12) picture.rgba = PixelBuffer::Allocate(GetRgbaSize(width, height));
    if (!picture.nv12 || (!isNv12 && !picture.rgba)) {
        static constinit std::atomic<int> s_LogCount{0};
        if (s_LogCount.fetch_add(1, std::memory_order_relaxed) < 4) host::Log("video: no memory for a %dx%d frame: dropped", width, height);
        return {};
    }
    u8* pChroma = picture.nv12.Get() + pixels;
    if (isNv12) {
        CopyPlane(picture.nv12.Get(), width, height, frame, 0);
        CopyPlane(pChroma, width, height / 2, frame, 1);
        return picture;
    }
    if (frame.format == AV_PIX_FMT_YUV420P || frame.format == AV_PIX_FMT_YUVA420P) {
        CopyPlane(picture.nv12.Get(), width, height, frame, 0);
        InterleaveChroma(pChroma, width, height, frame);
    } else {
        std::memset(picture.nv12.Get(), 0, GetNv12Size(width, height));   // (no other format of a movie's is known)
    }
    if (!m_pScaler || m_ScalerWidth != width || m_ScalerHeight != height || m_ScalerFormat != frame.format) {
        m_pScaler.reset(sws_getContext(width, height, static_cast<AVPixelFormat>(frame.format), width, height, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr,
                                       nullptr));
        m_ScalerWidth = width, m_ScalerHeight = height, m_ScalerFormat = frame.format;
    }
    u8* pTo[4] = {picture.rgba.Get()};
    const int strides[4] = {width * 4};
    if (m_pScaler) sws_scale(m_pScaler.get(), frame.data, frame.linesize, 0, height, pTo, strides);
    return picture;
}

// ---- the game's side ----

bool VideoDecoder::Submit(const Submission& submission) {
    const host::ScopedLock lock(m_Mutex);
    if (submission.size != 0 && !HasRoom()) return false;
    if (submission.pData && submission.size != 0) {
        if (submission.size > INT_MAX - AV_INPUT_BUFFER_PADDING_SIZE) {
            host::Log("video: submit of %#llx bytes left out", ToLog(submission.size));
        } else if (Packet pPacket(av_packet_alloc()); pPacket && av_new_packet(pPacket.get(), static_cast<int>(submission.size)) == 0) {
            std::memcpy(pPacket->data, submission.pData, submission.size);
            pPacket->pts = submission.time;
            m_Inputs.push_back(std::move(pPacket));
            ++m_InputCount;
        }
    }
    if (submission.isLast) m_Inputs.push_back(nullptr);
    ++m_SubmitCount;
    const bool isOfFew = m_SubmitsToLog > 0;
    if (isOfFew) --m_SubmitsToLog;
    if (IsLogged() && (isOfFew || submission.isLast)) {
        host::Log("video: submit %lld (%lld bytes, pts %lld%s)", ToLog(m_SubmitCount), ToLog(submission.size), ToLog(submission.time), submission.isLast ? ", last" : "");
    }
    FillWaiting();
    Update();
    return true;
}

int VideoDecoder::Acquire(gs::NativeSyncHandle* pOutSync) {
    const host::ScopedLock lock(m_Mutex);
    FillWaiting();
    Buffer* pBuffer = std::ranges::find_if(m_Buffers, [](const Buffer& buffer) { return !buffer.isOut && !buffer.pPool.expired(); });
    if (pBuffer == std::end(m_Buffers)) {
        Update();
        return -1;
    }
    const int index = static_cast<int>(pBuffer - m_Buffers);
    ++m_AcquireCount;
    pBuffer->isOut = true;
    *pOutSync = {};
    if (m_Waiting.empty() && !m_Outputs.empty()) {
        Deliver(index);
    } else {
        pBuffer->isEnd = false;   // (what was in it last)
        *pOutSync = gs::GetVideoFences().Give();
        m_Waiting.push_back({index, *pOutSync});
        if (IsLogged()) host::Log("video: acquire %lld: buffer %d waits for the next picture", ToLog(m_AcquireCount), index);
    }
    Update();
    return index;
}

void VideoDecoder::Release(u32 index) {
    if (index >= kBuffers) return;
    const host::ScopedLock lock(m_Mutex);
    StopWaiting(static_cast<int>(index));
    m_Buffers[index].isOut = false;
}

void VideoDecoder::Flush(const char* pWhat) {
    const host::ScopedLock lock(m_Mutex);
    if (IsLogged()) {
        host::Log("video: %s after %lld submits and %lld acquires (%zu queued, %zu submissions left)", pWhat, ToLog(m_SubmitCount), ToLog(m_AcquireCount), m_Outputs.size(),
                  m_Inputs.size());
    }
    m_SubmitsToLog = 8;
    ++m_FlushCount;
    m_Inputs.clear();
    m_InputCount = 0;
    m_Outputs.clear();
    ++m_Flushing;
    while (m_IsDecoding) m_Changed.Wait(m_Mutex);
    --m_Flushing;
    avcodec_flush_buffers(m_pContext.get());
    Update();
}

VideoDecoder::BufferState VideoDecoder::GetBufferState(u32 index) {
    if (index >= kBuffers) return {};
    const host::ScopedLock lock(m_Mutex);
    const Buffer& buffer = m_Buffers[index];
    const std::shared_ptr<ImagePool> pPool = buffer.pPool.lock();
    return {pPool ? pPool->GetWidth() : 0, pPool ? pPool->GetHeight() : 0, buffer.time, buffer.isEnd};
}

os::SystemEventType* VideoDecoder::GetReadyEvent() {
    const host::ScopedLock lock(m_Mutex);
    if (!m_pReady) {
        m_pReady = s_ReadyEvents.Take();
        os::InitializeSystemEvent(m_pReady, false, os::EventClearMode_ManualClear);
        Update();
    }
    return m_pReady;
}

/// The oldest output into the buffer
void VideoDecoder::Deliver(int index) {
    const Picture picture = std::move(m_Outputs.front());
    m_Outputs.pop_front();
    Buffer& buffer = m_Buffers[index];
    if (!picture.isEnd) {
        m_LastTime = picture.time;
        if (const std::shared_ptr<ImagePool> pPool = buffer.pPool.lock()) pPool->Store(picture);
    }
    buffer.time = m_LastTime;
    buffer.isEnd = picture.isEnd;
    if (IsLogged()) LogDelivery(picture, index);
}

void VideoDecoder::FillWaiting() {
    while (!m_Waiting.empty() && !m_Outputs.empty()) {
        const Waiting waiting = m_Waiting.front();
        Deliver(waiting.buffer);
        gs::GetVideoFences().Reach(waiting.fence);
        m_Waiting.pop_front();
    }
}

void VideoDecoder::StopWaiting(int buffer) {
    const auto at = std::ranges::find(m_Waiting, buffer, &Waiting::buffer);
    if (at == m_Waiting.end()) return;
    gs::GetVideoFences().Reach(at->fence);
    m_Waiting.erase(at);
}

/// The ready event follows the room, and the worker looks again
void VideoDecoder::Update() {
    if (m_pReady && HasRoom()) os::SignalSystemEvent(m_pReady);
    m_Changed.Broadcast();
}

void VideoDecoder::LogDelivery(const Picture& picture, int buffer) const {
    if (picture.isEnd) {
        host::Log("video: acquire %lld: the end, buffer %d", ToLog(m_AcquireCount), buffer);
        return;
    }
    if (m_AcquireCount > 8 && m_AcquireCount % 300 != 0) return;
    u64 sum = 0, count = 0;   // (some of the luma: a black or garbage picture shows)
    for (int y = 0; y < picture.height; y += 37) {
        for (int x = 0; x < picture.width; x += 41, ++count) sum += picture.nv12.Get()[static_cast<usize>(y) * static_cast<usize>(picture.width) + static_cast<usize>(x)];
    }
    host::Log("video: acquire %lld: %dx%d pts %lld into buffer %d (mean Y %lld)", ToLog(m_AcquireCount), picture.width, picture.height, ToLog(picture.time), buffer,
              ToLog(sum / std::max<u64>(count, 1)));
}

}  // namespace nn::codec::detail
