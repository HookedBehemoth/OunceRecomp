#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace nn::vfx {

enum class ChannelKind : u32;   // vfx_Channel.h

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
struct IntKey {
    s32 value = 0;
    f32 time = 0.0f;
};
static_assert(sizeof(FloatKey) == 0x8);
static_assert(sizeof(Float2Key) == 0x10);
static_assert(sizeof(Float3Key) == 0x20);
static_assert(sizeof(IntKey) == 0x8);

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

/// The curve functions' kinds (the id in the effect file picks one: f_81464fd0)
enum class CurveStyle {
    Linear,   // between two keys: a mix of them
    Step,     // the last key's value
};
enum class CurveLoop {
    None,
    Loop,          // the time starts again after the loop's length
    RandomStart,   // the same, starting at a random place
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

/// The function of this id (of CurveFunction's or LoopedCurveFunction's type), or null: the engine has thousands, libs
/// those that the game's effect files use for values that change with the emitter's time
using AnyCurveFunction = void (*)();
AnyCurveFunction FindCurveFunction(u64 id);

/// Finds a curve's function for a set-up
class CurveFunctionSource {
public:
    virtual AnyCurveFunction Find(u64 id, ChannelKind kind) { return FindCurveFunction(id); }

protected:
    ~CurveFunctionSource() = default;
};

}  // namespace nn::vfx
