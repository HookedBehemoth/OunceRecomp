// The channels of an effect: their table, the memory they need, and the values they start with
// (ParticleAttributeBuffer::InitChannels f_812ef8c0, InitRecords f_812efb80). The engine has a function for each number of
// keys of a curve. Here one function does all of them. Only the channel kinds that the game's effect files use are here.
#include "nn/vfx/vfx_Channel.h"

#include <algorithm>
#include <cstring>
#include <iterator>

#include "nn/util/util_Hash.h"
#include "nn/util/util_Memory.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "vfx_EngineVirtuals.h"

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
    return (size + StateAlignment<Key> - 1) & ~(StateAlignment<Key> - 1);
}

// The same for a list to pick from
constexpr u64 PickStateAlignment = 0x10;
constexpr u64 PickValueSize = 0x10;

u64 CalcPickSize(s32 valueCount) {
    const u64 size = PickStateAlignment + static_cast<u64>(valueCount) * PickValueSize + sizeof(ParticleAttributeRef);
    return (size + PickStateAlignment - 1) & ~(PickStateAlignment - 1);
}

// What a channel's state takes
AlignedSize CalcStateSize(const AttributeChannelDesc& desc) {
    const ChannelKind kind = desc.GetChannelKind();
    if (kind <= ChannelKind::FloatTable) return {sizeof(f32), alignof(f32)};
    if (kind < ChannelKind::Float3) return {sizeof(nn::util::Float2), alignof(f32)};
    if (kind < ChannelKind::Float3File + static_cast<s32>(std::size(Float3Masks))) return {sizeof(nn::util::Float3), alignof(f32)};
    switch (kind) {
    case ChannelKind::Float4Whole:
        return {sizeof(nn::util::Float4), alignof(f32)};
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
bool IsAnimated(const AttributeChannelDesc& desc) {
    if (desc.IsConstant()) return false;
    switch (desc.GetChannelKind()) {
    case ChannelKind::Float3Pick:
        return false;
    case ChannelKind::FloatCurve:
    case ChannelKind::Float2Curve:
    case ChannelKind::Float3Curve:
    case ChannelKind::IntCurve: {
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

constexpr s32 CalcCurveKind(s32 firstKind, CurveInputKind input, s32 keyCount) {
    return firstKind + static_cast<s32>(input) * CurveKindCount + keyCount - MinCurveKeyCount;
}

void FindTime(const f32** ppOut, ValueSource& values) { virtuals::FindFloat(values, ppOut, "BasicChannels/Time"); }
void FindBirthTime(ParticleAttributeRef* pOut, ValueSource& values) {
    virtuals::FindParticleFloat(values, pOut, "BasicChannels/ParticleBirthTime");
}
void FindLifespan(ParticleAttributeRef* pOut, ValueSource& values) {
    virtuals::FindParticleInt(values, pOut, "ParticleLifetime/ParticleLifespan");
}
void FindParticleRandom(ParticleAttributeRef* pOut, ValueSource& values) {
    virtuals::FindParticleFloat(values, pOut, "Randomness/ParticleRandomValueX");
}

CurveInputKind FindInputs(CurveInput& input, ValueSource& values, f32) {
    FindTime(&input.pTime, values);
    return CurveInputKind::EmitterTime;
}
CurveInputKind FindInputs(LoopedCurveInput& input, ValueSource& values, f32 period) {
    input.period = period;
    FindTime(&input.pTime, values);
    virtuals::FindFloat(values, &input.pRandom, "Randomness/EmitterRandomValueX");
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
    *reinterpret_cast<AnyCurveFunction*>(pState) = virtuals::Find(info.functions, desc.functionId, desc.GetChannelKind());
    const CurveInputKind kind = FindInputs(input, info.values, desc.period);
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
    *reinterpret_cast<AnyCurveFunction*>(pState) = virtuals::Find(info.functions, desc.functionId, desc.GetChannelKind());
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
    if (kind < ChannelKind::Float3File + static_cast<s32>(std::size(Float3Masks))) {
        return MakeConstant(animation, info.allocator, ReadFloat3(desc), ValueType::Float3);
    }
    switch (kind) {
    case ChannelKind::Float4Whole: {
        const f32 number = ReadWhole(desc);
        return MakeConstant(animation, info.allocator, nn::util::Float4{number, number, number, number}, ValueType::Float4);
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
        return;
    }
}

// The size of a constant, by its type
constexpr u64 ConstantSizes[] = {
    sizeof(f32), sizeof(nn::util::Float2), sizeof(nn::util::Float3), sizeof(nn::util::Float4), 0x40, sizeof(s32),
    sizeof(u8),
};

// The type of a channel's value by the type in the file. < 0: none
s32 ToValueType(s32 attributeType) {
    switch (attributeType) {
    case AttributeType_Float:
        return static_cast<s32>(ValueType::Float);
    case AttributeType_Float2:
        return static_cast<s32>(ValueType::Float2);
    case AttributeType_Float3:
        return static_cast<s32>(ValueType::Float3);
    case AttributeType_Float4:
        return static_cast<s32>(ValueType::Float4);
    case AttributeType_Matrix:
        return static_cast<s32>(ValueType::Matrix);
    case AttributeType_Int:
        return static_cast<s32>(ValueType::Int);
    case AttributeType_Bool:
        return static_cast<s32>(ValueType::Bool);
    default:
        return -1;
    }
}

// The bytes a value takes in the record (the types 4 to 7 of the file are larger or smaller)
u32 CalcRecordSize(s32 attributeType) {
    constexpr u32 Sizes[] = {4, 8, 12, 16, 48, 64, 4, 1};
    return attributeType < static_cast<s32>(std::size(Sizes)) ? Sizes[attributeType] : 4;
}

}  // namespace

u64 CalcNameHash(std::string_view name) { return nn::util::CalculateFarmHashXo64(name.data(), name.size()); }

AlignedSize CalcRecordMemorySize(const AttributeLayout& layout, const IndexSpan& indices) {
    MemorySizeCounter counter;
    u64 animatedCount = 0;
    for (s32 i = 0; i < indices.count; ++i) {
        const AttributeChannelDesc& desc = *layout[indices.pIndices[i]];
        const AlignedSize size = CalcStateSize(desc);
        counter.Add(size.size, size.alignment);
        animatedCount += IsAnimated(desc) ? 1 : 0;
    }
    counter.Add(animatedCount * sizeof(ChannelValue*), alignof(ChannelValue*));
    return counter.Get();
}

s32 GetMaxInt(const AttributeChannelDesc& desc) {
    if (desc.GetChannelKind() == ChannelKind::IntCurve) return static_cast<const CurveDesc<IntFileKey>&>(desc).maximum;
    return ReadInt(desc);
}

bool ParticleAttributeBuffer::InitChannels(LinearAllocator& allocator, const AttributeLayout& layout, std::string_view) {
    const s32 count = layout.count;
    if (count != 0) {
        const u64 size = static_cast<u64>(static_cast<s64>(count)) * sizeof(AttributeChannel);
        auto* pMemory = static_cast<AttributeChannel*>(allocator.Allocate(size, alignof(AttributeChannel)));
        if (pMemory == nullptr) return false;
        pChannelMemory = pMemory;
        channelMemorySize = size;
        pChannels = pMemory;
        channelCapacity = count;
        allocatedChannelCount = count;
        std::memset(static_cast<void*>(pMemory), 0, size);
        isChannelTableReady = 1;
        unk69 = 0;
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
        std::sort(pChannels, pChannels + std::min(channelCount, channelCapacity),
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
    unk51 = 0;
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
        dirtyByteBegin = std::min(dirtyByteBegin, begin);
        dirtyByteEnd = std::max(dirtyByteEnd, begin + CalcRecordSize(desc.GetType()));
    }
}

bool ParticleAttributeBuffer::InitRecords(LinearAllocator& allocator, u8* pBuffer, u64 bufferSize,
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

}  // namespace nn::vfx
