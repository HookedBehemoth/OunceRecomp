// Compares gsys::SunOcclusion::UpdateView, EnvAf8::UpdateView, GpuCullCamera::Update and EnvItemCamera::Update
// (libs/src/gsys/gsys_ViewSteps.cpp) with the engine's 0x8034f8c0, 0x80351bb0, 0x80350610 and 0x80350060 from emu.py, in
// place. (EnvItemCamera's matrices are binary fractions: nothing is rounded. Its position is not compared for a matrix
// without an inverse: the engine stores what its registers hold. The sign of a 0 may differ in its block and its
// position: the engine adds 0 to each sum, and turns the position's terms another way.)
// Every word is compared exactly, except the sun's position (in the world, and on the picture). The engine fuses its
// multiply-adds, libs rounds each step. The direction has 10 roundings on either side: 20 (2^-24 each) of the position's
// second term, and 2 for the sum. The picture's numerators and w are sums of 16 products of numbers that are off by
// that: 22 for the position and 2 * 8 for the two matrices, 38, of the sum of the terms' sizes. The quotient adds 3.
// A w that is mostly cancellation (its error above a hundredth of it) is not compared.
// Two floats that are not a number are equal.
// Coverage 709 / 709. 134 of 135 planted bugs noticed; the other is a length that
// meets its limit exactly.
// Build and run: LIBS=1 hr/port/tests/run.sh view_steps [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_ViewSteps.h"

using namespace arena;
using sead::Frustum;

static double rows(const float (&row)[4], const double (&size)[3]) {
    double sum = std::fabs(row[3]);
    for (int i = 0; i < 3; i++) sum += std::fabs(row[i]) * size[i];
    return sum;
}

static bool close(const Case& k, uint32_t off) {
    if (k.kind == 3) {
        // without an inverse the engine stores what its registers hold
        const auto& m = at<nn::util::MatrixRowMajor4x3f>(k.a[2]).m;
        const uint64_t position = u(&at<gsys::EnvItemCamera>(k.a[0]).position), address = kData + off;
        const float det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) + m[0][1] * (m[1][2] * m[2][0] - m[1][0] * m[2][2]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
        const bool bothZero = at<float>(address) == 0 && wanted(off) == 0;
        if (address >= position && address < position + 12) return det == 0 || bothZero;
        const uint64_t matrix = u(at<gsys::EnvItemCamera>(k.a[0]).block.GetMemberData(0));
        return address >= matrix && address < matrix + 0x100 && bothZero;
    }
    if (k.kind != 0) return false;
    auto& sun = at<gsys::SunOcclusion>(k.a[0]);
    const uint32_t i = static_cast<uint32_t>(k.a[1]);
    const uint64_t position = u(sun.pViews[i < sun.viewCount ? i : 0].positionBlock.GetMemberData(0)), address = kData + off;
    const bool inWorld = address >= u(&sun.sunPosition) && address < u(&sun.sunPosition) + 12;
    if (!inWorld && (address < position || address >= position + 16)) return false;
    const float got = at<float>(address), want = wanted(off);
    if (std::isnan(got) || std::isnan(want)) return std::isnan(got) && std::isnan(want);

    const Frustum& frustum = at<Frustum>(k.a[2]);
    const double rounding = 1 / 16777216.0;
    const double distance = std::fabs(frustum.farZ) * 0.9;
    double size[3];
    for (int r = 0; r < 3; r++) size[r] = std::fabs(frustum.inverseView.m[r][3]) + distance;
    if (inWorld) return std::fabs(got - want) <= 22 * rounding * size[(address - u(&sun.sunPosition)) / 4];
    double inView[3];
    for (int r = 0; r < 3; r++) inView[r] = rows(frustum.view.m[r], size);
    // w from the position the engine found
    const float* p = &sun.sunPosition.x;
    double exact[3], w = frustum.projection.m[3][3];
    for (int r = 0; r < 3; r++) {
        const auto& row = frustum.view.m[r];
        exact[r] = row[3] + double(row[0]) * p[0] + double(row[1]) * p[1] + double(row[2]) * p[2];
        w += frustum.projection.m[3][r] * exact[r];
    }
    const double error = 38 * rounding, wError = error * rows(frustum.projection.m[3], inView);
    if (w == 0) w = 1e-5;
    if (wError > std::fabs(w) / 100) return true;
    const double quotient = std::fabs(want - 0.5);
    const uint64_t c = (address - position) / 4;
    const double top = c == 3 ? 0 : error * rows(frustum.projection.m[c], inView);
    const double bound = 0.5 / std::fabs(w) * top * 1.02 + (c == 3 ? 0 : quotient * wError / std::fabs(w) * 1.02) + 4 * rounding * (quotient + 0.5);
    return std::fabs(got - want) <= bound;
}

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        const uint32_t i = static_cast<uint32_t>(k.a[1]);
        if (k.kind == 0) {
            auto& sun = at<gsys::SunOcclusion>(k.a[0]);
            block(&sun.pViews[i < sun.viewCount ? i : 0].positionBlock);
            sun.UpdateView(i, at<Frustum>(k.a[2]), at<nn::util::Float3>(k.a[3]));
        } else if (k.kind == 1) {
            auto& grid = at<gsys::EnvAf8>(k.a[0]);
            block(&grid.pViews[i < grid.viewCount ? i : 0].block);
            grid.UpdateView(i, at<Frustum>(k.a[2]));
        } else if (k.kind == 3) {
            auto& item = at<gsys::EnvItemCamera>(k.a[0]);
            block(&item.block);
            item.Update(i, at<nn::util::MatrixRowMajor4x3f>(k.a[2]), at<nn::util::MatrixRowMajor4x4f>(k.a[3]));
        } else {
            auto& cull = at<gsys::GpuCullCamera>(k.a[0]);
            block(&cull.block);
            cull.Update(at<Frustum>(k.a[3]), static_cast<uint32_t>(k.a[2]));
        }
    }, close);
}
