#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace nn::vfx {

enum class ChannelKind : u32;   // vfx_Channel.h
enum class ValueType : s32;     // vfx_Channel.h

/// Curves by keys: how the values that change with the emitter's time are stored and computed.

// A key: the value from this time on. The keys are in the order of their times.
struct FloatKey {
    f32 value = 0.0f;
    f32 time = 0.0f;
};
struct Float2Key {
    nn::util::Float2 value{};
    f32 time = 0.0f;
    u32 reserved0c = 0;
};
struct Float3Key {
    nn::util::Float3 value{};
    f32 reserved0c = 0.0f;
    f32 time = 0.0f;
    u32 reserved14[3] = {};
};
struct Float4Key {
    nn::util::Float4 value{};
    f32 time = 0.0f;
    u32 reserved14[3] = {};
};
// A matrix's sixteen numbers, mixed one by one
struct CurveMatrix {
    f32 m[16];
};
struct MatrixKey {
    CurveMatrix value{};
    f32 time = 0.0f;
    u32 reserved44[3] = {};
};
struct IntKey {
    s32 value = 0;
    f32 time = 0.0f;
};
struct BoolKey {
    u8 value = 0;
    u8 reserved01[3] = {};
    f32 time = 0.0f;
};
static_assert(sizeof(FloatKey) == 0x8);
static_assert(sizeof(Float2Key) == 0x10);
static_assert(sizeof(Float3Key) == 0x20);
static_assert(sizeof(Float4Key) == 0x20);
static_assert(sizeof(MatrixKey) == 0x50);
static_assert(sizeof(IntKey) == 0x8);
static_assert(sizeof(BoolKey) == 0x8);

/// A curve's function: one for each number of keys. A looped one also takes a random number and the loop's length.
template <typename Key>
using CurveFunction = decltype(Key::value) (*)(const Key* pKeys, f32 time);
template <typename Key>
using LoopedCurveFunction = decltype(Key::value) (*)(const Key* pKeys, f32 time, f32 random, f32 period);
/// A curve over a particle's life: the function takes the lifespan, the time and the birth time and divides the age by
/// the lifespan itself
template <typename Key>
using LifeCurveFunction = decltype(Key::value) (*)(const Key* pKeys, s32 lifespan, f32 time, f32 birthTime);
template <typename Key>
using LoopedLifeCurveFunction = decltype(Key::value) (*)(const Key* pKeys, s32 lifespan, f32 time, f32 birthTime,
                                                          f32 random, f32 period);

/// A pick: the values alone, each for an equal part of 0 to 1, picked with a random number. A Float3's are 0x10 apart
template <typename Key>
struct PickValueOf {
    using Type = decltype(Key::value);
};
template <>
struct PickValueOf<Float3Key> {
    using Type = nn::util::Float4;
};
template <typename Key>
using PickValue = typename PickValueOf<Key>::Type;
template <typename Key>
using PickFunction = PickValue<Key> (*)(const PickValue<Key>* pValues, f32 random);

/// The curve functions' kinds (the id in the effect file picks one: f_81464fd0)
enum class CurveStyle {
    Linear,    // between two keys: a mix of them (of ints and bools: the last key's value, as Step)
    Step,      // the last key's value
    Uniform,   // a pick (PickFunction)
};
/// What a function's keys are read at
enum class CurveFunctionInput {
    Time,
    Loop,          // the time starts again after the loop's length
    RandomStart,   // the same, starting at a random place
    Life,          // a particle's age as a part of its lifespan
    LifeLoop,      // the same, looped: a linear function's loop is the length as a part of the lifespan, a step one's
                   // the length itself
    LifeRandom,    // the same, starting at a random place
};
/// How a set-up calls a function: its type (above) and its arguments
enum class CurveFunctionUse {
    Time,         // CurveFunction (the emitter's time, or a particle's age)
    Looped,       // LoopedCurveFunction
    Life,         // LifeCurveFunction
    LifeLooped,   // LoopedLifeCurveFunction
    Pick,         // PickFunction
    Function,     // a function of no keys (a FloatFunction channel's)
};

// A channel's curve, as ChannelAnimation::pState has it: the function, the keys, then one of the inputs
struct CurveInput {
    const f32* pTime = nullptr;
};
struct LoopedCurveInput {
    const f32* pTime = nullptr;
    const f32* pRandom = nullptr;
    f32 period = 0.0f;
    u32 reserved14 = 0;
};

constexpr s32 MinCurveKeyCount = 2;
constexpr s32 MaxCurveKeyCount = 32;
constexpr s32 CurveKindCount = MaxCurveKeyCount - MinCurveKeyCount + 1;

// ChannelAnimation::kind: of these, the number of keys above the smallest is added
constexpr s32 AnimationKind_ConstantFloat = 0;
constexpr s32 AnimationKind_ConstantFloat2 = 1;
constexpr s32 AnimationKind_ConstantFloat3 = 2;
constexpr s32 AnimationKind_ConstantInt = 5;
constexpr s32 AnimationKind_Float = 0x292;
constexpr s32 AnimationKind_FloatLooped = 0x2b1;
constexpr s32 AnimationKind_Float2 = 0x34c;
constexpr s32 AnimationKind_Float2Looped = 0x36b;
constexpr s32 AnimationKind_Float3 = 0x406;
constexpr s32 AnimationKind_Float3Looped = 0x425;
constexpr s32 AnimationKind_Int = 0x634;
constexpr s32 AnimationKind_IntLooped = 0x653;

/// The function of this id: the engine's table has 2792, one for each value type, style, input and number of keys, and
/// three of no keys. An id it does not have is fatal
using AnyCurveFunction = void (*)();
AnyCurveFunction FindCurveFunction(u64 id);
/// Fatal unless the id's function is of the value type and is called this way
void CheckCurveFunction(u64 id, ValueType type, CurveFunctionUse use);

/// Finds a curve's function for a set-up
class CurveFunctionSource {
public:
    virtual AnyCurveFunction Find(u64 id, ChannelKind kind) { return FindCurveFunction(id); }

protected:
    ~CurveFunctionSource() = default;
};

}  // namespace nn::vfx
