#pragma once

#include <deque>
#include <memory>
#include <vector>

#include "codec_ImagePool.h"
#include "host/host_Mutex.h"
#include "host/host_Thread.h"
#include "nn/gs/gs_NativeSync.h"
#include "nn/os/os_Event.h"

struct AVCodecContext;
struct AVFrame;
struct AVPacket;

namespace nn::codec::detail {

enum class VideoCodec { Vp9, Av1 };

/// The SDK's: every buffer is out (the movie players abort on it), and no room for more input (the frame stays with the
/// player until the ready event)
constexpr u32 kResultNoBuffer = 0x1C286F, kResultInputFull = 0x1C266F;

/// A decoder with a thread of its own, as the hardware's engine: it decodes the submissions a few pictures ahead. An output,
/// a picture or the stream's end, goes into the buffers in the order they were acquired: into a free one as it is
/// acquired, or, when there is none yet, into one that is out already, whose fence is then reached
/// (nn::gs::VideoFences).
///
/// The submission marked last gives an end after the pictures still in the codec: a buffer without a picture, its isEnd
/// set. A buffer acquired after it waits until pictures come again. Flush drops what is not in a buffer yet; buffers that
/// wait go on waiting, and those that are out keep what is in them.
class VideoDecoder {
public:
    static constexpr int kBuffers = 16;

    struct Submission {
        const u8* pData;
        u64 size;
        s64 time;
        bool isLast;
    };
    struct BufferState {
        int width, height;   ///< 0: no pool
        s64 time;            ///< the end's: the last picture's
        bool isEnd;
    };

    VideoDecoder(VideoCodec codec, int width, int height);
    ~VideoDecoder();
    VideoDecoder(const VideoDecoder&) = delete;
    VideoDecoder& operator=(const VideoDecoder&) = delete;

    /// Null: the buffer has no pool any more. The pool may be destroyed before the decoder
    void Register(u32 index, const std::shared_ptr<ImagePool>& pPool);
    /// Copies the data. False: no room (a player that is refused waits, which keeps the movie's pace)
    bool Submit(const Submission& submission);
    /// A buffer for the next output; `pOutSync` is 0 when it is in it, else its fence. -1: none is free
    int Acquire(gs::NativeSyncHandle* pOutSync);
    void Release(u32 index);
    void Flush(const char* pWhat);
    BufferState GetBufferState(u32 index);
    /// Signalled while there is room for input. In the game's memory, the next decoder's when this one is gone
    os::SystemEventType* GetReadyEvent();

private:
    /// What it holds: submissions not decoded and outputs not in a buffer
    static constexpr int kMostHeld = 8;
    /// Outputs it decodes ahead: the rest is room for the pictures that the codec still holds (dav1d's delay) and the end
    static constexpr int kDecodeAhead = kMostHeld / 2;

    struct PacketDeleter {
        void operator()(AVPacket* pPacket) const;
    };
    struct FrameDeleter {
        void operator()(AVFrame* pFrame) const;
    };
    struct ContextDeleter {
        void operator()(AVCodecContext* pContext) const;
    };
    using Packet = std::unique_ptr<AVPacket, PacketDeleter>;   ///< null: the stream's end

    struct Buffer {
        std::weak_ptr<ImagePool> pPool;
        bool isOut = false;
        bool isEnd = false;
        s64 time = 0;
    };
    struct Waiting {
        int buffer;
        gs::NativeSyncHandle fence;
    };

    void Work();
    void Decode(AVPacket* pPacket);
    void TakePictures();
    Picture MakePicture(const AVFrame& frame);

    // (with the mutex held)
    bool HasRoom() const { return m_InputCount + static_cast<int>(m_Outputs.size()) < kMostHeld; }
    void Deliver(int buffer);
    void FillWaiting();
    void StopWaiting(int buffer);
    void Update();
    void LogDelivery(const Picture& picture, int buffer) const;

    // ---- the codec: the worker's, or a Flush's while the worker decodes nothing ----
    std::unique_ptr<AVCodecContext, ContextDeleter> m_pContext;
    std::unique_ptr<AVFrame, FrameDeleter> m_pFrame;
    Scaler m_pScaler;
    int m_ScalerWidth = 0, m_ScalerHeight = 0, m_ScalerFormat = -1;
    std::vector<Picture> m_Decoded;   ///< of the submission in the codec

    // ---- under the mutex ----
    host::Mutex m_Mutex;
    host::ConditionVariable m_Changed;
    std::deque<Packet> m_Inputs;
    int m_InputCount = 0;   ///< of them, with data: the end takes no room
    std::deque<Picture> m_Outputs;
    std::deque<Waiting> m_Waiting;   ///< buffers acquired before their outputs
    Buffer m_Buffers[kBuffers];
    os::SystemEventType* m_pReady = nullptr;
    s64 m_LastTime = 0;
    s64 m_SubmitCount = 0, m_AcquireCount = 0;
    int m_SubmitsToLog = 8;
    u32 m_FlushCount = 0;   ///< what was in the codec across a flush is dropped
    int m_Flushing = 0;     ///< the flushes that wait for the codec: the worker gives it nothing until they have it
    bool m_IsDecoding = false, m_IsStopping = false;

    host::ThreadRef m_Worker;
};

}  // namespace nn::codec::detail
