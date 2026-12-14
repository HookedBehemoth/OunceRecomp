#include <cmath>
#include <cstring>

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_BitArray.h"
#include "nn/util/util_BitUtil.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_Vector.h"
#include "nn/util/util_ResDic.h"
#include "test_harness.h"

namespace {

void TestBitUtil() {
    NN_TEST_CHECK(nn::util::AlignUp<u64>(0, 16) == 0);
    NN_TEST_CHECK(nn::util::AlignUp<u64>(1, 16) == 16);
    NN_TEST_CHECK(nn::util::AlignUp<u64>(16, 16) == 16);
    NN_TEST_CHECK(nn::util::AlignUp<u64>(17, 16) == 32);
    // (in the value's type: a u32 wraps in 32 bits; an alignment of 0 gives 0)
    NN_TEST_CHECK(nn::util::AlignUp<u32>(0xfffff001u, 0x1000) == 0);
    NN_TEST_CHECK(nn::util::AlignUp<u64>(0xfffff001u, 0x1000) == 0x100000000ull);
    NN_TEST_CHECK(nn::util::AlignUp<u64>(~u64{0}, 0x1000) == 0);
    NN_TEST_CHECK(nn::util::AlignUp<u64>(5, 0) == 0);
    NN_TEST_CHECK(nn::util::AlignUp<s32>(-3, 8) == 0);
    NN_TEST_CHECK(nn::util::AlignDown<u64>(0x1fff, 0x1000) == 0x1000);
    NN_TEST_CHECK(nn::util::AlignDown<u64>(0x2000, 0x1000) == 0x2000);
    NN_TEST_CHECK(nn::util::IsAligned<u64>(0x2000, 0x1000));
    NN_TEST_CHECK(!nn::util::IsAligned<u64>(0x2001, 0x1000));
    alignas(16) u8 bytes[32] = {};
    NN_TEST_CHECK(nn::util::AlignUp(bytes + 1, 16) == bytes + 16);
    NN_TEST_CHECK(nn::util::AlignDown(bytes + 17, 16) == bytes + 16);
    // saturated: aligned stays, the top partial page becomes the last page's start
    NN_TEST_CHECK(nn::util::AlignUpSaturated<u64>(0, 0x1000) == 0);
    NN_TEST_CHECK(nn::util::AlignUpSaturated<u64>(0x1000, 0x1000) == 0x1000);
    NN_TEST_CHECK(nn::util::AlignUpSaturated<u64>(0x1001, 0x1000) == 0x2000);
    NN_TEST_CHECK(nn::util::AlignUpSaturated<u64>(~u64{0} - 0x1000, 0x1000) == ~u64{0xfff});
    NN_TEST_CHECK(nn::util::AlignUpSaturated<u64>(~u64{0}, 0x1000) == ~u64{0xfff});
    NN_TEST_CHECK(nn::util::AlignUpSaturated<u32>(0xfffff001u, 0x1000) == 0xfffff000u);
    // any multiple
    NN_TEST_CHECK(nn::util::AlignUpToMultiple<u64>(10, 3) == 12);
    NN_TEST_CHECK(nn::util::AlignUpToMultiple<u64>(12, 3) == 12);
    NN_TEST_CHECK(nn::util::AlignUpToMultiple<u64>(10, 0) == 10);
    NN_TEST_CHECK(nn::util::AlignUpToMultipleSaturated<u32>(10, 3) == 12);
    NN_TEST_CHECK(nn::util::AlignUpToMultipleSaturated<u32>(12, 3) == 12);
    NN_TEST_CHECK(nn::util::AlignUpToMultipleSaturated<u32>(0xffffffffu, 10) == 0xfffffffau);
    NN_TEST_CHECK(nn::util::AlignUpToMultipleSaturated<u32>(0, 0) == 0);
    NN_TEST_CHECK(nn::util::AlignUpToMultipleSaturated<u32>(5, 0) == 0);
    NN_TEST_CHECK(nn::util::AlignUpToMultipleSaturated<u64>(~u64{0}, 3) == ~u64{0} / 3 * 3);

    NN_TEST_CHECK(nn::util::DivideUp<u32>(0, 32) == 0);
    NN_TEST_CHECK(nn::util::DivideUp<u32>(1, 32) == 1);
    NN_TEST_CHECK(nn::util::DivideUp<u32>(32, 32) == 1);
    NN_TEST_CHECK(nn::util::DivideUp<u32>(33, 32) == 2);

    NN_TEST_CHECK(nn::util::CountLeadingZeros(0u) == 32);
    NN_TEST_CHECK(nn::util::CountLeadingZeros(0x80000000u) == 0);
    NN_TEST_CHECK(nn::util::CountLeadingZeros(1u) == 31);
    NN_TEST_CHECK(nn::util::CountLeadingZeros(0x00100000u) == 11);
}

void TestBitArray() {
    u32 words[2] = {};
    nn::util::BitArray bits(words, 40);
    NN_TEST_CHECK(bits.GetWordCount() == 2);
    NN_TEST_CHECK(!bits.Test(35));
    bits.Set(35);
    NN_TEST_CHECK(bits.Test(35));
    bits.Reset(35);
    NN_TEST_CHECK(!bits.Test(35));
    bits.Set(0);
    bits.Set(39);
    bits.Clear();
    NN_TEST_CHECK(words[0] == 0 && words[1] == 0);
}

void TestArithmetic() {
    NN_TEST_NEAR(nn::util::Sqrt(0.0f), 0.0f, 1e-6f);
    NN_TEST_NEAR(nn::util::Sqrt(4.0f), 2.0f, 1e-6f);
    NN_TEST_NEAR(nn::util::Sqrt(2.0f), 1.4142135f, 1e-5f);

    f32 s = 0.0f, c = 0.0f;
    nn::util::SinCosEst(&s, &c, 0.0f);
    NN_TEST_NEAR(s, 0.0f, 1e-5f);
    NN_TEST_NEAR(c, 1.0f, 1e-5f);

    nn::util::SinCosEst(&s, &c, 1.5707963f);
    NN_TEST_NEAR(s, 1.0f, 1e-5f);
    NN_TEST_NEAR(c, 0.0f, 1e-5f);

    nn::util::SinCosEst(&s, &c, 3.1415926f);
    NN_TEST_NEAR(s, 0.0f, 1e-5f);
    NN_TEST_NEAR(c, -1.0f, 1e-5f);

    NN_TEST_NEAR(nn::util::Log(1.0f), 0.0f, 1e-6f);
    NN_TEST_NEAR(nn::util::Log(2.718281828f), 1.0f, 1e-6f);
    NN_TEST_NEAR(nn::util::Log(10.0f), 2.3025851f, 1e-5f);

    NN_TEST_NEAR(nn::util::Exp(0.0f), 1.0f, 1e-6f);
    NN_TEST_NEAR(nn::util::Exp(1.0f), 2.7182818f, 1e-5f);
    NN_TEST_NEAR(nn::util::Exp(-2.0f), 0.13533528f, 1e-6f);
    NN_TEST_NEAR(nn::util::Exp(nn::util::Log(7.5f)), 7.5f, 1e-5f);

    NN_TEST_NEAR(nn::util::Pow(2.0f, 3.0f), 8.0f, 1e-5f);
    NN_TEST_NEAR(nn::util::Pow(2.0f, 0.5f), 1.4142135f, 1e-5f);
    NN_TEST_NEAR(nn::util::Pow(2.0f, -1.0f), 0.5f, 1e-6f);
    NN_TEST_NEAR(nn::util::Pow(-2.0f, 3.0f), -8.0f, 1e-5f);
    NN_TEST_NEAR(nn::util::Pow(-2.0f, 2.0f), 4.0f, 1e-5f);
    NN_TEST_NEAR(nn::util::Pow(5.0f, 0.0f), 1.0f, 1e-6f);

    nn::util::SinCos(&s, &c, 0.0f);
    NN_TEST_NEAR(s, 0.0f, 1e-6f);
    NN_TEST_NEAR(c, 1.0f, 1e-6f);

    nn::util::SinCos(&s, &c, 1.57079632679f);
    NN_TEST_NEAR(s, 1.0f, 1e-6f);
    NN_TEST_NEAR(c, 0.0f, 1e-6f);

    nn::util::SinCos(&s, &c, 1000.0f);
    NN_TEST_NEAR(s, 0.82687954f, 1e-5f);
    NN_TEST_NEAR(c, 0.56237908f, 1e-5f);

    NN_TEST_NEAR(nn::util::Tan(0.0f), 0.0f, 1e-6f);
    NN_TEST_NEAR(nn::util::Tan(0.78539816339f), 1.0f, 1e-6f);
    NN_TEST_NEAR(nn::util::Tan(-0.78539816339f), -1.0f, 1e-6f);
    NN_TEST_NEAR(nn::util::Tan(1000.0f), 1.4703242f, 1e-5f);
}

void TestVectorAndLookAt() {
    const nn::util::Float3 a = {3.0f, 4.0f, 0.0f};
    const nn::util::Float3 b = {1.0f, 2.0f, 3.0f};
    NN_TEST_NEAR(nn::util::VectorDot(a, b), 11.0f, 1e-6f);

    nn::util::Float3 sub = {};
    sub = nn::util::VectorSubtract(a, b);
    NN_TEST_NEAR(sub.x, 2.0f, 1e-6f);
    NN_TEST_NEAR(sub.y, 2.0f, 1e-6f);
    NN_TEST_NEAR(sub.z, -3.0f, 1e-6f);

    nn::util::Float3 cross = {};
    cross = nn::util::VectorCross({1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    NN_TEST_NEAR(cross.x, 0.0f, 1e-6f);
    NN_TEST_NEAR(cross.y, 0.0f, 1e-6f);
    NN_TEST_NEAR(cross.z, 1.0f, 1e-6f);

    nn::util::Float3 norm = {};
    const f32 len = nn::util::VectorNormalize(&norm, a);
    NN_TEST_NEAR(len, 5.0f, 1e-5f);
    NN_TEST_NEAR(norm.x, 0.6f, 1e-5f);
    NN_TEST_NEAR(norm.y, 0.8f, 1e-5f);
    NN_TEST_NEAR(norm.z, 0.0f, 1e-6f);

    const f32 zeroLen = nn::util::VectorNormalize(&norm, {0.0f, 0.0f, 0.0f});
    NN_TEST_NEAR(zeroLen, 0.0f, 1e-6f);
    NN_TEST_NEAR(norm.x, 0.0f, 1e-6f);

    nn::util::MatrixRowMajor4x3f view = {};
    nn::util::MatrixLookAtRightHanded(&view, nn::util::Float3{0.0f, 0.0f, 5.0f}, nn::util::Float3{0.0f, 0.0f, 0.0f}, nn::util::Float3{0.0f, 1.0f, 0.0f});
    NN_TEST_NEAR(view.m[0][0], 1.0f, 1e-5f);
    NN_TEST_NEAR(view.m[1][1], 1.0f, 1e-5f);
    NN_TEST_NEAR(view.m[2][2], 1.0f, 1e-5f);
    NN_TEST_NEAR(view.m[2][3], -5.0f, 1e-5f);

    nn::util::MatrixRowMajor4x3f viewD = {};
    nn::util::MatrixLookAtRightHanded(&viewD, nn::util::Double3{1000000.0, 0.0, 5.0}, nn::util::Double3{1000000.0, 0.0, 0.0}, nn::util::Float3{0.0f, 1.0f, 0.0f});
    NN_TEST_NEAR(viewD.m[0][0], 1.0f, 1e-5f);
    NN_TEST_NEAR(viewD.m[0][3], -1000000.0f, 1e-3f);
    NN_TEST_NEAR(viewD.m[2][3], -5.0f, 1e-5f);
}

void TestMatrixInverse() {
    const nn::util::MatrixRowMajor4x3f m34 = {{
        {2.0f, 0.0f, 0.0f, 4.0f},
        {0.0f, 4.0f, 0.0f, -8.0f},
        {0.0f, 0.0f, 0.5f, 3.0f},
    }};
    nn::util::MatrixRowMajor4x3f inv34 = {};
    NN_TEST_CHECK(nn::util::MatrixInverse(&inv34, m34));
    NN_TEST_NEAR(inv34.m[0][0], 0.5f, 1e-5f);
    NN_TEST_NEAR(inv34.m[0][3], -2.0f, 1e-5f);
    NN_TEST_NEAR(inv34.m[1][1], 0.25f, 1e-5f);
    NN_TEST_NEAR(inv34.m[1][3], 2.0f, 1e-5f);
    NN_TEST_NEAR(inv34.m[2][2], 2.0f, 1e-5f);
    NN_TEST_NEAR(inv34.m[2][3], -6.0f, 1e-5f);

    const nn::util::MatrixRowMajor4x4f m44 = {{
        {1.0f, 2.0f, 0.0f, 3.0f},
        {0.0f, 1.0f, 0.0f, 4.0f},
        {0.0f, 0.0f, 2.0f, 5.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
    }};
    nn::util::MatrixRowMajor4x4f inv44 = {};
    NN_TEST_CHECK(nn::util::MatrixInverse(&inv44, m44));
    for (s32 r = 0; r < 4; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            f32 sum = 0.0f;
            for (s32 k = 0; k < 4; ++k) sum += m44.m[r][k] * inv44.m[k][c];
            NN_TEST_NEAR(sum, r == c ? 1.0f : 0.0f, 1e-5f);
        }
    }

    const nn::util::MatrixColumnMajor4x3f cm = {{
        {0.0f, 1.0f, 0.0f, 0.0f},
        {-1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
        {3.0f, 5.0f, 7.0f, 0.0f},
    }};
    nn::util::MatrixColumnMajor4x3f invCm = {};
    NN_TEST_CHECK(nn::util::MatrixInverse(&invCm, cm));
    nn::util::MatrixColumnMajor4x3f prod = {};
    prod = nn::util::MatrixMultiply(cm, invCm);
    NN_TEST_NEAR(prod.c[0].x, 1.0f, 1e-5f);
    NN_TEST_NEAR(prod.c[1].y, 1.0f, 1e-5f);
    NN_TEST_NEAR(prod.c[2].z, 1.0f, 1e-5f);
    NN_TEST_NEAR(prod.c[3].x, 0.0f, 1e-5f);
    NN_TEST_NEAR(prod.c[3].y, 0.0f, 1e-5f);
    NN_TEST_NEAR(prod.c[3].z, 0.0f, 1e-5f);
}

// The architecture's estimates for a few inputs, as bits
u32 Bits(f32 x) {
    u32 b;
    std::memcpy(&b, &x, sizeof(b));
    return b;
}

void TestSlerpRotation() {
    using M = nn::util::MatrixRowMajor4x3f;
    const M identity = M::Identity();
    // 90 degrees about z (x to y), translated: half of it is 45 degrees, the translation 0
    const M quarter = {{{0.0f, -1.0f, 0.0f, 5.0f}, {1.0f, 0.0f, 0.0f, 6.0f}, {0.0f, 0.0f, 1.0f, 7.0f}}};
    const M half = identity.SlerpRotation(quarter, 0.5f);
    const f32 c = std::sqrt(0.5f);
    const auto near = [](f32 a, f32 b) { return std::fabs(a - b) < 1e-5f; };
    NN_TEST_CHECK(near(half.m[0][0], c) && near(half.m[0][1], -c) && near(half.m[1][0], c) && near(half.m[1][1], c));
    NN_TEST_CHECK(near(half.m[2][2], 1.0f) && half.m[0][3] == 0.0f && half.m[1][3] == 0.0f && half.m[2][3] == 0.0f);
    // the ends are the two rotations
    const M end = identity.SlerpRotation(quarter, 1.0f);
    NN_TEST_CHECK(near(end.m[0][1], -1.0f) && near(end.m[1][0], 1.0f) && near(end.m[0][0], 0.0f));
    const M start = identity.SlerpRotation(quarter, 0.0f);
    NN_TEST_CHECK(near(start.m[0][0], 1.0f) && near(start.m[1][1], 1.0f) && near(start.m[0][1], 0.0f));
    // a quaternion and back
    const nn::util::Float4 q = quarter.ToQuaternion();
    NN_TEST_CHECK(near(q.z, c) && near(q.w, c) && near(q.x, 0.0f) && near(q.y, 0.0f));
}

void TestReciprocal() {
    NN_TEST_CHECK(Bits(nn::util::ReciprocalEst(1.0f)) == 0x3f7f8000u);
    NN_TEST_CHECK(Bits(nn::util::ReciprocalEst(3.0f)) == 0x3eaa8000u);
    NN_TEST_CHECK(Bits(nn::util::ReciprocalEst(-2.0f)) == 0xbeff8000u);
    NN_TEST_CHECK(Bits(nn::util::ReciprocalEst(0.0f)) == 0x7f800000u);
    NN_TEST_CHECK(Bits(nn::util::ReciprocalEst(-0.0f)) == 0xff800000u);
    NN_TEST_CHECK(nn::util::ReciprocalEst(INFINITY) == 0.0f);
    NN_TEST_NEAR(nn::util::VectorReciprocal(3.0f), 1.0f / 3.0f, 1e-7f);
    NN_TEST_NEAR(nn::util::VectorReciprocal(-0.125f), -8.0f, 1e-5f);
    NN_TEST_CHECK(Bits(nn::util::ReciprocalSqrtEst(1.0f)) == 0x3f7f8000u);
    NN_TEST_CHECK(Bits(nn::util::ReciprocalSqrtEst(4.0f)) == 0x3eff8000u);
    NN_TEST_CHECK(Bits(nn::util::ReciprocalSqrtEst(2.0f)) == 0x3f348000u);
    NN_TEST_CHECK(Bits(nn::util::ReciprocalSqrtEst(0.0f)) == 0x7f800000u);
    NN_TEST_CHECK(nn::util::ReciprocalSqrtEst(INFINITY) == 0.0f);
    NN_TEST_NEAR(nn::util::VectorReciprocalSqrt(2.0f), 0.70710678f, 1e-6f);
}

void TestMemory() {
    u8 src[4] = {1, 2, 3, 4};
    u8 dst[4] = {};
    nn::util::CopyMemory(dst, src, 4);
    NN_TEST_CHECK(dst[0] == 1 && dst[3] == 4);
    nn::util::FillMemory(dst, 0xaa, 4);
    NN_TEST_CHECK(dst[0] == 0xaa && dst[3] == 0xaa);
}

}  // namespace

/// A dictionary built over keys finds each of them, and no other
void TestResDic() {
    struct Key {
        u16 length;
        char text[14];
    };
    static const Key s_Keys[] = {{0, ""}, {4, "Abcd"}, {4, "Abce"}, {2, "Ab"}, {7, "Texture"}, {1, "T"}, {5, "Tex_A"}};
    constexpr s32 Count = static_cast<s32>(sizeof(s_Keys) / sizeof(s_Keys[0])) - 1;
    alignas(8) u8 storage[sizeof(nn::util::ResDic) + sizeof(nn::util::ResDic::Entry) * Count] = {};
    auto& dic = *reinterpret_cast<nn::util::ResDic*>(storage);
    dic.count = Count;
    for (s32 i = 0; i <= Count; ++i) dic.entries[i].pKey = reinterpret_cast<const nn::util::ResString*>(&s_Keys[i]);
    dic.Build();
    for (s32 i = 1; i <= Count; ++i) NN_TEST_CHECK(dic.FindIndex(s_Keys[i].text, s_Keys[i].length) == i - 1);
    NN_TEST_CHECK(dic.FindIndex("Abc", 3) == nn::util::ResDic::Npos);
    NN_TEST_CHECK(dic.FindIndex("Tex_B", 5) == nn::util::ResDic::Npos);
}

int main() {
    TestBitUtil();
    TestBitArray();
    TestArithmetic();
    TestVectorAndLookAt();
    TestMatrixInverse();
    TestSlerpRotation();
    TestReciprocal();
    TestMemory();
    TestResDic();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
