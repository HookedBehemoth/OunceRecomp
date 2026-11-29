#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace sead {

struct BoundBox2f {
    nn::util::Float2 min = {};  // +0x00
    nn::util::Float2 max = {};  // +0x08

    void SetUndef() {
        constexpr f32 kMax = __builtin_bit_cast(f32, 0x7f7fffffu);
        constexpr f32 kMin = __builtin_bit_cast(f32, 0xff7fffffu);
        min = {kMax, kMax};
        max = {kMin, kMin};
    }

    void Set(const nn::util::Float2& p) {
        min = p;
        max = p;
    }

    void Extend(const nn::util::Float2& p) {
        if (p.x < min.x) min.x = p.x;
        if (p.y < min.y) min.y = p.y;
        if (p.x > max.x) max.x = p.x;
        if (p.y > max.y) max.y = p.y;
    }

    nn::util::Float2 GetSize() const { return {max.x - min.x, max.y - min.y}; }
};
static_assert(sizeof(BoundBox2f) == 0x10);
static_assert(NN_OFFSETOF(BoundBox2f, min) == 0x00);
static_assert(NN_OFFSETOF(BoundBox2f, max) == 0x08);

struct BoundBox3f {
    nn::util::Float3 min = {};  // +0x00
    nn::util::Float3 max = {};  // +0x0c

    void SetUndef() {
        constexpr f32 kMax = __builtin_bit_cast(f32, 0x7f7fffffu);
        constexpr f32 kMin = __builtin_bit_cast(f32, 0xff7fffffu);
        min = {kMax, kMax, kMax};
        max = {kMin, kMin, kMin};
    }

    bool IsUndef() const { return min.x > max.x || min.y > max.y || min.z > max.z; }

    void Extend(const nn::util::Float3& p) {
        if (p.x < min.x) min.x = p.x;
        if (p.y < min.y) min.y = p.y;
        if (p.z < min.z) min.z = p.z;
        if (p.x > max.x) max.x = p.x;
        if (p.y > max.y) max.y = p.y;
        if (p.z > max.z) max.z = p.z;
    }

    bool Intersects(const BoundBox3f& other) const {
        return !(min.x > other.max.x || min.y > other.max.y || min.z > other.max.z ||
                 other.min.x > max.x || other.min.y > max.y || other.min.z > max.z);
    }

    nn::util::Float3 GetCenter() const {
        return {(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f, (min.z + max.z) * 0.5f};
    }

    nn::util::Float3 GetSize() const {
        return {max.x - min.x, max.y - min.y, max.z - min.z};
    }
};
static_assert(sizeof(BoundBox3f) == 0x18);
static_assert(NN_OFFSETOF(BoundBox3f, min) == 0x00);
static_assert(NN_OFFSETOF(BoundBox3f, max) == 0x0c);

struct Sphere3f {
    nn::util::Float3 center = {};  // +0x00
    f32 radius = 0.0f;             // +0x0c
};
static_assert(sizeof(Sphere3f) == 0x10);
static_assert(NN_OFFSETOF(Sphere3f, center) == 0x00);
static_assert(NN_OFFSETOF(Sphere3f, radius) == 0x0c);

}  // namespace sead
