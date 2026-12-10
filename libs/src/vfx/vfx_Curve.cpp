// The values that change with the emitter's time, every frame (ParticleAttributeBuffer::UpdateAnimations, f_812f5340),
// the curves over a particle's age or life (the channel refs' and IntChannel's Evaluate with a particle) and an animated
// integer (IntChannel::Evaluate, f_812c9aa0). The functions are the engine's whole table (f_81464fd0): one for each value
// type, style, input and number of keys (vfx_CurveIds.h), and three of no keys.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <type_traits>
#include <utility>

#include "engine/engine_System.h"
#include "nn/util/util_Math.h"
#include "nn/vfx/vfx_Channel.h"
#include "nn/vfx/vfx_Curve.h"
#include "nn/vfx/vfx_Emission.h"

namespace nn::vfx {
namespace {

// The float curves fuse their mix (f_814838b0); the vector and matrix ones round each product (f_814d30f0, f_814d3180,
// f_814d32a0)
f32 Mix(f32 a, f32 b, f32 ratio) { return nn::util::math::fma(a, 1.0f - ratio, ratio * b); }
nn::util::Float2 Mix(const nn::util::Float2& a, const nn::util::Float2& b, f32 ratio) {
    return {a.x * (1.0f - ratio) + b.x * ratio, a.y * (1.0f - ratio) + b.y * ratio};
}
nn::util::Float3 Mix(const nn::util::Float3& a, const nn::util::Float3& b, f32 ratio) {
    return {a.x * (1.0f - ratio) + b.x * ratio, a.y * (1.0f - ratio) + b.y * ratio, a.z * (1.0f - ratio) + b.z * ratio};
}
nn::util::Float4 Mix(const nn::util::Float4& a, const nn::util::Float4& b, f32 ratio) {
    return {a.x * (1.0f - ratio) + b.x * ratio, a.y * (1.0f - ratio) + b.y * ratio, a.z * (1.0f - ratio) + b.z * ratio,
            a.w * (1.0f - ratio) + b.w * ratio};
}
CurveMatrix Mix(const CurveMatrix& a, const CurveMatrix& b, f32 ratio) {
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

// The functions of one value type, style and input, by their number of keys
struct CurveGroup {
    ValueType type;
    CurveStyle style;
    CurveFunctionInput input;
    AnyCurveFunction (*pFunction)(s32 keyCount);
    u64 ids[CurveKindCount];
};

#define CURVE_GROUP(Type, Style, Input, ...)                                                                           \
    {ValueType::Type, CurveStyle::Style, CurveFunctionInput::Input,                                                    \
     &GroupFunction<Type##Key, CurveStyle::Style, CurveFunctionInput::Input>, {__VA_ARGS__}},
const CurveGroup CurveGroups[] = {
#include "vfx_CurveIds.h"
};
#undef CURVE_GROUP

// The three of no keys, for FloatFunction channels (f_81483880, f_81483890, f_814838a0). The engine calls them with the
// value (UpdateFunctionKind): the sine and the cosine are of a float it does not set
using FloatFunction = f32 (*)(const ChannelValue* pValue);
f32 FunctionOf42(const ChannelValue*) { return 42.0f; }
f32 SineOfUnset(const ChannelValue*) {
    engine::Fatal("vfx: a FloatFunction channel's sine, of a number the engine does not set");
    std::abort();
}
f32 CosineOfUnset(const ChannelValue*) {
    engine::Fatal("vfx: a FloatFunction channel's cosine, of a number the engine does not set");
    std::abort();
}

struct CurveFunctionEntry {
    u64 id = 0;
    AnyCurveFunction pFunction = nullptr;
    ValueType type{};
    CurveFunctionUse use{};
};

constexpr std::size_t CurveFunctionCount = 2792;

CurveFunctionUse GetUse(CurveStyle style, CurveFunctionInput input) {
    if (style == CurveStyle::Uniform) return CurveFunctionUse::Pick;
    switch (input) {
    case CurveFunctionInput::Time:
        return CurveFunctionUse::Time;
    case CurveFunctionInput::Loop:
    case CurveFunctionInput::RandomStart:
        return CurveFunctionUse::Looped;
    case CurveFunctionInput::Life:
        return CurveFunctionUse::Life;
    default:
        return CurveFunctionUse::LifeLooped;
    }
}

// The table, by id: the engine looks an id up in order (f_81464fd0)
const std::array<CurveFunctionEntry, CurveFunctionCount>& GetCurveFunctions() {
    static const std::array<CurveFunctionEntry, CurveFunctionCount> table = [] {
        std::array<CurveFunctionEntry, CurveFunctionCount> entries{};
        std::size_t count = 0;
        const auto add = [&](const CurveFunctionEntry& entry) {
            if (count == entries.size()) {
                engine::Fatal("vfx: the curve function table holds more entries than CurveFunctionCount");
                std::abort();
            }
            entries[count++] = entry;
        };
        add({0x8ea655ed48b48f27ull, reinterpret_cast<AnyCurveFunction>(&FunctionOf42), ValueType::Float,
             CurveFunctionUse::Function});
        add({0xe36236f2d9c28cb6ull, reinterpret_cast<AnyCurveFunction>(&SineOfUnset), ValueType::Float,
             CurveFunctionUse::Function});
        add({0x97869efb8f1523f7ull, reinterpret_cast<AnyCurveFunction>(&CosineOfUnset), ValueType::Float,
             CurveFunctionUse::Function});
        for (const CurveGroup& group : CurveGroups) {
            for (s32 i = 0; i < CurveKindCount; ++i) {
                if (group.ids[i] == 0) continue;
                add({group.ids[i], group.pFunction(i + MinCurveKeyCount), group.type, GetUse(group.style, group.input)});
            }
        }
        if (count != entries.size()) {
            engine::Fatal("vfx: the curve function table holds fewer entries than CurveFunctionCount");
            std::abort();
        }
        std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
        return entries;
    }();
    return table;
}

const CurveFunctionEntry& FindEntry(u64 id) {
    const auto& table = GetCurveFunctions();
    const auto it = std::lower_bound(table.begin(), table.end(), id, [](const auto& e, u64 v) { return e.id < v; });
    if (it == table.end() || it->id != id) {
        char text[96];
        std::snprintf(text, sizeof(text), "vfx: the curve function %016llx is not in the engine's table",
                      static_cast<unsigned long long>(id));
        engine::Fatal(text);
        std::abort();
    }
    return *it;
}

// A curve's state: the function, then its keys
template <typename Key, typename Function>
struct CurveState {
    Function pFunction = nullptr;
    alignas(sizeof(Key) == 0x20 ? 0x10 : 8) Key firstKey{};
};

template <typename Key>
decltype(Key::value) EvaluateState(const void* pState, s32 keyCount) {
    const auto& state = *static_cast<const CurveState<Key, CurveFunction<Key>>*>(pState);
    const auto& input = *reinterpret_cast<const CurveInput*>(&state.firstKey + keyCount);
    return state.pFunction(&state.firstKey, *input.pTime);
}

template <typename Key>
decltype(Key::value) EvaluateLoopedState(const void* pState, s32 keyCount) {
    const auto& state = *static_cast<const CurveState<Key, LoopedCurveFunction<Key>>*>(pState);
    const auto& input = *reinterpret_cast<const LoopedCurveInput*>(&state.firstKey + keyCount);
    return state.pFunction(&state.firstKey, *input.pTime, *input.pRandom, input.period);
}

// Whether the kind is one of a curve's, and the curve's value
template <typename Key>
bool EvaluateKind(decltype(Key::value)* pOut, const ChannelAnimation& animation, s32 firstKind, s32 firstLoopedKind) {
    const s32 plain = animation.kind - firstKind;
    const s32 looped = animation.kind - firstLoopedKind;
    if (plain >= 0 && plain < CurveKindCount) {
        *pOut = EvaluateState<Key>(animation.pState, plain + MinCurveKeyCount);
        return true;
    }
    if (looped >= 0 && looped < CurveKindCount) {
        *pOut = EvaluateLoopedState<Key>(animation.pState, looped + MinCurveKeyCount);
        return true;
    }
    return false;
}

// A curve over a particle's age or life: the kinds after the emitter's time ones (f_812dc3e0 and its siblings, through
// f_812c6660 / f_812c8760 / f_812c9aa0). The particle's values are read the way the engine reads them (its
// emitter's +0x130 and +0x158), in the engine's order. True: the kind is one of them.
template <typename Key>
bool EvaluateParticleKind(decltype(Key::value)* pOut, const ChannelAnimation& animation, s32 firstKind,
                          const ChannelParticle& particle) {
    const s32 offset = animation.kind - firstKind;
    constexpr s32 First = static_cast<s32>(CurveInputKind::ParticleAge) * CurveKindCount;
    constexpr s32 End = (static_cast<s32>(CurveInputKind::ParticleLifeLooped) + 1) * CurveKindCount;
    if (offset < First || offset >= End) return false;
    const auto input = static_cast<CurveInputKind>(offset / CurveKindCount);
    const s32 keyCount = offset % CurveKindCount + MinCurveKeyCount;
    const auto& state = *static_cast<const CurveState<Key, AnyCurveFunction>*>(animation.pState);
    const Key* pKeys = &state.firstKey;
    const void* pInput = pKeys + keyCount;
    const Emitter& emitter = *particle.pEmitter;
    const s32 index = particle.index;
    *pOut = {};
    switch (input) {
    case CurveInputKind::ParticleAge: {
        const auto& in = *static_cast<const ParticleAgeInput*>(pInput);
        const f32 birthTime = emitter.GetParticleFloat(in.birthTime, index);
        *pOut = reinterpret_cast<CurveFunction<Key>>(state.pFunction)(pKeys, *in.pTime - birthTime);
        return true;
    }
    case CurveInputKind::ParticleLife: {
        const auto& in = *static_cast<const ParticleLifeInput*>(pInput);
        const f32 birthTime = emitter.GetParticleFloat(in.birthTime, index);
        const s32 lifespan = emitter.GetParticleInt(in.lifespan, index);
        *pOut = reinterpret_cast<LifeCurveFunction<Key>>(state.pFunction)(pKeys, lifespan, *in.pTime, birthTime);
        return true;
    }
    case CurveInputKind::ParticleAgeLooped: {
        const auto& in = *static_cast<const LoopedParticleAgeInput*>(pInput);
        const f32 birthTime = emitter.GetParticleFloat(in.birthTime, index);
        const f32 random = emitter.GetParticleFloat(in.random, index);
        // (the period is an optional the engine reads: not looped aborts)
        if ((in.isLooped & 1) == 0) {
            engine::Fatal("vfx: a looped particle-age curve whose input has no period");
            std::abort();
        }
        *pOut = reinterpret_cast<LoopedCurveFunction<Key>>(state.pFunction)(pKeys, *in.pTime - birthTime, random,
                                                                            in.period);
        return true;
    }
    default: {
        const auto& in = *static_cast<const LoopedParticleLifeInput*>(pInput);
        const f32 birthTime = emitter.GetParticleFloat(in.birthTime, index);
        const s32 lifespan = emitter.GetParticleInt(in.lifespan, index);
        const f32 random = emitter.GetParticleFloat(in.random, index);
        *pOut = reinterpret_cast<LoopedLifeCurveFunction<Key>>(state.pFunction)(pKeys, lifespan, *in.pTime, birthTime,
                                                                                random, in.period);
        return true;
    }
    }
}

// A pick: its values (0x10 after the function), then the particle's random number's reference; the function gets the
// values and the particle's random number, read the way the engine reads it (its emitter's +0x130). The engine reads
// them only with a particle (f_812c8760's kinds 0x15b.. -> f_812d8800, f_812d8880 and their siblings). True: the
// kind is one of them
template <typename Key>
bool EvaluatePickKind(PickValue<Key>* pOut, const ChannelAnimation& animation, s32 firstKind,
                      const ChannelParticle& particle) {
    constexpr u64 ValuesOffset = 0x10;
    const s32 offset = animation.kind - firstKind;
    if (offset < 0 || offset >= CurveKindCount) return false;
    const s32 count = offset + MinCurveKeyCount;
    const auto* pState = static_cast<const u8*>(animation.pState);
    const auto* pValues = reinterpret_cast<const PickValue<Key>*>(pState + ValuesOffset);
    const auto& random = *reinterpret_cast<const ParticleAttributeRef*>(pValues + count);
    const f32 value = particle.pEmitter->GetParticleFloat(random, particle.index);
    *pOut = (*reinterpret_cast<const PickFunction<Key>*>(pState))(pValues, value);
    return true;
}

// The engine's value is a variant: a curve of another type than the value's aborts
template <typename Key>
void UpdateKind(const ChannelValue& value, s32 firstKind, s32 firstLoopedKind, ValueType type) {
    decltype(Key::value) result{};
    if (!EvaluateKind<Key>(&result, value.animation, firstKind, firstLoopedKind)) return;
    if (value.type != static_cast<s32>(type)) {
        engine::Fatal("vfx: a curve of another type than its channel value's");
        std::abort();
    }
    *static_cast<decltype(Key::value)*>(value.pValue) = result;
}

// The kinds whose state is only a function (FloatFunction and the six after it): it gets the value and gives the
// number. True: the kind is one of them. The engine's table has functions of no keys only for floats
// (CheckCurveFunction keeps the others from being set up)
bool UpdateFunctionKind(const ChannelValue& value) {
    constexpr s32 FloatFunctionKind = 0x7;
    constexpr s32 IntFunctionKind = 0x4b;
    constexpr s32 BoolFunctionKind = 0x70;
    const s32 kind = value.animation.kind;
    if (kind == IntFunctionKind || kind == BoolFunctionKind) engine::Fatal("vfx: an int or bool function channel");
    if (kind != FloatFunctionKind) return false;
    const AnyCurveFunction pFunction = *static_cast<const AnyCurveFunction*>(value.animation.pState);
    const f32 result = reinterpret_cast<FloatFunction>(pFunction)(&value);
    if (value.type != static_cast<s32>(ValueType::Float)) {
        engine::Fatal("vfx: a FloatFunction channel whose value is not a float");
        std::abort();
    }
    *static_cast<f32*>(value.pValue) = result;
    return true;
}

}  // namespace

AnyCurveFunction FindCurveFunction(u64 id) { return FindEntry(id).pFunction; }

void CheckCurveFunction(u64 id, ValueType type, CurveFunctionUse use) {
    const CurveFunctionEntry& entry = FindEntry(id);
    if (entry.type == type && entry.use == use) return;
    char text[128];
    std::snprintf(text, sizeof(text), "vfx: the curve function %016llx is of type %d and use %d, not %d and %d",
                  static_cast<unsigned long long>(id), static_cast<s32>(entry.type), static_cast<s32>(entry.use),
                  static_cast<s32>(type), static_cast<s32>(use));
    engine::Fatal(text);
}

// The arguments are for values per particle: the curves over a particle's age or life are not in the list (IsAnimated,
// vfx_Channel.cpp), their readers evaluate them with the particle
void ParticleAttributeBuffer::UpdateAnimations(const AttributeUpdateArgs&) {
    if (isAnimatedValueListReady != 1) return;
    for (s32 i = 0; i < animatedValueCount; ++i) {
        const ChannelValue& value = *ppAnimatedValues[i];
        if (UpdateFunctionKind(value)) continue;
        UpdateKind<FloatKey>(value, AnimationKind_Float, AnimationKind_FloatLooped, ValueType::Float);
        UpdateKind<Float2Key>(value, AnimationKind_Float2, AnimationKind_Float2Looped, ValueType::Float2);
        UpdateKind<Float3Key>(value, AnimationKind_Float3, AnimationKind_Float3Looped, ValueType::Float3);
        UpdateKind<IntKey>(value, AnimationKind_Int, AnimationKind_IntLooped, ValueType::Int);
    }
}

f32 FloatChannelRef::Evaluate() const {
    if (pAnimation->kind == AnimationKind_ConstantFloat) return *static_cast<const f32*>(pAnimation->pState);
    f32 result = 0.0f;
    EvaluateKind<FloatKey>(&result, *pAnimation, AnimationKind_Float, AnimationKind_FloatLooped);
    return result;
}

f32 FloatChannelRef::Evaluate(const ChannelParticle& particle) const {
    f32 result = 0.0f;
    if (EvaluateParticleKind<FloatKey>(&result, *pAnimation, AnimationKind_Float, particle)) return result;
    return Evaluate();
}

nn::util::Float2 Float2ChannelRef::Evaluate() const {
    if (pAnimation->kind == AnimationKind_ConstantFloat2) return *static_cast<const nn::util::Float2*>(pAnimation->pState);
    nn::util::Float2 result{};
    EvaluateKind<Float2Key>(&result, *pAnimation, AnimationKind_Float2, AnimationKind_Float2Looped);
    return result;
}

// (the engine's reader has no pick of Float2s that libs builds: CheckCurveFunction and the channels' set-up stop them)
nn::util::Float2 Float2ChannelRef::Evaluate(const ChannelParticle& particle) const {
    nn::util::Float2 result{};
    if (EvaluateParticleKind<Float2Key>(&result, *pAnimation, AnimationKind_Float2, particle)) return result;
    return Evaluate();
}

nn::util::Float3 Float3ChannelRef::Evaluate() const {
    if (pAnimation->kind == AnimationKind_ConstantFloat3) return *static_cast<const nn::util::Float3*>(pAnimation->pState);
    nn::util::Float3 result{};
    EvaluateKind<Float3Key>(&result, *pAnimation, AnimationKind_Float3, AnimationKind_Float3Looped);
    return result;
}

nn::util::Float3 Float3ChannelRef::Evaluate(const ChannelParticle& particle) const {
    nn::util::Float3 result{};
    if (EvaluateParticleKind<Float3Key>(&result, *pAnimation, AnimationKind_Float3, particle)) return result;
    nn::util::Float4 picked{};
    if (EvaluatePickKind<Float3Key>(&picked, *pAnimation, AnimationKind_Float3Pick, particle)) {
        return {picked.x, picked.y, picked.z};
    }
    return Evaluate();
}

s32 IntChannel::Evaluate(const Args& args) const {
    if (m_Animation.kind == AnimationKind_ConstantInt) return *static_cast<const s32*>(m_Animation.pState);
    s32 result = 0;
    if (args.pModule != nullptr &&
        EvaluateParticleKind<IntKey>(&result, m_Animation, AnimationKind_Int, {args.pModule->GetEmitter(), args.particleIndex})) {
        return result;
    }
    EvaluateKind<IntKey>(&result, m_Animation, AnimationKind_Int, AnimationKind_IntLooped);
    return result;
}

}  // namespace nn::vfx
