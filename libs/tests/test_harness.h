#pragma once

#include <cmath>
#include <cstdio>

#include "nn/types.h"

namespace nn::test {

inline s32 g_Failures = 0;

inline void Check(bool cond, const char* expr, const char* file, int line) {
    if (cond) return;
    ++g_Failures;
    std::fprintf(stderr, "%s:%d: check failed: %s\n", file, line, expr);
}

inline void CheckNear(f64 a, f64 b, f64 eps, const char* expr, const char* file, int line) {
    if (std::fabs(a - b) <= eps) return;
    ++g_Failures;
    std::fprintf(stderr, "%s:%d: not near: %s (%.9g vs %.9g, eps %.3g)\n", file, line, expr, a, b, eps);
}

}  // namespace nn::test

#define NN_TEST_CHECK(expr) nn::test::Check(static_cast<bool>(expr), #expr, __FILE__, __LINE__)
#define NN_TEST_NEAR(a, b, eps) nn::test::CheckNear((a), (b), (eps), #a ", " #b, __FILE__, __LINE__)
