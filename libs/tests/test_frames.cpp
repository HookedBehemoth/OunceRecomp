// The frames' pace on the console's display queue, the frame rate cap, the trace of the presents and nn::vi's answers to them
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

#include "nn/vi/vi_Display.h"
#include "src/ounce/ounce_FramePacer.h"
#include "src/ounce/ounce_FrameReport.h"
#include "test_harness.h"

using namespace ounce;

int g_Cap = 60;
extern "C" int hos_fps_max(void) { return g_Cap; }

namespace {

constexpr int64_t kMillisecond = 1000000, kPeriod = 16 * kMillisecond;

void TestRates() {
    NN_TEST_CHECK(GetFrameRateCap(0, 144000) == 30 && GetFrameRateCap(1, 144000) == 60 && GetFrameRateCap(2, 60000) == 120);
    NN_TEST_CHECK(GetFrameRateCap(3, 143856) == 144 && GetFrameRateCap(3, 0) == 60 && GetFrameRateCap(3, 24000) == 60 && GetFrameRateCap(3, 360000) == 240);
    // (frames are held to a slower display above 60 alone)
    NN_TEST_CHECK(GetPaceRate(120, 75000) == 75 && GetPaceRate(120, 144000) == 120 && GetPaceRate(120, 60000) == 120 && GetPaceRate(120, 0) == 120);
    NN_TEST_CHECK(GetPaceRate(60, 75000) == 60 && GetPaceRate(30, 60000) == 30);
}

/// Frames that take `workNs` each with `active` textures: when each is presented
void RunFrames(FramePacer* pPacer, int active, int64_t workNs, bool isHeld, int64_t* pNow, int64_t* pPresents, int count) {
    for (int i = 0; i < count; ++i) {
        if (isHeld) {
            const int64_t isFree = pPacer->GetTextureFreeNs(active);
            if (isFree > *pNow) *pNow = isFree;
        }
        *pNow += workNs;
        pPacer->Present(*pNow, kPeriod, isHeld);
        pPresents[i] = *pNow;
    }
}

void TestPacer() {
    int64_t presents[40];
    const auto isEvery = [&](int from, int64_t interval) {
        for (int i = from; i < 40; ++i) {
            if (presents[i] - presents[i - 1] != interval) return false;
        }
        return true;
    };
    for (const int active : {2, 3}) {
        // A fast frame is held to the display's rate, a slow one with three textures waits for nothing
        FramePacer fast, slow;
        int64_t now = 1000 * kMillisecond;
        NN_TEST_CHECK(fast.GetTextureFreeNs(active) == 0);
        RunFrames(&fast, active, 2 * kMillisecond, true, &now, presents, 40);
        NN_TEST_CHECK(isEvery(active + 1, kPeriod));
        now = 1000 * kMillisecond;
        RunFrames(&slow, active, 27 * kMillisecond, true, &now, presents, 40);
        NN_TEST_CHECK(active == 2 || isEvery(1, 27 * kMillisecond));
    }
    // A run of frames that are not held leaves nothing to wait out
    FramePacer pacer;
    int64_t now = 1000 * kMillisecond;
    RunFrames(&pacer, 3, kMillisecond, false, &now, presents, 40);
    NN_TEST_CHECK(isEvery(1, kMillisecond) && pacer.GetTextureFreeNs(3) <= now);
    // One texture: a period after the last present; after a stall no burst to catch up
    FramePacer single;
    single.Present(100, 10, true);
    NN_TEST_CHECK(single.GetTextureFreeNs(1) == 110);
    single.Present(112, 10, true);
    NN_TEST_CHECK(single.GetTextureFreeNs(1) == 120);
    single.Present(500, 10, true);
    NN_TEST_CHECK(single.GetTextureFreeNs(1) == 510);
}

void TestPresentTrace() {
    constexpr int64_t kTimes[] = {1000000000, 1016666667, 1066666667, 9066666667, 9083333334};
    char path[] = "/tmp/present-trace-XXXXXX";
    const int file = mkstemp(path);
    NN_TEST_CHECK(file >= 0);
    std::fclose(fdopen(file, "w"));
    const auto read = [&](char* pOut, size_t capacity) {
        std::FILE* pFile = std::fopen(path, "r");
        pOut[std::fread(pOut, 1, capacity - 1, pFile)] = 0;
        std::fclose(pFile);
    };
    char text[512];
    constexpr const char* kAll =
        "frame,return_ns,interval_ns\n1,1000000000,0\n2,1016666667,16666667\n3,1066666667,50000000\n4,9066666667,8000000000\n5,9083333334,16666667\n";
    {
        PresentTrace trace(path);
        for (size_t i = 0; i < std::size(kTimes); ++i) {
            trace.Add(static_cast<int64_t>(i) + 1, kTimes[i]);
            if (i != 3) continue;
            read(text, sizeof(text));   // (written out after the stall)
            NN_TEST_CHECK(std::strlen(text) == static_cast<size_t>(std::strstr(kAll, "5,908") - kAll) && std::strncmp(text, kAll, std::strlen(text)) == 0);
        }
    }
    read(text, sizeof(text));
    NN_TEST_CHECK(std::strcmp(text, kAll) == 0);
    std::remove(path);
    PresentTrace none("");
    none.Add(1, 5);
}

void TestDisplay() {
    using namespace nn::vi;
    u8 isOn = 1;
    u32 format = 5;
    u16 nits = 7;
    NN_TEST_CHECK(QueryDisplayHdrStatus(&isOn, &format, &nits, nullptr) == 0 && isOn == 0 && format == 0 && nits == 0);
    u8 isVariable = 1;
    NN_TEST_CHECK(QueryDisplayVrrSupported(&isVariable, nullptr) == 0 && isVariable == 0);
    g_Cap = 120;
    NN_TEST_CHECK(QueryDisplayVrrSupported(&isVariable, nullptr) == 0 && isVariable == 1);
    NN_TEST_CHECK(GetLayerFrameRate() == 0 && SetLayerExtendedSwapInterval(nullptr, 2, 120) == 0 && GetLayerFrameRate() == 60);
    SetLayerExtendedSwapInterval(nullptr, 0, 120);
    NN_TEST_CHECK(GetLayerFrameRate() == 0);
    SetLayerExtendedSwapInterval(nullptr, 1, 90), ClearLayerExtendedSwapInterval(nullptr);
    NN_TEST_CHECK(GetLayerFrameRate() == 0);
}

}  // namespace

int main() {
    TestRates();
    TestPacer();
    TestPresentTrace();
    TestDisplay();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
