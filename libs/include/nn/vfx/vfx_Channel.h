#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/vfx/vfx_Curve.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {

/// How an effect file stores a channel's value (desc bits 0..9). The engine knows the kinds 0 to 0x7c: the constants
/// (0 to 0x32), the kinds whose state is a function the curve source gives (FloatFunction and the six after it), and
/// the curves and lists (the others from 0x3b), each with its own builder.
/// A constant number comes from one of three places: the description's argument, a table in the program, or the file.
enum class ChannelKind : u32 {
    FloatFile = 0,
    FloatWhole = 1,           // the argument, a signed whole number
    FloatTable = 2,           // the table's entry at the argument
    Float2 = 3,
    Float2Whole = 4,          // 3 kinds: for x, y, xy; the others are 0
    Float2Table = 7,
    Float2File = 10,
    Float3 = 13,
    Float3Whole = 14,         // 7 kinds: for x, y, z, xy, yz, xz, xyz
    Float3Table = 21,
    Float3File = 28,
    Float4 = 35,              // all four in the file
    Float4WholeX = 36,        // 5 kinds: for x, y, z, w, xyzw
    Float4Whole = 40,         // for xyzw
    Float4FileW = 41,         // 5 kinds, one number in the file: for w, x, y, z, xyzw
    Matrix = 46,              // 16 numbers in the file
    IntFile = 47,
    IntWhole = 48,
    Bool = 49,
    Empty = 50,               // a Float4 that the program sets
    FloatFunction = 58,       // the state is a function the curve source gives for the id in the file
    Float2Function = 70,
    Float3Function = 76,
    Float4Function = 82,
    MatrixFunction = 88,
    IntFunction = 94,
    BoolFunction = 109,
    FloatCurve = 69,
    Float2Curve = 75,
    Float3Pick = 80,          // one of a list, picked with a random number
    Float3Curve = 81,
    IntCurve = 108,
};

/// What a curve or a list is read with: a channel description's argument
enum class CurveInputType : u16 {
    EmitterTime = 3,
    ParticleAge = 5,
    ParticleRandom = 6,
    ParticleLife = 8,         // the age as a part of the lifespan
};

/// Constants in an effect file: the description, then the numbers
struct FloatConstantDesc : AttributeChannelDesc {
    f32 values[4] = {};
};
struct IntConstantDesc : AttributeChannelDesc {
    s32 value = 0;
};

/// The keys of curves in an effect file
struct FloatFileKey {
    f32 value = 0.0f;
    f32 time = 0.0f;
};
struct Float2FileKey {
    nn::util::Float2 value{};
    f32 time = 0.0f;
};
struct Float3FileKey {
    nn::util::Float3 value{};
    f32 time = 0.0f;
};
struct IntFileKey {
    s32 value = 0;
    f32 time = 0.0f;
};

/// A curve in an effect file
template <typename FileKey>
struct CurveDesc : AttributeChannelDesc {
    using Value = decltype(FileKey::value);

    u64 functionId = 0;
    const FileKey* pKeys = nullptr;
    s32 keyCount = 0;
    s32 keyStride = 0;
    Value minimum{};
    Value maximum{};
    f32 period = 0.0f;
    u8 isLooped = 0;
    u8 isRandomStart = 0;
};
static_assert(NN_OFFSETOF(CurveDesc<FloatFileKey>, isLooped) == 0x34);
static_assert(NN_OFFSETOF(CurveDesc<Float2FileKey>, isLooped) == 0x3c);
static_assert(NN_OFFSETOF(CurveDesc<Float3FileKey>, isLooped) == 0x44);

/// A list to pick from in an effect file
struct PickDesc : AttributeChannelDesc {
    u64 functionId = 0;
    const nn::util::Float3* pValues = nullptr;
    s32 valueCount = 0;
    s32 valueStride = 0;
};

/// A curve's inputs, after the keys of its state (the emitter's time: CurveInput, LoopedCurveInput). The looped forms
/// start at a random place.
struct ParticleAgeInput {
    const f32* pTime = nullptr;
    ParticleAttributeRef birthTime{};
    f32 period;
    u8 isLooped;              // set only when the curve is looped
};
struct LoopedParticleAgeInput {
    const f32* pTime = nullptr;
    ParticleAttributeRef birthTime{};
    ParticleAttributeRef random{};
    f32 period = 0.0f;
    u8 isLooped = 1;
};
struct ParticleLifeInput {
    const f32* pTime = nullptr;
    ParticleAttributeRef birthTime{};
    ParticleAttributeRef lifespan{};
    f32 period = 0.0f;
    u8 isLooped = 0;
};
struct LoopedParticleLifeInput {
    const f32* pTime = nullptr;
    ParticleAttributeRef birthTime{};
    ParticleAttributeRef lifespan{};
    ParticleAttributeRef random{};
    f32 period = 0.0f;
};
static_assert(sizeof(ParticleAgeInput) == 0x28);
static_assert(sizeof(LoopedParticleAgeInput) == 0x40);
static_assert(sizeof(ParticleLifeInput) == 0x40);
static_assert(sizeof(LoopedParticleLifeInput) == 0x58);

/// The kinds of a value (ChannelValue::type), and of its constant animation
enum class ValueType : s32 {
    Float = 0,
    Float2 = 1,
    Float3 = 2,
    Float4 = 3,
    Matrix = 4,
    Int = 5,
    Bool = 6,
};

/// ChannelAnimation::kind of a curve: the value type's first kind, then one kind for each number of keys for each of
/// these inputs, in this order
enum class CurveInputKind : s32 {
    EmitterTime,
    EmitterTimeLooped,
    ParticleAge,
    ParticleLife,
    ParticleAgeLooped,
    ParticleLifeLooped,
};
/// A channel's smallest and largest values: of its curve, or its constant twice (vfx_Channel.cpp). Unchanged for
/// other kinds
void ReadFloatRange(f32* pOut, const AttributeChannelDesc& desc);
void ReadFloat2Range(nn::util::Float2* pOut, const AttributeChannelDesc& desc);
void ReadFloat3Range(nn::util::Float3* pOut, const AttributeChannelDesc& desc);
void ReadIntRange(s32* pOut, const AttributeChannelDesc& desc);

constexpr s32 AnimationKind_Empty = 0x98;
constexpr s32 AnimationKind_Float3Pick = 0x15b;

}  // namespace nn::vfx
