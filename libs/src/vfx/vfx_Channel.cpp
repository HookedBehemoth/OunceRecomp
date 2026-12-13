// The channels of an effect: their table, the memory they need, and the values they start with
// (ParticleAttributeBuffer::InitChannels f_812ef8c0, InitRecords f_812efb80). The engine has a function for each number of
// keys of a curve. Here one function does all of them. The curve and list kinds other than the game's are not here yet.
#include "nn/util/util_MinMax.h"
#include "nn/vfx/vfx_Channel.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

#include "engine/engine_System.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_Memory.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/util/util_BitUtil.h"

namespace nn::vfx {
namespace {

// What new records are filled with
constexpr u8 NewRecordFill = 0x6f;

// The numbers that descriptions name by index
const f32 ConstantTable[] = {
    -0.9f, -0.8f, -0.75f, -0.7f, -0.6f, -0.5f, -0.4f, -0.3f, -0.25f, -0.2f, -0.1f, -0.09f, -0.08f, -0.075f, -0.07f,
    -0.06f, -0.05f, -0.04f, -0.03f, -0.025f, -0.02f, -0.01f, -0.0075f, -0.005f, -0.0025f, -0.001f, -0.0005f, -0.0001f,
    0.0001f, 0.0002f, 0.0003f, 0.0004f, 0.0005f, 0.0006f, 0.0007f, 0.0008f, 0.0009f, 0.001f, 0.002f, 0.0025f, 0.003f,
    0.004f, 0.005f, 0.006f, 0.007f, 0.0075f, 0.008f, 0.009f, 0.01f, 0.02f, 0.025f, 0.03f, 0.04f, 0.05f, 0.06f, 0.07f,
    0.075f, 0.08f, 0.09f, 0.1f, 0.11f, 0.12f, 0.13f, 0.14f, 0.15f, 0.16f, 0.17f, 0.18f, 0.19f, 0.2f, 0.21f, 0.22f,
    0.23f, 0.24f, 0.25f, 0.26f, 0.27f, 0.28f, 0.29f, 0.3f, 0.31f, 0.32f, 0.33f, 0.34f, 0.35f, 0.36f, 0.37f, 0.38f,
    0.39f, 0.4f, 0.41f, 0.42f, 0.43f, 0.44f, 0.45f, 0.46f, 0.47f, 0.48f, 0.49f, 0.5f, 0.51f, 0.52f, 0.53f, 0.54f,
    0.55f, 0.56f, 0.57f, 0.58f, 0.59f, 0.6f, 0.61f, 0.62f, 0.63f, 0.64f, 0.65f, 0.66f, 0.67f, 0.68f, 0.69f, 0.7f,
    0.71f, 0.72f, 0.73f, 0.74f, 0.75f, 0.76f, 0.77f, 0.78f, 0.79f, 0.8f, 0.81f, 0.82f, 0.83f, 0.84f, 0.85f, 0.86f,
    0.87f, 0.88f, 0.89f, 0.9f, 0.91f, 0.92f, 0.93f, 0.94f, 0.95f, 0.96f, 0.97f, 0.98f, 0.99f, 0.999f, 0.9999f, 1.01f,
    1.02f, 1.03f, 1.04f, 1.05f, 1.06f, 1.07f, 1.08f, 1.09f, 1.1f, 1.2f, 1.3f, 1.4f, 1.5f, 1.6f, 1.7f, 1.8f, 1.9f,
    2.5f, 3.6f,
};

// Which components a constant sets: a bit for each, by the kind's place in its group
constexpr u8 Float2Masks[] = {1, 2, 3};
constexpr u8 Float3Masks[] = {1, 2, 4, 3, 6, 5, 7};
// The one-number Float4 kinds: by whole number (x, y, z, w, xyzw), and by number in the file (w, x, y, z, xyzw)
constexpr u8 Float4WholeMasks[] = {1, 2, 4, 8, 0xf};
constexpr u8 Float4FileMasks[] = {8, 1, 2, 4, 0xf};
constexpr u64 MatrixSize = 0x40;

// The kinds whose state is only a function, and the animation kind each gets
constexpr struct {
    ChannelKind kind;
    s32 animationKind;
    ValueType type;
} FunctionKinds[] = {
    {ChannelKind::FloatFunction, 0x7, ValueType::Float},    {ChannelKind::Float2Function, 0x23, ValueType::Float2},
    {ChannelKind::Float3Function, 0x2d, ValueType::Float3}, {ChannelKind::Float4Function, 0x37, ValueType::Float4},
    {ChannelKind::MatrixFunction, 0x41, ValueType::Matrix}, {ChannelKind::IntFunction, 0x4b, ValueType::Int},
    {ChannelKind::BoolFunction, 0x70, ValueType::Bool},
};

bool IsFunctionKind(ChannelKind kind) {
    return std::any_of(std::begin(FunctionKinds), std::end(FunctionKinds), [&](const auto& e) { return e.kind == kind; });
}

constexpr ChannelKind operator+(ChannelKind kind, s32 offset) {
    return ChannelKind(static_cast<s32>(kind) + offset);
}

bool IsInGroup(ChannelKind kind, ChannelKind first, s32 count) { return kind >= first && kind < first + count; }

f32 ReadWhole(const AttributeChannelDesc& desc) { return static_cast<f32>(static_cast<s16>(desc.GetArgument())); }
f32 ReadTable(const AttributeChannelDesc& desc) { return ConstantTable[desc.GetArgument()]; }
const FloatConstantDesc& AsFloats(const AttributeChannelDesc& desc) { return static_cast<const FloatConstantDesc&>(desc); }
f32 ReadFile(const AttributeChannelDesc& desc) { return AsFloats(desc).values[0]; }

s32 ReadInt(const AttributeChannelDesc& desc) {
    if (desc.GetChannelKind() == ChannelKind::IntWhole) return desc.GetArgument();
    return static_cast<const IntConstantDesc&>(desc).value;
}

f32 ReadFloat(const AttributeChannelDesc& desc) {
    switch (desc.GetChannelKind()) {
    case ChannelKind::FloatWhole:
        return ReadWhole(desc);
    case ChannelKind::FloatTable:
        return ReadTable(desc);
    default:
        return ReadFile(desc);
    }
}

// A constant of several numbers: either all in the file, or one number and the components it is for
template <s32 Count>
void ReadVector(f32* pOut, const AttributeChannelDesc& desc, ChannelKind whole, ChannelKind table, ChannelKind file,
                const u8 (&masks)[Count], s32 componentCount) {
    const ChannelKind kind = desc.GetChannelKind();
    f32 number = 0.0f;
    s32 index = 0;
    if (IsInGroup(kind, whole, Count)) {
        number = ReadWhole(desc);
        index = static_cast<s32>(kind) - static_cast<s32>(whole);
    } else if (IsInGroup(kind, table, Count)) {
        number = ReadTable(desc);
        index = static_cast<s32>(kind) - static_cast<s32>(table);
    } else if (IsInGroup(kind, file, Count)) {
        number = ReadFile(desc);
        index = static_cast<s32>(kind) - static_cast<s32>(file);
    } else {
        std::copy_n(AsFloats(desc).values, componentCount, pOut);
        return;
    }
    for (s32 i = 0; i < componentCount; ++i) pOut[i] = (masks[index] >> i & 1) != 0 ? number : 0.0f;
}

nn::util::Float2 ReadFloat2(const AttributeChannelDesc& desc) {
    f32 v[2];
    ReadVector(v, desc, ChannelKind::Float2Whole, ChannelKind::Float2Table, ChannelKind::Float2File, Float2Masks, 2);
    return {v[0], v[1]};
}

nn::util::Float3 ReadFloat3(const AttributeChannelDesc& desc) {
    f32 v[3];
    ReadVector(v, desc, ChannelKind::Float3Whole, ChannelKind::Float3Table, ChannelKind::Float3File, Float3Masks, 3);
    return {v[0], v[1], v[2]};
}

nn::util::Float4 ReadFloat4(const AttributeChannelDesc& desc) {
    const ChannelKind kind = desc.GetChannelKind();
    f32 number = 0.0f;
    u8 mask = 0;
    if (IsInGroup(kind, ChannelKind::Float4WholeX, 5)) {
        number = ReadWhole(desc);
        mask = Float4WholeMasks[static_cast<s32>(kind) - static_cast<s32>(ChannelKind::Float4WholeX)];
    } else if (IsInGroup(kind, ChannelKind::Float4FileW, 5)) {
        number = ReadFile(desc);
        mask = Float4FileMasks[static_cast<s32>(kind) - static_cast<s32>(ChannelKind::Float4FileW)];
    } else {
        const f32* p = AsFloats(desc).values;
        return {p[0], p[1], p[2], p[3]};
    }
    f32 v[4];
    for (s32 i = 0; i < 4; ++i) v[i] = (mask >> i & 1) != 0 ? number : 0.0f;
    return {v[0], v[1], v[2], v[3]};
}

// The space after the keys that a curve's inputs take
template <typename FileKey>
u64 CalcInputSize(const CurveDesc<FileKey>& desc) {
    const bool isLooped = desc.isLooped == 1;
    switch (CurveInputType(desc.GetArgument())) {
    case CurveInputType::EmitterTime:
        return isLooped ? sizeof(LoopedCurveInput) : sizeof(CurveInput);
    case CurveInputType::ParticleAge:
        return isLooped ? sizeof(LoopedParticleAgeInput) : sizeof(ParticleAgeInput);
    case CurveInputType::ParticleLife:
        return isLooped ? sizeof(LoopedParticleLifeInput) : sizeof(ParticleLifeInput);
    default:
        return sizeof(CurveInput);
    }
}

bool IsCurveInput(CurveInputType type) {
    return type == CurveInputType::EmitterTime || type == CurveInputType::ParticleAge || type == CurveInputType::ParticleLife;
}

bool IsCurveKeyCount(s32 count) { return count >= MinCurveKeyCount && count <= MaxCurveKeyCount; }

// A curve's state: its function, its keys, its inputs
template <typename Key>
constexpr u64 StateAlignment = sizeof(Key) == sizeof(Float3Key) ? 0x10 : 8;

template <typename Key, typename FileKey>
u64 CalcCurveSize(const AttributeChannelDesc& channel) {
    const auto& desc = static_cast<const CurveDesc<FileKey>&>(channel);
    const u64 inputSize = CalcInputSize(desc);
    u64 keyCount = MinCurveKeyCount;
    if (IsCurveKeyCount(desc.keyCount) && IsCurveInput(CurveInputType(desc.GetArgument()))) {
        keyCount = static_cast<u64>(desc.keyCount);
    }
    const u64 size = StateAlignment<Key> + keyCount * sizeof(Key) + inputSize;
    return nn::util::AlignUp(size, StateAlignment<Key>);
}

// The same for a list to pick from
constexpr u64 PickStateAlignment = 0x10;
constexpr u64 PickValueSize = 0x10;

u64 CalcPickSize(s32 valueCount) {
    const u64 size = PickStateAlignment + static_cast<u64>(valueCount) * PickValueSize + sizeof(ParticleAttributeRef);
    return nn::util::AlignUp(size, PickStateAlignment);
}

// What a channel's state takes
// (f_812ef2a0)
AlignedSize CalcStateSize(const AttributeChannelDesc& desc) {
    const ChannelKind kind = desc.GetChannelKind();
    if (kind <= ChannelKind::FloatTable) return {sizeof(f32), alignof(f32)};
    if (kind < ChannelKind::Float3) return {sizeof(nn::util::Float2), alignof(f32)};
    if (kind < ChannelKind::Float4) return {sizeof(nn::util::Float3), alignof(f32)};
    if (kind < ChannelKind::Matrix) return {sizeof(nn::util::Float4), alignof(f32)};
    if (IsFunctionKind(kind)) return {sizeof(AnyCurveFunction), alignof(AnyCurveFunction)};
    switch (kind) {
    case ChannelKind::Matrix:
        return {MatrixSize, alignof(f32)};
    case ChannelKind::IntFile:
    case ChannelKind::IntWhole:
        return {sizeof(s32), alignof(s32)};
    case ChannelKind::Bool:
        return {sizeof(u8), alignof(u8)};
    case ChannelKind::Empty:
        return {sizeof(ParticleAttributeRef), alignof(ParticleAttributeRef)};
    case ChannelKind::FloatCurve:
        return {CalcCurveSize<FloatKey, FloatFileKey>(desc), StateAlignment<FloatKey>};
    case ChannelKind::Float2Curve:
        return {CalcCurveSize<Float2Key, Float2FileKey>(desc), StateAlignment<Float2Key>};
    case ChannelKind::Float3Pick: {
        const s32 count = static_cast<const PickDesc&>(desc).valueCount;
        return {CalcPickSize(IsCurveKeyCount(count) ? count : MinCurveKeyCount), PickStateAlignment};
    }
    case ChannelKind::Float3Curve:
        return {CalcCurveSize<Float3Key, Float3FileKey>(desc), StateAlignment<Float3Key>};
    case ChannelKind::IntCurve:
        return {CalcCurveSize<IntKey, IntFileKey>(desc), StateAlignment<IntKey>};
    default:
        return {};
    }
}

// Whether a channel has a value for the whole emitter that changes from frame to frame
// (f_812c65d0) The lists, and the curves read with a particle's age or life, change per particle
bool IsAnimated(const AttributeChannelDesc& desc) {
    if (desc.IsConstant()) return false;
    switch (static_cast<u32>(desc.GetChannelKind())) {
    case 0x44: case 0x4a: case 0x50: case 0x56: case 0x5c: case 0x6b: case 0x7b:
        return false;
    case 0x45: case 0x4b: case 0x51: case 0x57: case 0x5d: case 0x6c: case 0x7c: {
        const CurveInputType input = CurveInputType(desc.GetArgument());
        return input != CurveInputType::ParticleAge && input != CurveInputType::ParticleLife;
    }
    default:
        return true;
    }
}

// What states are made with
struct StateInfo {
    LinearAllocator& allocator;
    ValueSource& values;
    CurveFunctionSource& functions;
};

void SetConstant(ChannelAnimation& animation, const void* pState, ValueType type) {
    animation.pState = pState;
    animation.kind = static_cast<s32>(type);
}

// A constant's state: the number itself
template <typename T>
void MakeConstant(ChannelAnimation& animation, LinearAllocator& allocator, const T& value, ValueType type) {
    auto* pState = static_cast<T*>(allocator.Allocate(sizeof(T), alignof(T)));
    if (pState != nullptr) *pState = value;
    SetConstant(animation, pState, type);
}

void CopyKey(FloatKey& out, const FloatFileKey& key) {
    out.value = key.value;
    out.time = key.time;
}
void CopyKey(Float2Key& out, const Float2FileKey& key) {
    out.value = key.value;
    out.time = key.time;
}
void CopyKey(Float3Key& out, const Float3FileKey& key) {
    out.value = key.value;
    out.reserved0c = 0.0f;
    out.time = key.time;
}
void CopyKey(IntKey& out, const IntFileKey& key) {
    out.value = key.value;
    out.time = key.time;
}

// What the curve's function is checked against (CheckCurveFunction): the keys' value type, and how its inputs call it
template <typename Key>
constexpr ValueType CurveValueType = ValueType::Float;
template <>
constexpr ValueType CurveValueType<Float2Key> = ValueType::Float2;
template <>
constexpr ValueType CurveValueType<Float3Key> = ValueType::Float3;
template <>
constexpr ValueType CurveValueType<IntKey> = ValueType::Int;

CurveFunctionUse GetCurveUse(CurveInputKind input) {
    switch (input) {
    case CurveInputKind::EmitterTime:
    case CurveInputKind::ParticleAge:
        return CurveFunctionUse::Time;
    case CurveInputKind::EmitterTimeLooped:
    case CurveInputKind::ParticleAgeLooped:
        return CurveFunctionUse::Looped;
    case CurveInputKind::ParticleLife:
        return CurveFunctionUse::Life;
    default:
        return CurveFunctionUse::LifeLooped;
    }
}

constexpr s32 CalcCurveKind(s32 firstKind, CurveInputKind input, s32 keyCount) {
    return firstKind + static_cast<s32>(input) * CurveKindCount + keyCount - MinCurveKeyCount;
}

void FindTime(const f32** ppOut, ValueSource& values) { values.FindFloat(ppOut, "BasicChannels/Time"); }
void FindBirthTime(ParticleAttributeRef* pOut, ValueSource& values) {
    values.FindParticleFloat(pOut, "BasicChannels/ParticleBirthTime");
}
void FindLifespan(ParticleAttributeRef* pOut, ValueSource& values) {
    values.FindParticleInt(pOut, "ParticleLifetime/ParticleLifespan");
}
void FindParticleRandom(ParticleAttributeRef* pOut, ValueSource& values) {
    values.FindParticleFloat(pOut, "Randomness/ParticleRandomValueX");
}

CurveInputKind FindInputs(CurveInput& input, ValueSource& values, f32) {
    FindTime(&input.pTime, values);
    return CurveInputKind::EmitterTime;
}
CurveInputKind FindInputs(LoopedCurveInput& input, ValueSource& values, f32 period) {
    input.period = period;
    FindTime(&input.pTime, values);
    values.FindFloat(&input.pRandom, "Randomness/EmitterRandomValueX");
    return CurveInputKind::EmitterTimeLooped;
}
CurveInputKind FindInputs(ParticleAgeInput& input, ValueSource& values, f32 period) {
    input.period = period;
    FindTime(&input.pTime, values);
    FindBirthTime(&input.birthTime, values);
    return CurveInputKind::ParticleAge;
}
CurveInputKind FindInputs(LoopedParticleAgeInput& input, ValueSource& values, f32 period) {
    input.period = period;
    input.isLooped = 1;
    FindTime(&input.pTime, values);
    FindBirthTime(&input.birthTime, values);
    FindParticleRandom(&input.random, values);
    return CurveInputKind::ParticleAgeLooped;
}
CurveInputKind FindInputs(ParticleLifeInput& input, ValueSource& values, f32) {
    input.period = 0.0f;
    input.isLooped = 0;
    FindTime(&input.pTime, values);
    FindBirthTime(&input.birthTime, values);
    FindLifespan(&input.lifespan, values);
    return CurveInputKind::ParticleLife;
}
CurveInputKind FindInputs(LoopedParticleLifeInput& input, ValueSource& values, f32 period) {
    input.period = period;
    FindTime(&input.pTime, values);
    FindBirthTime(&input.birthTime, values);
    FindLifespan(&input.lifespan, values);
    FindParticleRandom(&input.random, values);
    return CurveInputKind::ParticleLifeLooped;
}

// (the reserved bytes stay as they are)
void ResetRef(ParticleAttributeRef& ref) {
    ref.pBuffer = nullptr;
    ref.offset = 0;
    ref.unk10 = 0;
    ref.source = {};
}

// What every input starts from: nothing found
void ResetInput(CurveInput& input) { input.pTime = nullptr; }
void ResetInput(LoopedCurveInput& input) {
    input.pTime = nullptr;
    input.pRandom = nullptr;
}
void ResetInput(ParticleAgeInput& input) {
    input.pTime = nullptr;
    ResetRef(input.birthTime);
}
void ResetInput(LoopedParticleAgeInput& input) {
    input.pTime = nullptr;
    ResetRef(input.birthTime);
    ResetRef(input.random);
}
void ResetInput(ParticleLifeInput& input) {
    input.pTime = nullptr;
    ResetRef(input.birthTime);
    ResetRef(input.lifespan);
}
void ResetInput(LoopedParticleLifeInput& input) {
    input.pTime = nullptr;
    ResetRef(input.birthTime);
    ResetRef(input.lifespan);
    ResetRef(input.random);
}

template <typename Key, typename FileKey, typename Input>
void MakeCurve(ChannelAnimation& animation, const CurveDesc<FileKey>& desc, const StateInfo& info, s32 firstKind) {
    auto* pState = static_cast<u8*>(info.allocator.Allocate(CalcCurveSize<Key, FileKey>(desc), StateAlignment<Key>));
    Key* pKeys = reinterpret_cast<Key*>(pState + StateAlignment<Key>);
    auto& input = *reinterpret_cast<Input*>(pKeys + desc.keyCount);
    for (s32 i = 0; i < desc.keyCount; ++i) CopyKey(pKeys[i], desc.pKeys[i]);
    ResetInput(input);
    *reinterpret_cast<AnyCurveFunction*>(pState) = info.functions.Find(desc.functionId, desc.GetChannelKind());
    const CurveInputKind kind = FindInputs(input, info.values, desc.period);
    CheckCurveFunction(desc.functionId, CurveValueType<Key>, GetCurveUse(kind));
    animation.pState = pState;
    animation.kind = CalcCurveKind(firstKind, kind, desc.keyCount);
}

template <typename Key, typename FileKey>
void MakeCurve(ChannelAnimation& animation, const AttributeChannelDesc& channel, const StateInfo& info, s32 firstKind) {
    const auto& desc = static_cast<const CurveDesc<FileKey>&>(channel);
    if (!IsCurveKeyCount(desc.keyCount)) return;
    const bool isLooped = desc.isLooped == 1;
    switch (CurveInputType(desc.GetArgument())) {
    case CurveInputType::EmitterTime:
        if (isLooped) return MakeCurve<Key, FileKey, LoopedCurveInput>(animation, desc, info, firstKind);
        return MakeCurve<Key, FileKey, CurveInput>(animation, desc, info, firstKind);
    case CurveInputType::ParticleAge:
        if (isLooped) return MakeCurve<Key, FileKey, LoopedParticleAgeInput>(animation, desc, info, firstKind);
        return MakeCurve<Key, FileKey, ParticleAgeInput>(animation, desc, info, firstKind);
    case CurveInputType::ParticleLife:
        if (isLooped) return MakeCurve<Key, FileKey, LoopedParticleLifeInput>(animation, desc, info, firstKind);
        return MakeCurve<Key, FileKey, ParticleLifeInput>(animation, desc, info, firstKind);
    default:
        return;
    }
}

// The picks of floats, float2s, float4s, matrices, ints and bools, and the curves of float4s, matrices and bools
bool IsUnbuiltPickOrCurve(ChannelKind kind) {
    switch (static_cast<u32>(kind)) {
    case 0x44: case 0x4a: case 0x56: case 0x5c: case 0x6b: case 0x7b:
    case 0x57: case 0x5d: case 0x7c:
        return true;
    default:
        return false;
    }
}

void MakePick(ChannelAnimation& animation, const AttributeChannelDesc& channel, const StateInfo& info) {
    const auto& desc = static_cast<const PickDesc&>(channel);
    if (!IsCurveKeyCount(desc.valueCount)) return;
    if (CurveInputType(desc.GetArgument()) != CurveInputType::ParticleRandom) return;
    auto* pState = static_cast<u8*>(info.allocator.Allocate(CalcPickSize(desc.valueCount), PickStateAlignment));
    auto* pValues = reinterpret_cast<nn::util::Float4*>(pState + PickStateAlignment);
    auto& random = *reinterpret_cast<ParticleAttributeRef*>(pValues + desc.valueCount);
    for (s32 i = 0; i < desc.valueCount; ++i) {
        const nn::util::Float3& value = desc.pValues[i];
        pValues[i] = {value.x, value.y, value.z, 0.0f};
    }
    ResetRef(random);
    *reinterpret_cast<AnyCurveFunction*>(pState) = info.functions.Find(desc.functionId, desc.GetChannelKind());
    CheckCurveFunction(desc.functionId, ValueType::Float3, CurveFunctionUse::Pick);
    FindParticleRandom(&random, info.values);
    animation.pState = pState;
    animation.kind = AnimationKind_Float3Pick + desc.valueCount - MinCurveKeyCount;
}

void MakeAnimation(ChannelAnimation& animation, const AttributeChannelDesc& desc, const StateInfo& info) {
    const ChannelKind kind = desc.GetChannelKind();
    if (kind <= ChannelKind::FloatTable) {
        return MakeConstant(animation, info.allocator, ReadFloat(desc), ValueType::Float);
    }
    if (kind < ChannelKind::Float3) {
        return MakeConstant(animation, info.allocator, ReadFloat2(desc), ValueType::Float2);
    }
    if (kind < ChannelKind::Float4) {
        return MakeConstant(animation, info.allocator, ReadFloat3(desc), ValueType::Float3);
    }
    if (kind < ChannelKind::Matrix) {
        return MakeConstant(animation, info.allocator, ReadFloat4(desc), ValueType::Float4);
    }
    for (const auto& entry : FunctionKinds) {
        if (entry.kind != kind) continue;
        auto* pState = static_cast<AnyCurveFunction*>(info.allocator.Allocate(sizeof(AnyCurveFunction), alignof(AnyCurveFunction)));
        const u64 id = static_cast<const CurveDesc<FloatFileKey>&>(desc).functionId;
        *pState = info.functions.Find(id, kind);
        CheckCurveFunction(id, entry.type, CurveFunctionUse::Function);
        animation.pState = pState;
        animation.kind = entry.animationKind;
        return;
    }
    switch (kind) {
    case ChannelKind::Matrix: {
        auto* pState = static_cast<f32*>(info.allocator.Allocate(MatrixSize, alignof(f32)));
        std::copy_n(AsFloats(desc).values, MatrixSize / sizeof(f32), pState);
        animation.pState = pState;
        animation.kind = static_cast<s32>(ValueType::Matrix);
        return;
    }
    case ChannelKind::IntFile:
    case ChannelKind::IntWhole:
        return MakeConstant(animation, info.allocator, ReadInt(desc), ValueType::Int);
    case ChannelKind::Bool:
        return MakeConstant(animation, info.allocator, static_cast<u8>(desc.GetArgument() != 0), ValueType::Bool);
    case ChannelKind::Empty:
        animation.pState = info.allocator.Allocate(sizeof(ParticleAttributeRef), alignof(ParticleAttributeRef));
        std::memset(const_cast<void*>(animation.pState), 0, sizeof(ParticleAttributeRef));
        animation.kind = AnimationKind_Empty;
        return;
    case ChannelKind::FloatCurve:
        return MakeCurve<FloatKey, FloatFileKey>(animation, desc, info, AnimationKind_Float);
    case ChannelKind::Float2Curve:
        return MakeCurve<Float2Key, Float2FileKey>(animation, desc, info, AnimationKind_Float2);
    case ChannelKind::Float3Pick:
        return MakePick(animation, desc, info);
    case ChannelKind::Float3Curve:
        return MakeCurve<Float3Key, Float3FileKey>(animation, desc, info, AnimationKind_Float3);
    case ChannelKind::IntCurve:
        return MakeCurve<IntKey, IntFileKey>(animation, desc, info, AnimationKind_Int);
    default:
        // The other picks and curves: no effect file of the game has one (a census of romfs/Effect), so their file
        // layouts are not known here
        if (IsUnbuiltPickOrCurve(kind)) {
            char text[64];
            std::snprintf(text, sizeof(text), "vfx: channel kind %#x is not built", static_cast<u32>(kind));
            engine::Fatal(text);   // DEVIATION(vfx-unbuilt-channel-kinds)
        }
        return;
    }
}

// The size of a constant, by its type
constexpr u64 ConstantSizes[] = {
    sizeof(f32), sizeof(nn::util::Float2), sizeof(nn::util::Float3), sizeof(nn::util::Float4), 0x40, sizeof(s32),
    sizeof(u8),
};

// The type of a channel's value by the type in the file. < 0: none
s32 ToValueType(AttributeType attributeType) {
    switch (attributeType) {
    case AttributeType::Float:
        return static_cast<s32>(ValueType::Float);
    case AttributeType::Float2:
        return static_cast<s32>(ValueType::Float2);
    case AttributeType::Float3:
        return static_cast<s32>(ValueType::Float3);
    case AttributeType::Float4:
        return static_cast<s32>(ValueType::Float4);
    case AttributeType::Matrix:
        return static_cast<s32>(ValueType::Matrix);
    case AttributeType::Int:
        return static_cast<s32>(ValueType::Int);
    case AttributeType::Bool:
        return static_cast<s32>(ValueType::Bool);
    default:
        return -1;
    }
}

}  // namespace

// The bytes a value takes in the record (the types 4 to 7 of the file are larger or smaller)
u32 CalcRecordSize(AttributeType type) {
    constexpr u32 Sizes[] = {4, 8, 12, 16, 48, 64, 4, 1};
    const auto index = static_cast<u32>(type);
    return index < std::size(Sizes) ? Sizes[index] : 4;
}

u64 CalcNameHash(std::string_view name) { return nn::util::CalculateFarmHashXo64(name.data(), name.size()); }

namespace {

// The channels' states and the list of the animated ones (f_812ef780, f_812ef120)
void AddStateSizes(MemorySizeCounter& counter, const AttributeLayout& layout, const IndexSpan& indices) {
    u64 animatedCount = 0;
    for (s32 i = 0; i < indices.count; ++i) {
        const AttributeChannelDesc& desc = *layout[indices.pIndices[i]];
        const AlignedSize size = CalcStateSize(desc);
        counter.Add(size.size, size.alignment);
        animatedCount += IsAnimated(desc) ? 1 : 0;
    }
    counter.Add(animatedCount * sizeof(ChannelValue*), alignof(ChannelValue*));
}

}  // namespace

AlignedSize CalcRecordMemorySize(const AttributeLayout& layout, const IndexSpan& indices) {
    MemorySizeCounter counter;
    AddStateSizes(counter, layout, indices);
    return counter.Get();
}

AlignedSize CalcAttributeMemorySize(const AttributeLayout& layout, const IndexSpan& indices, s64 recordSize, s32 count) {
    MemorySizeCounter counter;
    if (layout.count != 0) {
        counter.Add(static_cast<u64>(static_cast<s64>(layout.count)) * sizeof(AttributeChannel), alignof(AttributeChannel));
    }
    counter.Add(static_cast<u64>(recordSize * count), 0x10);
    AddStateSizes(counter, layout, indices);
    return counter.Get();
}

bool InitIndexSpan(IndexSpan* pSpan, Heap& allocator, const AttributeLayout& layout) {
    const s32 count = layout.count;
    if (count == 0) return true;
    auto* pIndices = static_cast<u16*>(allocator.Allocate(static_cast<u64>(count) * sizeof(u16), alignof(u16)));
    if (pIndices == nullptr) return false;
    // The engine leaves the indices that no id fills as they were
    std::fill_n(pIndices, count, u16{0});
    pSpan->pIndices = pIndices;
    pSpan->count = count;
    pSpan->capacity = count;
    pSpan->isFreeNeeded = allocator.IsFreeNeeded() ? 1 : 0;
    pSpan->isSetUp = 1;

    // The ids, as the channel table has them (InitChannels)
    const u64 tableSize = static_cast<u64>(count) * sizeof(AttributeChannel);
    auto* pTable = static_cast<AttributeChannel*>(allocator.Allocate(tableSize, alignof(AttributeChannel)));
    if (pTable == nullptr) return false;
    std::memset(static_cast<void*>(pTable), 0, tableSize);
    s32 used = 0;
    for (s32 i = 0; i < count; ++i) {
        const AttributeChannelDesc* pDesc = layout[i];
        if (pDesc->id == 0) continue;
        AttributeChannel* pEnd = pTable + used;
        if (std::any_of(pTable, pEnd, [&](const AttributeChannel& channel) { return channel.id == pDesc->id; })) continue;
        ++used;
        pEnd->id = pDesc->id;
        pEnd->pDesc = pDesc;
    }
    if (used != 0) {
        std::sort(pTable, pTable + nn::util::Min(used, count),
                  [](const AttributeChannel& a, const AttributeChannel& b) { return a.id > b.id; });
        s32 written = 0;
        for (s32 i = 0; i < used; ++i) {
            for (s32 j = 0; j < count; ++j) {
                if (layout[j]->id == pTable[i].pDesc->id) {
                    pIndices[written++] = static_cast<u16>(j);
                    break;
                }
            }
        }
    }
    allocator.Free(pTable);
    return true;
}

void FreeIndexSpan(IndexSpan* pSpan, Heap& allocator) {
    if (pSpan->isSetUp != 1) return;
    u16* pIndices = pSpan->pIndices;
    pSpan->pIndices = nullptr;
    pSpan->count = 0;
    pSpan->capacity = 0;
    if (pIndices != nullptr) allocator.Free(pIndices);
    pSpan->isSetUp = 0;
    pSpan->isFreeNeeded = 0;
}

void ParticleAttributeBuffer::Reset() {
    if (isAnimatedValueListReady == 1) {
        isAnimatedValueListReady = 0;
        ppAnimatedValues = nullptr;
        animatedValueCount = 0;
        animatedValueCapacity = 0;
    }
    if (isChannelTableReady == 1) {
        isChannelTableReady = 0;
        pChannels = nullptr;
        channelCapacity = 0;
        allocatedChannelCount = 0;
        isChannelTableChanging = 0;
        channelCount = 0;
    }
    pStateMemory = nullptr;
    stateMemorySize = 0;
    if (channelMemorySize != 0) {
        pChannelMemory = nullptr;
        channelMemorySize = 0;
    }
    if (size != 0) {
        pData = nullptr;
        size = 0;
    }
    isValid = 0;
}

void ParticleAttributeBuffer::Finalize(Heap& allocator) {
    if (isAnimatedValueListReady == 1) {
        isAnimatedValueListReady = 0;
        ppAnimatedValues = nullptr;
        animatedValueCount = 0;
        animatedValueCapacity = 0;
    }
    if (isChannelTableReady == 1) {
        isChannelTableReady = 0;
        pChannels = nullptr;
        channelCapacity = 0;
        allocatedChannelCount = 0;
        isChannelTableChanging = 0;
        channelCount = 0;
    }
    if (stateMemorySize != 0) {
        allocator.Free(pStateMemory);
        pStateMemory = nullptr;
        stateMemorySize = 0;
    }
    if (channelMemorySize != 0) {
        allocator.Free(pChannelMemory);
        pChannelMemory = nullptr;
        channelMemorySize = 0;
    }
    if (size != 0) {
        pData = nullptr;
        size = 0;
    }
    isValid = 0;
}

s32 GetMaxInt(const AttributeChannelDesc& desc) {
    if (desc.GetChannelKind() == ChannelKind::IntCurve) return static_cast<const CurveDesc<IntFileKey>&>(desc).maximum;
    return ReadInt(desc);
}

bool ParticleAttributeBuffer::InitChannels(Allocator& allocator, const AttributeLayout& layout, std::string_view) {
    const s32 count = layout.count;
    if (count != 0) {
        const u64 size = static_cast<u64>(static_cast<s64>(count)) * sizeof(AttributeChannel);
        auto* pMemory = static_cast<AttributeChannel*>(allocator.Allocate(size, alignof(AttributeChannel)));
        if (pMemory == nullptr) return false;
        if (channelMemorySize != 0) {
            pChannelMemory = nullptr;
            channelMemorySize = 0;
        }
        pChannelMemory = pMemory;
        channelMemorySize = size;
        pChannels = pMemory;
        channelCapacity = count;
        allocatedChannelCount = count;
        std::memset(static_cast<void*>(pMemory), 0, size);
        isChannelTableReady = 1;
        isChannelTableFreeNeeded = 0;
        isChannelTableChanging = 1;
        for (s32 i = 0; i < count; ++i) {
            const AttributeChannelDesc* pDesc = layout[i];
            if (pDesc->id == 0) continue;
            AttributeChannel* pEnd = pChannels + channelCount;
            if (std::any_of(pChannels, pEnd, [&](const AttributeChannel& channel) { return channel.id == pDesc->id; })) {
                continue;
            }
            ++channelCount;
            pEnd->id = pDesc->id;
            pEnd->value.pValue = nullptr;
            pEnd->value.type = 0;
            pEnd->value.animation.pState = nullptr;
            pEnd->value.animation.kind = 0;
            pEnd->value.animation.reserved0c = 0;
            pEnd->pDesc = pDesc;
        }
        std::sort(pChannels, pChannels + nn::util::Min(channelCount, channelCapacity),
                  [](const AttributeChannel& a, const AttributeChannel& b) { return a.id > b.id; });
        isChannelTableChanging = 0;
    }
    isValid = 1;
    return true;
}

// Where each channel's value is in the first record
void ParticleAttributeBuffer::LocateValues() {
    for (s32 i = 0; i < channelCount; ++i) {
        AttributeChannel& channel = pChannels[i];
        const s32 type = ToValueType(channel.pDesc->GetType());
        if (type < 0) continue;
        channel.value.pValue = pData + channel.pDesc->GetOffset();
        channel.value.type = type;
    }
}

void ParticleAttributeBuffer::InitAnimations(LinearAllocator& allocator, const AttributeBufferInitInfo& info) {
    const StateInfo state{allocator, *info.pOwner, *info.pCurveFunctions};
    for (s32 i = 0; i < channelCount; ++i) {
        MakeAnimation(pChannels[i].value.animation, *pChannels[i].pDesc, state);
    }
}

void ParticleAttributeBuffer::CopyConstants() {
    for (s32 i = 0; i < channelCount; ++i) {
        const ChannelValue& value = pChannels[i].value;
        const s32 kind = value.animation.kind;
        if (kind < 0 || kind >= static_cast<s32>(std::size(ConstantSizes)) || value.animation.pState == nullptr) continue;
        // The engine visits a variant of the value's type: another type aborts
        if (value.type != kind) {
            engine::Fatal("vfx: ParticleAttributeBuffer::CopyConstants: a constant channel of another type than its value's");
            std::abort();
        }
        nn::util::CopyMemory(value.pValue, value.animation.pState, ConstantSizes[kind]);
    }
}

// The list of the values that change every frame
bool ParticleAttributeBuffer::InitAnimatedValues(LinearAllocator& allocator) {
    s32 count = 0;
    for (s32 i = 0; i < channelCount; ++i) count += IsAnimated(*pChannels[i].pDesc) ? 1 : 0;
    if (count == 0) return true;
    auto** ppValues = static_cast<const ChannelValue**>(
        allocator.Allocate(static_cast<u64>(count) * sizeof(ChannelValue*), alignof(ChannelValue*)));
    if (ppValues == nullptr) return false;
    ppAnimatedValues = ppValues;
    animatedValueCount = count;
    animatedValueCapacity = count;
    isAnimatedValueListReady = 1;
    isAnimatedValueListFreeNeeded = 0;
    for (s32 i = 0; i < channelCount; ++i) {
        if (IsAnimated(*pChannels[i].pDesc)) *ppValues++ = &pChannels[i].value;
    }
    return true;
}

// The bytes of the record that the animations change
void ParticleAttributeBuffer::InitAnimatedBytes() {
    dirtyByteBegin = 0xffffffffu;
    dirtyByteEnd = 0;
    if (isAnimatedValueListReady != 1) return;
    for (s32 i = 0; i < animatedValueCount; ++i) {
        const AttributeChannelDesc& desc = *GetChannel(*ppAnimatedValues[i]).pDesc;
        const u32 begin = desc.GetOffset();
        dirtyByteBegin = nn::util::Min(dirtyByteBegin, begin);
        dirtyByteEnd = nn::util::Max(dirtyByteEnd, begin + CalcRecordSize(desc.GetType()));
    }
}

bool ParticleAttributeBuffer::InitRecords(Allocator& allocator, u8* pBuffer, u64 bufferSize,
                                          const AttributeLayout& layout, s64 recordStride,
                                          const AttributeBufferInitInfo& info, s32 count, std::string_view) {
    stride = static_cast<u64>(recordStride);
    recordCount = count;
    if (layout.count != 0) {
        std::memset(pBuffer, NewRecordFill, bufferSize);
        pData = pBuffer;
        size = bufferSize;
    }

    MemorySizeCounter counter;
    u64 animatedCount = 0;
    for (s32 i = 0; i < channelCount; ++i) {
        const AttributeChannelDesc& desc = *pChannels[i].pDesc;
        const AlignedSize stateSize = CalcStateSize(desc);
        counter.Add(stateSize.size, stateSize.alignment);
        animatedCount += IsAnimated(desc) ? 1 : 0;
    }
    counter.Add(animatedCount * sizeof(ChannelValue*), alignof(ChannelValue*));
    const AlignedSize total = counter.Get();
    if (total.size != 0) {
        void* pMemory = allocator.Allocate(total.size, total.alignment);
        if (pMemory == nullptr) return false;
        pStateMemory = static_cast<u8*>(pMemory);
        stateMemorySize = total.size;
    }

    LinearAllocator states;
    if (stateMemorySize != 0) states.Init(pStateMemory, stateMemorySize);
    LocateValues();
    InitAnimations(states, info);
    CopyConstants();
    if (!InitAnimatedValues(states)) return false;
    if (recordCount > 1) {
        dirtyBegin = recordCount - 1;
        dirtyEnd = 0;
    } else {
        InitAnimatedBytes();
    }
    return true;
}

// ---- A channel's smallest and largest values ------------------------------------------------------------------------

void ReadFloatRange(f32* pOut, const AttributeChannelDesc& desc) {   // f_812c5d80
    const ChannelKind kind = desc.GetChannelKind();
    if (kind <= ChannelKind::FloatTable) {
        pOut[0] = pOut[1] = ReadFloat(desc);
    } else if (kind == ChannelKind::FloatCurve + -1 || kind == ChannelKind::FloatCurve) {
        const auto& curve = static_cast<const CurveDesc<FloatFileKey>&>(desc);
        pOut[0] = curve.minimum;
        pOut[1] = curve.maximum;
    }
}

void ReadFloat2Range(nn::util::Float2* pOut, const AttributeChannelDesc& desc) {   // f_812c5e40
    const ChannelKind kind = desc.GetChannelKind();
    if (IsInGroup(kind, ChannelKind::Float2, 10)) {
        pOut[0] = pOut[1] = ReadFloat2(desc);
    } else if (kind == ChannelKind::Float2Curve + -1 || kind == ChannelKind::Float2Curve) {
        const auto& curve = static_cast<const CurveDesc<Float2FileKey>&>(desc);
        pOut[0] = curve.minimum;
        pOut[1] = curve.maximum;
    }
}

void ReadFloat3Range(nn::util::Float3* pOut, const AttributeChannelDesc& desc) {   // f_812c5fb0
    const ChannelKind kind = desc.GetChannelKind();
    if (IsInGroup(kind, ChannelKind::Float3, 22)) {
        pOut[0] = pOut[1] = ReadFloat3(desc);
    } else if (kind == ChannelKind::Float3Pick || kind == ChannelKind::Float3Curve) {
        // the engine reads both as a curve's
        const auto& curve = static_cast<const CurveDesc<Float3FileKey>&>(desc);
        pOut[0] = curve.minimum;
        pOut[1] = curve.maximum;
    }
}

void ReadIntRange(s32* pOut, const AttributeChannelDesc& desc) {   // f_812c6510
    const ChannelKind kind = desc.GetChannelKind();
    if (kind == ChannelKind::IntFile || kind == ChannelKind::IntWhole) {
        pOut[0] = pOut[1] = ReadInt(desc);
    } else if (kind == ChannelKind::IntCurve + -1 || kind == ChannelKind::IntCurve) {
        const auto& curve = static_cast<const CurveDesc<IntFileKey>&>(desc);
        pOut[0] = curve.minimum;
        pOut[1] = curve.maximum;
    }
}

}  // namespace nn::vfx
