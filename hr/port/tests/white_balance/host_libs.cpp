// Compares gsys::EnvWhiteBalance::Update (libs/src/gsys/gsys_WhiteBalance.cpp) with the engine's
// scene_white_balance_update from emu.py, in place. Every word is compared exactly, except the nine numbers of the
// matrix (in the object, and their copy in the block).
//
// Why the matrix may differ: the engine does a multiply and an add in one step, libs rounds after each.
// How much it may differ, counted in roundings (one is 2^-24 of a value):
// - the white's color: 8 steps, times 3 for the subtraction in ConvertUvToXy's divisor, plus 4 to add it up: 28;
// - a cone sum: 4 more, and all of them grow by "cancel", the size of the sum's terms over the size of the sum. The
//   sum can come out close to 0 (warm whites), so cancel is worked out for each case, in doubles;
// - a scale: 2 more. Then three matrix products, 5 steps each, whose own subtractions at most double the error: times 8.
// So: 8 * (32 * cancel + 17) roundings of the matrix's largest number.
// A matrix that is not a number (temperature 0, endless or not a number) must not be one here either.
// Coverage 500 / 515: not reached is a color too short or too long to measure (the formula makes none).
// Planted bugs: 14 not noticed, none changes a result: loop ends and array sizes one longer, the two daylight formulas at
// their border (they meet there, closer than the bound), a z of 1e-4 in a direction (below the rounding).
// Build and run: LIBS=1 hr/port/tests/run.sh white_balance [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_WhiteBalance.h"

using namespace arena;

// the matrix number that an offset of the arena holds (the object's or the block's), -1: none
static int matrix_index(const Case& k, uint32_t off) {
    const uint64_t address = kData + off;
    const auto& balance = at<gsys::EnvWhiteBalance>(k.a[0]);
    for (int row = 0; row < 3; row++) {
        const uint64_t places[2] = {u(&balance.rows[row]), u(balance.block.GetMemberData(gsys::EnvWhiteBalance::Member_Rows + row))};
        for (uint64_t place : places)
            if (address >= place && address < place + 12) return 3 * row + static_cast<int>(address - place) / 4;
    }
    return -1;
}

struct Color { double x, y; };
static Color to_xy(double u, double v) {
    const double w = 2 * u - 8 * v + 4;
    return {3 * u / w, 2 * v / w};
}

// the largest growth of an error in the three cone sums
static double cancel(double t, double tint) {
    const double r = 0.999443948 / t;
    const double x = t * 1.00055635 > 7000 ? 0.23704 + r * (247.48 + r * (1901800 - r * 2.0064e9)) : 0.244063 + r * (99.11 + r * (2967800 - r * 4.607e9));
    const double u = (0.860117757 + 1.54118254e-4 * t + 1.28641212e-7 * t * t) / (1 + 8.42420235e-4 * t + 7.08145163e-7 * t * t);
    const double v = (0.317398726 + 4.22806245e-5 * t + 4.20481691e-8 * t * t) / (1 - 2.89741816e-5 * t + 1.61456053e-7 * t * t);
    const double d = tint * 0.05 / std::hypot(u, v);
    const Color body = to_xy(u, v), tinted = to_xy(u - v * d, v + u * d);
    const Color base = t < 4000 ? body : Color{x, -(x * (3 * x - 2.87) + 0.275)};
    const Color white = {base.x + tinted.x - body.x, base.y + tinted.y - body.y};
    const double X = white.x / white.y, Z = (1 - white.x - white.y) / white.y;
    const double terms[3][3] = {{0.8951 * X, 0.2664, -0.1614 * Z}, {-0.7502 * X, 1.7135, 0.0367 * Z}, {0.0389 * X, -0.0685, 1.0296 * Z}};
    double most = 1;
    for (const double* e : terms) most = std::fmax(most, (std::fabs(e[0]) + std::fabs(e[1]) + std::fabs(e[2])) / std::fabs(e[0] + e[1] + e[2]));
    return most;
}

static bool close(const Case& k, uint32_t off) {
    if (matrix_index(k, off) < 0) return false;
    const auto& balance = at<gsys::EnvWhiteBalance>(k.a[0]);
    const float got = bf(at<uint32_t>(kData + off)), want = wanted(off);
    if (std::isnan(got) || std::isnan(want)) return std::isnan(got) && std::isnan(want);
    float largest = 0.0f;
    for (int i = 0; i < 9; i++) largest = std::fmax(largest, std::fabs(bf(at<uint32_t>(u(&balance.rows[0]) + 4 * i))));
    const double limit = 8 * (32 * cancel(balance.temperature, balance.tint) + 17) / 16777216.0 * largest;
    static double worst = 0;
    const double share = std::fabs(got - want) / limit;
    if (std::getenv("WORST") && share > worst) std::printf("worst share of the limit %g\n", worst = share);
    return share <= 1;
}

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        auto& balance = at<gsys::EnvWhiteBalance>(k.a[0]);
        block(&balance.block);
        balance.Update();
    }, close);
}
