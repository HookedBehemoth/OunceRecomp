// The game's time by the frames' own: the step at each cap, what a movie and the game's counters count, and the shape of a frame
#include <algorithm>
#include <cmath>
#include <iterator>
#include <vector>

#include "agl/agl_DisplayFrame.h"
#include "ounce/ounce_FrameTime.h"
#include "ounce/ounce_FrameWhole.h"
#include "ounce/ounce_Picture.h"
#include "test_harness.h"

using namespace ounce;

namespace {

bool IsNear(f64 value, f64 wanted, f64 most) { return std::abs(value - wanted) <= most; }

/// The game's time over frames, each `seconds(i)` long
struct Clock {
    f64 elapsed = 0, game = 0, carry = 0;

    template <typename F>
    void Run(int frames, usize window, F&& seconds) {
        std::vector<f64> samples;
        for (int i = 0; i < frames; ++i) {
            const f64 length = seconds(i);
            samples.push_back(length);
            if (samples.size() > window) samples.erase(samples.begin());
            f64 sum = 0;
            for (const f64 sample : samples) sum += sample;
            const s32 rate = FrameTime::GetRate(sum / static_cast<f64>(samples.size()) * 60, 60, &carry);
            NN_TEST_CHECK(rate >= 15 && rate <= 60 && carry >= -4);
            elapsed += length, game += 1.0 / rate;
        }
    }
};

void TestRate() {
    const auto alternating = [](int i) { return i % 2 ? 1.0 / 30 - 0.014 : 0.014; };
    const auto oneSlow = [](int i) { return i % 4 == 0 ? 1.0 / 30 : 1.0 / 90; };
    // Frames of uneven length, and a rate that is no whole number, take the time that they took
    for (const usize window : {1, 5}) {
        Clock first, second, third;
        first.Run(6000, window, alternating);
        second.Run(6000, window, oneSlow);
        third.Run(6000, window, [](int) { return 1.0 / 47.3; });
        const f64 most = (window == 1 ? 1.0 / 60 : 1.0 / 30) + 1e-8;
        NN_TEST_CHECK(IsNear(first.game, first.elapsed, most) && IsNear(second.game, second.elapsed, most) && IsNear(third.game, third.elapsed, 0.001));
    }
    f64 carry = 0;
    NN_TEST_CHECK(FrameTime::GetRate(0.5, 120, &carry) == 120 && IsNear(carry, 0, 1e-12));
    // Ten minutes of 120 Hz at a cap of 60 leave four frames to pay back, not minutes
    carry = 0;
    for (int i = 0; i < 72000; ++i) NN_TEST_CHECK(FrameTime::GetRate(0.5, 60, &carry) == 60 && carry >= -4);
    NN_TEST_CHECK(carry == -4);
    bool isPaidBack = false;
    for (int i = 0; i < 10 && !isPaidBack; ++i) isPaidBack = FrameTime::GetRate(1.5, 60, &carry) == 40;
    NN_TEST_CHECK(isPaidBack);
    // A long stall is dropped
    carry = 0;
    NN_TEST_CHECK(FrameTime::GetRate(12, 60, &carry) == 15 && IsNear(carry, 0, 1e-12) && FrameTime::GetRate(1, 60, &carry) == 60);
}

/// Presents of a game at a cap
struct Presents {
    FrameTime time;
    agl::FrameRateController controller;
    FrameTime::Pace pace;
    s64 now = 1000000000;

    explicit Presents(int cap, int fixed = 0) : pace{cap, fixed} {
        controller.rate = 60;
        time.OnPresent(now, pace, controller);
    }
    /// The frame's seconds after that many, 0: the engine's rate steps it
    f32 Run(int count, f64 seconds) {
        for (int i = 0; i < count; ++i) now += static_cast<s64>(seconds * 1e9), time.OnPresent(now, pace, controller);
        return time.GetSeconds();
    }
    /// The engine's step
    f32 Step(f32 base) const { return time.Step(base, base / static_cast<f32>(controller.rate)); }
};

void TestCaps() {
    const auto isAbout = [](f32 value, f64 wanted) { return IsNear(value, wanted, wanted * 0.001); };
    Presents fast(120);
    NN_TEST_CHECK(isAbout(fast.Run(72000, 1.0 / 120), 1.0 / 120) && fast.controller.rate == 60 && isAbout(fast.Step(60), 0.5) && isAbout(fast.Step(30), 0.25));
    NN_TEST_CHECK(isAbout(fast.Run(10, 1.0 / 40), 1.0 / 40) && fast.controller.rate == 40 && isAbout(fast.Step(60), 1.5));
    NN_TEST_CHECK(isAbout(fast.Run(10, 1.0 / 1000), 1.0 / 240) && isAbout(fast.Run(10, 0.2), 4.0 / 60));   // (the shortest step, and the longest)

    Presents usual(60);
    NN_TEST_CHECK(usual.Run(72000, 1.0 / 120) == 0 && usual.controller.rate == 60);
    bool isPaidBack = false;
    for (int i = 0; i < 24 && !isPaidBack; ++i) isPaidBack = usual.Run(1, 1.0 / 40) == 0 && usual.controller.rate == 40;
    NN_TEST_CHECK(isPaidBack && usual.Step(60) == 1.5f);

    Presents slow(30);
    NN_TEST_CHECK(slow.Run(600, 1.0 / 30) == 0 && slow.controller.rate == 30 && slow.Step(60) == 2);

    // A rate that nobody here wrote is left alone
    Presents other(60);
    other.controller.rate = 7;
    NN_TEST_CHECK(other.Run(10, 1.0 / 60) == 0 && other.controller.rate == 7);

    // The limiter's: the pace above 60 alone
    NN_TEST_CHECK(FrameTime::GetLimit(60, 120) == 120 && FrameTime::GetLimit(45, 120) == 120 && FrameTime::GetLimit(240, 120) == 240);
    NN_TEST_CHECK(FrameTime::GetLimit(45, 60) == 45 && FrameTime::GetLimit(60, 30) == 60);
}

/// A benchmark's frames, and an input recording's, step the same whatever they take
void TestFixed() {
    for (const int cap : {30, 60, 120}) {
        Presents bench(cap, 60);
        NN_TEST_CHECK(bench.Run(50, 1.0 / 400) == 0 && bench.controller.rate == 60 && (bench.controller.isLocked & 1) != 0 && bench.Step(60) == 1);
    }
    Presents fast(120, 120), slow(60, 30);
    NN_TEST_CHECK(fast.Run(50, 0.05) == 1.0f / 120 && fast.controller.rate == 60 && slow.Run(50, 0.002) == 0 && slow.controller.rate == 30);
}

void TestMovies() {
    MovieFrames frames;
    const auto player = [](u64 n) { return 0x1000 * (n + 1); };
    const auto isWithin = [](u32 got, u32 wanted, u32 most) { return got + most >= wanted && got <= wanted + most; };
    const auto run = [&](int updates, f32 seconds) {
        u32 sum = 0;
        for (int i = 0; i < updates; ++i) sum += frames.Take(player(0), seconds);
        return sum;
    };
    NN_TEST_CHECK(run(600, 0) == 600);   // (the game's own step)
    NN_TEST_CHECK(isWithin(run(600, 1.0f / 120), 300, 1) && isWithin(run(960, 1.0f / 240), 240, 1) && isWithin(run(400, 1.0f / 40), 600, 1));
    // Two at once: each its own count
    u32 first = 0, second = 0;
    for (int i = 0; i < 600; ++i) first += frames.Take(player(0), 1.0f / 120), second += frames.Take(player(1), 1.0f / 120);
    NN_TEST_CHECK(isWithin(first, 300, 1) && isWithin(second, 300, 1));
    // One that plays while others come and go, 14 of them with it all the time
    u32 mine = 0, steady = 0;
    for (u64 i = 0; i < 4800; ++i) {
        mine += frames.Take(player(0), 1.0f / 240);
        for (u64 k = 0; k < 14; ++k) steady += frames.Take(player(100 + k), 1.0f / 240);
        frames.Take(player(1000 + i), 1.0f / 240);
    }
    NN_TEST_CHECK(isWithin(mine, 1200, 1) && isWithin(steady, 14 * 1200, 14));
    // More than there are places for, in turn: each update is a first one, and starts at a drawn part. So 480 updates of half a frame give 240, 11
    // either way as one standard deviation. From 0, or from a fixed step, some would stand still
    for (const u64 players : {9, 17, 29, 40, 233, 377}) {
        std::vector<u32> sums(players);
        for (int i = 0; i < 480; ++i) {
            for (u64 k = 0; k < players; ++k) sums[k] += frames.Take(player(100000 * players + k), 1.0f / 120);
        }
        NN_TEST_CHECK(std::ranges::all_of(sums, [&](u32 sum) { return isWithin(sum, 240, 55); }));
    }
}

void TestWholeFrames() {
    WholeFrameCounts counts;
    const auto at = [](u64 n) { return 0x1000 + 8 * n; };
    const auto run = [&](u64 counter, int times, f32 amount) {
        u32 sum = 0;
        for (int i = 0; i < times; ++i) sum += counts.Take(counter, amount, true);
        return sum;
    };
    constexpr f32 kStep = 60.0f / 144;
    const u32 second = run(at(0), 144, kStep), ten = run(at(0), 1440, kStep);
    NN_TEST_CHECK((second == 60 || second == 59) && ten >= 599 && ten <= 601);
    NN_TEST_CHECK(run(at(1), 2, 0.42f) == 0 && run(at(1), 1, 0.42f) == 1 && run(at(2), 4, 1.25f) == 5);
    // (without a frame time: as the game cuts it)
    NN_TEST_CHECK(counts.Take(at(0), 0.42f, false) == 0 && counts.Take(at(0), 1.5f, false) == 1 && counts.Take(at(0), 2, false) == 2);
    NN_TEST_CHECK(counts.Take(at(0), -1, true) == 0 && counts.Take(at(0), NAN, true) == 0 && counts.Take(at(0), 0, true) == 0);
    // More counters than places: the oldest go
    for (u64 i = 0; i < 100; ++i) counts.Take(at(1000 + i), 0.5f, true);
    NN_TEST_CHECK(counts.Take(at(1099), 0.5f, true) == 1 && counts.Take(at(1000), 0.5f, true) == 0);
    // A scene's 40 water surfaces, each once a frame
    WholeFrameCounts water;
    u32 passes[40]{};
    for (int frame = 0; frame < 144; ++frame) {
        for (u64 i = 0; i < std::size(passes); ++i) passes[i] += water.Take(at(i), kStep, true);
    }
    NN_TEST_CHECK(std::ranges::all_of(passes, [](u32 count) { return count == 60 || count == 59; }));
}

void TestSavePicture() {
    constexpr f64 kGame = 16.0 / 9;
    struct Viewport {
        s32 x, y;
        u32 width, height;
        bool operator==(const Viewport&) const = default;
    };
    const auto fit = [](f64 ratio, Viewport viewport) {
        FitSavePicture(static_cast<f32>(ratio), &viewport.x, &viewport.y, &viewport.width, &viewport.height);
        return viewport;
    };
    constexpr Viewport kSave{0, 0, 543, 306};
    NN_TEST_CHECK(fit(0, kSave) == kSave);
    const auto isCentred = [](s32 start, u32 size, u32 texture) {
        const s32 before = -start, after = start + static_cast<s32>(size) - static_cast<s32>(texture);
        return before > 0 && after > 0 && std::abs(before - after) <= 1;
    };
    for (const f64 ratio : {3440.0 / 1440, 5120.0 / 1440, 2560.0 / 1080}) {   // the middle 16:9 fills the texture
        const Viewport v = fit(ratio, kSave);
        NN_TEST_CHECK(v.y == 0 && v.height == 306 && IsNear(v.width, 543 * ratio / kGame, 1) && isCentred(v.x, v.width, 543));
    }
    for (const f64 ratio : {4.0 / 3, 1.6, 1.25}) {   // the middle band, at its own shape
        const Viewport v = fit(ratio, kSave);
        NN_TEST_CHECK(v.x == 0 && v.width == 543 && IsNear(v.height, 306 * kGame / ratio, 1) && isCentred(v.y, v.height, 306));
    }
    for (const Viewport& other : {Viewport{0, 0, 3440, 1440}, Viewport{0, 0, 256, 256}, Viewport{0, 0, 543, 305}, Viewport{0, 0, 542, 306}, Viewport{1, 0, 543, 306},
                                  Viewport{0, 1, 543, 306}}) {
        NN_TEST_CHECK(fit(3440.0 / 1440, other) == other && fit(4.0 / 3, other) == other);
    }
}

void TestShape() {
    const FrameShape game = FrameShape::For(0), wide = FrameShape::For(32.0f / 9), tall = FrameShape::For(4.0f / 3);
    NN_TEST_CHECK(game.ratio == 0 && game.margin == 0 && IsNear(wide.squeeze, 0.5, 1e-6) && IsNear(wide.margin, 0.25, 1e-6) && tall.squeeze == 1 && tall.margin == 0);
}

}  // namespace

int main() {
    TestRate();
    TestCaps();
    TestFixed();
    TestMovies();
    TestWholeFrames();
    TestSavePicture();
    TestShape();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
