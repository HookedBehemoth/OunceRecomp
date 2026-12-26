// zstd for the engine (sead_Zstd.cpp): files at once and the decoding thread's steps, over real frames
#include <algorithm>
#include <cstring>
#include <vector>

#include "nn/os/os_LightEvent.h"
#include "sead/sead_Decompressor.h"
#include "test_harness.h"

namespace {

/// The first 3000 bytes of Content(), compressed with its first 1000 as the dictionary (zstd -19 -D), with a checksum
const u8 kDictionaryFrame[] = {
    0x28, 0xb5, 0x2f, 0xfd, 0x64, 0xb8, 0x0a, 0xc5, 0x08, 0x00, 0xb2, 0x8b, 0x21, 0x16, 0x80, 0xcf, 0x01, 0x90, 0x40, 0x02,
    0x09, 0x24, 0x90, 0x40, 0x76, 0x06, 0x76, 0x5d, 0x11, 0x11, 0x11, 0xe1, 0x19, 0x98, 0x29, 0x0d, 0xcf, 0x67, 0x14, 0xa9,
    0x37, 0x4d, 0x7a, 0xc7, 0x9b, 0x57, 0xab, 0x8c, 0xf0, 0xda, 0x17, 0x85, 0x63, 0x4d, 0xf1, 0x6a, 0x12, 0x18, 0x1c, 0xd0,
    0xde, 0x97, 0x3e, 0x98, 0x58, 0x4d, 0x3c, 0xa5, 0x1d, 0xef, 0xcd, 0xdb, 0xa8, 0x92, 0x78, 0xed, 0x21, 0x6f, 0x9a, 0x57,
    0x83, 0x2b, 0x27, 0x84, 0xae, 0xbd, 0x03, 0x6d, 0xf1, 0x6a, 0x1e, 0x07, 0x0e, 0x97, 0xb5, 0xf7, 0x66, 0x63, 0x05, 0x4d,
    0xbc, 0x96, 0x7c, 0xe1, 0xcd, 0x4b, 0x4d, 0xca, 0x24, 0x82, 0xd7, 0x7e, 0xf2, 0xa7, 0x1d, 0x5e, 0xcd, 0xd2, 0x42, 0xe9,
    0xda, 0x7b, 0x67, 0x5c, 0xad, 0x26, 0x16, 0x27, 0x34, 0xec, 0xbd, 0x19, 0xd9, 0x42, 0x83, 0xc4, 0x6b, 0xcf, 0xf2, 0x88,
    0x13, 0xcd, 0xab, 0x4e, 0x2e, 0xa8, 0x5c, 0x80, 0x98, 0xa8, 0x70, 0x5e, 0x0f, 0x30, 0xb7, 0x51, 0x68, 0x0c, 0x52, 0x30,
    0x10, 0x07, 0x51, 0xa4, 0xec, 0xfc, 0xff, 0x9f, 0xda, 0x6e, 0x13, 0x7f, 0x41, 0x56, 0x24, 0x11, 0x76, 0xca, 0x0e, 0xad,
    0x02, 0x68, 0x0a, 0xc2, 0x9c, 0xf3, 0x23, 0xc6, 0x8b, 0xeb, 0x11, 0xb3, 0xf6, 0x84, 0xe4, 0x13, 0x8a, 0x39, 0xcd, 0x2d,
    0x85, 0x3b, 0x5a, 0x3b, 0x04, 0x7a, 0x95, 0x28, 0xc2, 0xb5, 0xa3, 0x95, 0x52, 0xba, 0x54, 0x01, 0xdc, 0xf4, 0x2b, 0x7d,
    0x49, 0xff, 0x53, 0xb3, 0x5b, 0x60, 0x70, 0x95, 0x54, 0xb0, 0xaf, 0x82, 0x7e, 0x13, 0x80, 0xfd, 0x00, 0xc0, 0x63, 0x6d,
    0x05, 0x52, 0x41, 0xef, 0x34, 0xd4, 0xe5, 0xd3, 0x22, 0x86, 0x4d, 0x1b, 0x49, 0x1d, 0x60, 0xd3, 0x6f, 0x71, 0xcb, 0x92,
    0x11, 0x88, 0x96, 0x63, 0x98, 0xe3, 0xb3, 0x63, 0x62, 0xf5, 0xa6, 0x1c, 0x86, 0xd0, 0x19, 0xe0, 0xef, 0xc0, 0xb9, 0x2c,
    0x61, 0x86, 0xa3, 0xe4, 0x26, 0xf9, 0xf5, 0x2d, 0xf9, 0x02, 0x1b, 0x1e, 0x16, 0xa2,
};
constexpr u32 kContentSize = 3000;
constexpr u32 kDictionarySize = 1000;

std::vector<u8> Content(u32 size) {
    std::vector<u8> content(size);
    for (u32 i = 0; i < size; ++i) content[i] = static_cast<u8>(i % 11 != 0 ? 'a' + (i / 3 + i / 64) % 26 : '0' + i / 11 % 10);
    return content;
}

/// A frame without a dictionary: four bytes as they are, then ten times '!'
const u8 kPlainFrame[] = {0x28, 0xb5, 0x2f, 0xfd, 0x20, 14, 0x20, 0, 0, 'z', 's', 't', 'd', 0x53, 0, 0, '!'};
const char kPlainContent[] = "zstd!!!!!!!!!!";
constexpr u32 kPlainSize = 14;

struct Workspace {
    alignas(16) u8 bytes[sead::kZstdDCtxSize + 0x20000];
};
Workspace s_Workspace;

sead::ZstdDictionary* MakeDictionary(const std::vector<u8>& content) {
    static const u8 noAllocator[24] = {};   // (not asked)
    return sead::CreateZstdDictionary(content.data(), kDictionarySize, 1, 0,
                                      reinterpret_cast<const sead::ZstdAllocator&>(noAllocator));
}

void TestWholeFile() {
    const std::vector<u8> content = Content(kContentSize);
    sead::ZstdDictionary* pDictionary = MakeDictionary(content);
    NN_TEST_CHECK(pDictionary != nullptr);
    std::vector<u8> out(kContentSize);
    NN_TEST_CHECK(sead::DecompressZstdFrames(s_Workspace.bytes, out.data(), out.size(), kDictionaryFrame,
                                             sizeof kDictionaryFrame, nullptr, 0, pDictionary) == kContentSize);
    NN_TEST_CHECK(out == content);
    // an output too small: the error's number is the one the game's own zstd gives
    const usize tooSmall = sead::DecompressZstdFrames(s_Workspace.bytes, out.data(), 5, kPlainFrame, sizeof kPlainFrame,
                                                      nullptr, 0, nullptr);
    NN_TEST_CHECK(tooSmall == ~usize{0} - 0x45);
    sead::FreeZstdDictionary(pDictionary);
}

/// A job whose chunks are given as the decompressor gives them, in turn to the two halves of its input
struct Job {
    Job(u32 chunkSize, u8* pOutput, u32 room, const sead::ZstdDictionary* pDictionary) : input(chunkSize * 2) {
        std::memset(static_cast<void*>(&job), 0, sizeof job);
        nn::os::InitializeLightEvent(&job.idleEvent, false, nn::os::EventClearMode_ManualClear);
        nn::os::InitializeLightEvent(&job.stepEvent, false, nn::os::EventClearMode_ManualClear);
        job.state = sead::ZstdDecompJob::State_Start;
        job.pOutput = pOutput;
        job.outputRoom = static_cast<s32>(room);
        job.pWorkspace = s_Workspace.bytes;
        job.pStreamBuffer = s_Workspace.bytes + sead::kZstdDCtxSize;
        job.streamBufferSize = 0x20000;
        job.pInput = input.data();
        job.chunkSize = chunkSize;
        job.pDDict = pDictionary;
    }
    void Give(const u8* pData, u32 size) {
        for (u32 at = 0; at < size && job.result >= 0; at += job.chunkSize) {
            const u32 bytes = std::min(job.chunkSize, size - at);
            std::memcpy(input.data() + (job.step & 1) * job.chunkSize, pData + at, bytes);
            job.inputSize = bytes;
            nn::os::ClearLightEvent(&job.stepEvent);
            job.Step();
            NN_TEST_CHECK(nn::os::TryWaitLightEvent(&job.stepEvent));
        }
    }
    bool IsIdle() { return nn::os::TryWaitLightEvent(&job.idleEvent); }

    std::vector<u8> input;
    sead::ZstdDecompJob job;
};

void TestSteps() {
    const std::vector<u8> content = Content(kContentSize);
    sead::ZstdDictionary* pDictionary = MakeDictionary(content);
    for (const u32 chunkSize : {18u, 64u, 293u, 294u, 1024u}) {   // (the header is in the first chunk)
        std::vector<u8> out(kContentSize);
        Job job(chunkSize, out.data(), kContentSize, pDictionary);
        job.Give(kDictionaryFrame, sizeof kDictionaryFrame);
        NN_TEST_CHECK(job.job.state == sead::ZstdDecompJob::State_Done && job.job.result == 0 && job.IsIdle());
        NN_TEST_CHECK(job.job.pOutput == out.data() + kContentSize && job.job.outputRoom == 0 && out == content);
    }
    sead::FreeZstdDictionary(pDictionary);

    for (u32 chunkSize = 6; chunkSize <= sizeof kPlainFrame; ++chunkSize) {
        u8 out[kPlainSize] = {};
        Job job(chunkSize, out, kPlainSize, nullptr);
        job.Give(kPlainFrame, sizeof kPlainFrame);
        NN_TEST_CHECK(job.job.state == sead::ZstdDecompJob::State_Done && std::memcmp(out, kPlainContent, kPlainSize) == 0);
    }
}

void TestStepFailures() {
    using J = sead::ZstdDecompJob;
    u8 out[kPlainSize] = {};
    {   // the file ends inside the frame
        Job job(8, out, kPlainSize, nullptr);
        job.Give(kPlainFrame, 14);
        NN_TEST_CHECK(job.job.state == J::State_Decoding && job.job.result == 0 && !job.IsIdle());
    }
    {   // no frame
        const u8 noFrame[16] = {1, 2, 3};
        Job job(16, out, kPlainSize, nullptr);
        job.Give(noFrame, sizeof noFrame);
        NN_TEST_CHECK(job.job.state == J::State_Failed && job.job.result == -1 && job.IsIdle());
    }
    {   // an output too small
        Job job(32, out, 9, nullptr);
        job.Give(kPlainFrame, sizeof kPlainFrame);
        NN_TEST_CHECK(job.job.state == J::State_Failed && job.job.result == -2 && job.IsIdle());
    }
    {   // bytes behind the frame, in its chunk and in one of their own
        std::vector<u8> longer(kPlainFrame, kPlainFrame + sizeof kPlainFrame);
        longer.push_back(0);
        Job job(32, out, kPlainSize, nullptr);
        job.Give(longer.data(), static_cast<u32>(longer.size()));
        NN_TEST_CHECK(job.job.state == J::State_Failed && job.job.result == -3);
        Job next(sizeof kPlainFrame, out, kPlainSize, nullptr);
        next.Give(longer.data(), static_cast<u32>(longer.size()));
        NN_TEST_CHECK(next.job.state == J::State_Done && next.job.result == -3);
    }
}

}  // namespace

int main() {
    TestWholeFile();
    TestSteps();
    TestStepFailures();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
