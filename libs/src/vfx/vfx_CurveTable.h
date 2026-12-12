// The engine's curve functions (vfx_Curve.cpp's table, f_81464fd0): one for each value type, style, input and number of
// keys (vfx_CurveIds.h), made of the templates below. There are 2789 of them, so the groups of the table are made in
// five files by value type (vfx_CurveTable*.cpp, compiled side by side), which vfx_Curve.cpp gathers. A file of them
// defines VFX_CURVE_TABLE_SHARD and its value types' CURVE_SHARD_<type> as CURVE_ENTRY before it includes this.
#pragma once

#include <array>
#include <cstddef>

#include "nn/vfx/vfx_Channel.h"
#include "nn/vfx/vfx_Curve.h"

namespace nn::vfx::curve_table {

// The functions of one value type, style and input, by their number of keys
struct CurveGroup {
    ValueType type;
    CurveStyle style;
    CurveFunctionInput input;
    AnyCurveFunction (*pFunction)(s32 keyCount);
    u64 ids[CurveKindCount];
};

struct Groups {
    const CurveGroup* pGroups;
    std::size_t count;
};

// The groups of floats, integers and bools; of Float2, Float3, Float4; of matrices (vfx_CurveTable*.cpp)
Groups GroupsOfScalars();
Groups GroupsOfFloat2();
Groups GroupsOfFloat3();
Groups GroupsOfFloat4();
Groups GroupsOfMatrices();

}  // namespace nn::vfx::curve_table

#ifdef VFX_CURVE_TABLE_SHARD

#include <type_traits>
#include <utility>

#include "nn/util/util_Math.h"

namespace nn::vfx {
namespace {

// The float curves fuse their mix (f_814838b0); the vector and matrix ones round each product (f_814d30f0, f_814d3180,
// f_814d32a0)
inline f32 Mix(f32 a, f32 b, f32 ratio) { return nn::util::math::fma(a, 1.0f - ratio, ratio * b); }
inline nn::util::Float2 Mix(const nn::util::Float2& a, const nn::util::Float2& b, f32 ratio) {
    return {a.x * (1.0f - ratio) + b.x * ratio, a.y * (1.0f - ratio) + b.y * ratio};
}
inline nn::util::Float3 Mix(const nn::util::Float3& a, const nn::util::Float3& b, f32 ratio) {
    return {a.x * (1.0f - ratio) + b.x * ratio, a.y * (1.0f - ratio) + b.y * ratio, a.z * (1.0f - ratio) + b.z * ratio};
}
inline nn::util::Float4 Mix(const nn::util::Float4& a, const nn::util::Float4& b, f32 ratio) {
    return {a.x * (1.0f - ratio) + b.x * ratio, a.y * (1.0f - ratio) + b.y * ratio, a.z * (1.0f - ratio) + b.z * ratio,
            a.w * (1.0f - ratio) + b.w * ratio};
}
inline CurveMatrix Mix(const CurveMatrix& a, const CurveMatrix& b, f32 ratio) {
    CurveMatrix result;
    for (s32 i = 0; i < 16; ++i) result.m[i] = a.m[i] * (1.0f - ratio) + b.m[i] * ratio;
    return result;
}

// Ints and bools are not mixed: their linear functions give the last key's value, as the step ones
template <typename Key>
constexpr bool IsUnmixed = std::is_same_v<Key, IntKey> || std::is_same_v<Key, BoolKey>;

// The two keys around the time: the first of them
template <typename Key>
const Key* FindKeys(const Key* pKeys, s32 count, f32 time) {
    while (count != 2) {
        const s32 half = count / 2;
        if (time < pKeys[half].time) {
            count = half + 1;
        } else {
            pKeys += half;
            count -= half;
        }
    }
    return pKeys;
}

template <typename Key, CurveStyle Style, s32 Count>
decltype(Key::value) Evaluate(const Key* pKeys, f32 time) {
    const Key* pKey = FindKeys(pKeys, Count, time);
    if constexpr (Style == CurveStyle::Step || IsUnmixed<Key>) {
        // (a NaN time: the second key for the 8-byte keys, f_814a06b0 / f_81484fc0; the first for the larger ones,
        // f_814d33d0)
        if constexpr (sizeof(Key) > 8) {
            return pKey[1].time <= time ? pKey[1].value : pKey[0].value;
        } else {
            return time < pKey[1].time ? pKey[0].value : pKey[1].value;
        }
    } else {
        if (time < pKey[0].time) return pKey[0].value;
        if (pKey[1].time <= time) return pKey[1].value;
        return Mix(pKey[0].value, pKey[1].value, (time - pKey[0].time) / (pKey[1].time - pKey[0].time));
    }
}

// Looped: from 0 (f_81486610) or from a random place (f_8148ba80)
template <typename Key, CurveStyle Style, bool IsRandomStart, s32 Count>
decltype(Key::value) EvaluateLooped(const Key* pKeys, f32 time, f32 random, f32 period) {
    const f32 start = IsRandomStart ? random : 0.0f;
    return Evaluate<Key, Style, Count>(pKeys, nn::util::math::fmod(nn::util::math::fma(period, start, time), period));
}

// A curve over a particle's life: its age as a part of its lifespan (f_8148ff90)
template <typename Key, CurveStyle Style, s32 Count>
decltype(Key::value) EvaluateLife(const Key* pKeys, s32 lifespan, f32 time, f32 birthTime) {
    return Evaluate<Key, Style, Count>(pKeys, (time - birthTime) / static_cast<f32>(lifespan));
}

// The same, looped: a linear function's loop is the length as a part of the lifespan (f_814938c0, f_81499fd0), a step
// one's the length itself (f_814afa40, f_814b5970)
template <typename Key, CurveStyle Style, bool IsRandomStart, s32 Count>
decltype(Key::value) EvaluateLifeLooped(const Key* pKeys, s32 lifespan, f32 time, f32 birthTime, f32 random,
                                        f32 period) {
    const f32 life = static_cast<f32>(lifespan);
    const f32 part = (time - birthTime) / life;
    const f32 loop = Style == CurveStyle::Linear ? period / life : period;
    const f32 start = IsRandomStart ? random : 0.0f;
    return Evaluate<Key, Style, Count>(pKeys, nn::util::math::fmod(nn::util::math::fma(loop, start, part), loop));
}

// A pick: the value whose part of 0 to 1 has the random number (f_814bb870, f_814bb890, f_814da170). Two values split
// at a half, which goes to the first
template <typename Key, s32 Count>
PickValue<Key> Pick(const PickValue<Key>* pValues, f32 random) {
    if constexpr (Count == 2) {
        return random <= 0.5f ? pValues[0] : pValues[1];
    } else {
        for (s32 i = 1; i < Count; ++i) {
            if (random < static_cast<f32>(i) / static_cast<f32>(Count)) return pValues[i - 1];
        }
        return pValues[Count - 1];
    }
}

template <typename Key, CurveStyle Style, CurveFunctionInput Input, s32 Count>
AnyCurveFunction MakeFunction() {
    using In = CurveFunctionInput;
    if constexpr (Style == CurveStyle::Uniform) {
        static_assert(Input == In::Time);
        return reinterpret_cast<AnyCurveFunction>(&Pick<Key, Count>);
    } else if constexpr (Input == In::Time) {
        return reinterpret_cast<AnyCurveFunction>(&Evaluate<Key, Style, Count>);
    } else if constexpr (Input == In::Loop || Input == In::RandomStart) {
        return reinterpret_cast<AnyCurveFunction>(&EvaluateLooped<Key, Style, Input == In::RandomStart, Count>);
    } else if constexpr (Input == In::Life) {
        return reinterpret_cast<AnyCurveFunction>(&EvaluateLife<Key, Style, Count>);
    } else {
        return reinterpret_cast<AnyCurveFunction>(&EvaluateLifeLooped<Key, Style, Input == In::LifeRandom, Count>);
    }
}

template <typename Key, CurveStyle Style, CurveFunctionInput Input, std::size_t... I>
std::array<AnyCurveFunction, CurveKindCount> MakeFunctions(std::index_sequence<I...>) {
    return {MakeFunction<Key, Style, Input, static_cast<s32>(I) + MinCurveKeyCount>()...};
}

template <typename Key, CurveStyle Style, CurveFunctionInput Input>
AnyCurveFunction GroupFunction(s32 keyCount) {
    static const std::array<AnyCurveFunction, CurveKindCount> functions =
        MakeFunctions<Key, Style, Input>(std::make_index_sequence<CurveKindCount>());
    return functions[keyCount - MinCurveKeyCount];
}

}  // namespace
}  // namespace nn::vfx

// A line of vfx_CurveIds.h: its group when its value type is one of the file's (CURVE_SHARD_<type> CURVE_ENTRY)
#define CURVE_ENTRY(Type, Style, Input, ...)                                                                           \
    {ValueType::Type, CurveStyle::Style, CurveFunctionInput::Input,                                                    \
     &GroupFunction<Type##Key, CurveStyle::Style, CurveFunctionInput::Input>, {__VA_ARGS__}},
#define CURVE_SKIP(...)
#define CURVE_GROUP(Type, Style, Input, ...) CURVE_SHARD_##Type(Type, Style, Input, __VA_ARGS__)
#ifndef CURVE_SHARD_Float
#define CURVE_SHARD_Float CURVE_SKIP
#endif
#ifndef CURVE_SHARD_Int
#define CURVE_SHARD_Int CURVE_SKIP
#endif
#ifndef CURVE_SHARD_Bool
#define CURVE_SHARD_Bool CURVE_SKIP
#endif
#ifndef CURVE_SHARD_Float2
#define CURVE_SHARD_Float2 CURVE_SKIP
#endif
#ifndef CURVE_SHARD_Float3
#define CURVE_SHARD_Float3 CURVE_SKIP
#endif
#ifndef CURVE_SHARD_Float4
#define CURVE_SHARD_Float4 CURVE_SKIP
#endif
#ifndef CURVE_SHARD_Matrix
#define CURVE_SHARD_Matrix CURVE_SKIP
#endif

#endif
