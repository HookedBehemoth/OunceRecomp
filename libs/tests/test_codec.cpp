// nn::codec: the video decoders' buffers, fences and flushes over streams without pictures, and the Opus decoder's results
#include <cstring>
#include <memory>
#include <vector>

#include "nn/codec/codec_HardwareOpusDecoder.h"
#include "nn/gs/gs_NativeSync.h"
#include "nn/os/os_Thread.h"
#include "settings_table.h"
#include "src/codec/codec_VideoDecoder.h"
#include "test_harness.h"

using namespace nn;
using codec::detail::ImagePool;
using codec::detail::VideoCodec;
using codec::detail::VideoDecoder;

namespace {

constexpr s64 kMillisecond = 1000000, kLong = 5000 * kMillisecond;
constexpr VideoDecoder::Submission kEnd{nullptr, 0, 0, true};

struct TestDecoder {
    std::vector<u8> memory = std::vector<u8>(0x4000);
    std::shared_ptr<ImagePool> pPool = std::make_shared<ImagePool>(16, 16, 4, false, memory.data(), memory.size());
    VideoDecoder decoder{VideoCodec::Vp9, 16, 16};

    TestDecoder() {
        for (u32 i = 0; i < 4; ++i) decoder.Register(i, pPool);
    }
    gs::NativeSyncHandle Acquire(int* pOutIndex = nullptr) {
        gs::NativeSyncHandle sync{};
        const int index = decoder.Acquire(&sync);
        NN_TEST_CHECK(index >= 0);
        if (pOutIndex) *pOutIndex = index;
        return sync;
    }
};

/// What one decoder reaches is no matter to another one's fences
void TestTwoDecoders() {
    TestDecoder first;
    const gs::NativeSyncHandle older = first.Acquire();
    {
        TestDecoder second;
        const gs::NativeSyncHandle newer = second.Acquire(), last = second.Acquire();
        NN_TEST_CHECK(!gs::TryWaitNativeSync(older) && !gs::TryWaitNativeSync(newer));
        second.decoder.Submit(kEnd);
        NN_TEST_CHECK(gs::TimedWaitNativeSync(newer, kLong) && !gs::TryWaitNativeSync(older) && !gs::TryWaitNativeSync(last));
    }
    NN_TEST_CHECK(!gs::TryWaitNativeSync(older));   // (the other decoder's end)
    first.decoder.Submit(kEnd);
    NN_TEST_CHECK(gs::TimedWaitNativeSync(older, kLong));
}

/// A flush drops what is not in a buffer yet, and leaves the buffers that are out as they are
void TestFlush() {
    TestDecoder test;
    int ended;
    test.Acquire(&ended);
    test.decoder.Submit(kEnd);
    for (s64 waited = 0; !test.decoder.GetBufferState(static_cast<u32>(ended)).isEnd && waited < kLong; waited += kMillisecond) os::SleepThreadForGame(kMillisecond, {});
    test.decoder.Flush("test");
    NN_TEST_CHECK(test.decoder.GetBufferState(static_cast<u32>(ended)).isEnd);
    for (int round = 0; round < 100; ++round) {
        const u8 noise[64] = {static_cast<u8>(round), 0x5A, 0x33};
        for (int i = 0; i < 6; ++i) test.decoder.Submit({noise, sizeof(noise), i, true});
        test.decoder.Flush("test");
        int index;
        const gs::NativeSyncHandle sync = test.Acquire(&index);
        NN_TEST_CHECK(sync.value != 0 && !gs::TimedWaitNativeSync(sync, kMillisecond / 5) && !test.decoder.GetBufferState(static_cast<u32>(index)).isEnd);
        test.decoder.Release(static_cast<u32>(index));
    }
}

/// The SDK's numbers
void TestOpus() {
    codec::HardwareOpusDecoderType decoder{};
    NN_TEST_CHECK(codec::InitializeHardwareOpusDecoder(&decoder, 48000, 1, nullptr, 0, 0) == 0);
    s16 samples[960];
    u64 consumed = 0;
    int count = 0;
    const auto decode = [&](std::vector<u8> packet, u64 room) {
        return codec::DecodeOpusInterleavedWithHardware(&decoder, &consumed, &count, samples, room, packet.data(), packet.size());
    };
    // (a frame of 20 ms without data)
    NN_TEST_CHECK(decode({0, 0, 0, 1, 0, 0, 0, 0, 0x78}, sizeof(samples)) == 0 && consumed == 9 && count == 960);
    NN_TEST_CHECK(decode({0, 0, 0, 1, 0, 0, 0, 0, 0x78}, sizeof(samples) - 2) == 7);
    NN_TEST_CHECK(decode({0, 0, 0, 1, 0, 0, 0}, sizeof(samples)) == 6 && decode({0, 0, 0, 2, 0, 0, 0, 0, 0x78}, sizeof(samples)) == 6);
    NN_TEST_CHECK(decode({0, 0, 0, 0, 0, 0, 0, 0}, sizeof(samples)) == 6);
    NN_TEST_CHECK(decode({0, 0, 0, 2, 0, 0, 0, 0, 0x7B, 63}, sizeof(samples)) == 4);   // (63 such frames: longer than a packet may be)
    codec::FinalizeHardwareOpusDecoder(&decoder);

    const u8 longest[8] = {0, 0, 0x05, 0xDC}, tooLong[8] = {0, 0, 0x05, 0xDD}, negative[8] = {0xFF, 0xFF, 0xFF, 0xFF};
    NN_TEST_CHECK(codec::GetOpusPacketSize(longest, 8) == 0x5E4 && codec::GetOpusPacketSize(tooLong, 8) == 0 && codec::GetOpusPacketSize(negative, 8) == 0);
    NN_TEST_CHECK(codec::GetOpusPacketSize(longest, 7) == 0);
}

}  // namespace

int main() {
    ounce_test::RegisterSettings();
    TestTwoDecoders();
    TestFlush();
    TestOpus();
    if (nn::test::g_Failures == 0) std::printf("test_codec: all passed\n");
    return nn::test::g_Failures != 0;
}
