// agl::ResAnimCurve::EvalFloat (agl_AnimCurve.cpp, agl_AnimCurveCached.cpp) on the cases of emu.py. The cache's key, its
// frames and its flag are compared exactly, its value and factors and the result within bound.h (zero for step and linear
// word keys). Apart: the rotations' curves (0x814ee5c0, not ported), integers (test anim_curve_int).
// Build and run: LIBS=1 hr/port/tests/run.sh anim_curve_float [seed]
#include "port/tests/arena.h"
#include "port/tests/anim_curve_float/bound.h"

using namespace arena;

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        auto& curve = at<const agl::ResAnimCurve>(k.a[0]);
        auto& cache = at<agl::CurveCache>(k.a[1]);
        const float frame = bf(k.a[2]);
        const auto b = curve_bound::get(curve, frame);
        floats(&cache.value, 1, 0, b.value);
        floats(&cache.change, 3, 0, b.change);
        const float got = curve.EvalFloat(cache, frame);
        if (!libs_compare::near(fb(got), uint32_t(k.result), 0, b.result)) {
            if (std::getenv("ARENA_DEBUG")) std::printf("flags %x frame %g: engine %g libs %g bound %g\n", curve.flags, frame, bf(k.result), got, b.result);
            fail("result");
        }
    });
}
