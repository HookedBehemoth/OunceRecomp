#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/util/util_TinyMt.h"

namespace nn::vfx {

/// A random source. Every number takes one TinyMT value.
class Random {
public:
    virtual ~Random() = default;
    virtual u32 GetU32();
    virtual f32 GetF32();         // [0, 1)
    virtual f32 GetF32Signed();   // [-1, 1)
    virtual u32 GetU32Below(u32 end);

    void Seed(u32 seed);

private:
    nn::util::TinyMt m_Generator{};
    u8 m_Seeded = 0;
    u8 m_Reserved19[7] = {};
};
static_assert(sizeof(Random) == 0x20);

/// A direction spread evenly over the unit sphere: y first, then the angle about y
nn::util::Float3 GetRandomUnitVector(Random* pRandom);

}  // namespace nn::vfx
