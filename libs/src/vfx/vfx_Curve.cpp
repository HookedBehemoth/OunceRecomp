// The values that change with the emitter's time, every frame (ParticleAttributeBuffer::UpdateAnimations, f_812f5340),
// the curves over a particle's age or life (the channel refs' and IntChannel's Evaluate with a particle) and an animated
// integer (IntChannel::Evaluate, f_812c9aa0). The engine has one case per number of keys, and cases for values that
// nothing in the game's effect files uses: only the curves by keys are here.
#include <cmath>
#include <cstdlib>
#include <type_traits>

#include "nn/vfx/vfx_Channel.h"
#include "nn/vfx/vfx_Curve.h"
#include "nn/vfx/vfx_Emission.h"

namespace nn::vfx {
namespace {

// The float curves fuse their mix (f_814838b0); the vector ones round each product (f_814d30f0, f_814d3180)
f32 Mix(f32 a, f32 b, f32 ratio) { return std::fma(a, 1.0f - ratio, ratio * b); }
nn::util::Float2 Mix(const nn::util::Float2& a, const nn::util::Float2& b, f32 ratio) {
    return {a.x * (1.0f - ratio) + b.x * ratio, a.y * (1.0f - ratio) + b.y * ratio};
}
nn::util::Float3 Mix(const nn::util::Float3& a, const nn::util::Float3& b, f32 ratio) {
    return {a.x * (1.0f - ratio) + b.x * ratio, a.y * (1.0f - ratio) + b.y * ratio, a.z * (1.0f - ratio) + b.z * ratio};
}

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
    if constexpr (Style == CurveStyle::Step) {
        // (a NaN time: the second key for floats and ints, f_814a06b0 / f_81485020; the first for Float3, f_814d33d0)
        if constexpr (std::is_same_v<Key, Float3Key>) {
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

template <typename Key, CurveStyle Style, CurveLoop Loop, s32 Count>
decltype(Key::value) EvaluateLooped(const Key* pKeys, f32 time, f32 random, f32 period) {
    const f32 start = Loop == CurveLoop::RandomStart ? random : 0.0f;
    return Evaluate<Key, Style, Count>(pKeys, std::fmod(std::fma(period, start, time), period));
}

// A curve over a particle's life: its age as a part of its lifespan
template <typename Key, CurveStyle Style, s32 Count>
decltype(Key::value) EvaluateLife(const Key* pKeys, s32 lifespan, f32 time, f32 birthTime) {
    return Evaluate<Key, Style, Count>(pKeys, (time - birthTime) / static_cast<f32>(lifespan));
}

template <typename Key, CurveStyle Style, s32 Count>
AnyCurveFunction LifeFunction() {
    return reinterpret_cast<AnyCurveFunction>(&EvaluateLife<Key, Style, Count>);
}

template <typename Key, CurveStyle Style, CurveLoop Loop, s32 Count>
AnyCurveFunction Function() {
    if constexpr (Loop == CurveLoop::None) {
        return reinterpret_cast<AnyCurveFunction>(&Evaluate<Key, Style, Count>);
    } else {
        return reinterpret_cast<AnyCurveFunction>(&EvaluateLooped<Key, Style, Loop, Count>);
    }
}

struct CurveFunctionEntry {
    u64 id = 0;
    AnyCurveFunction pFunction = nullptr;
};

const CurveFunctionEntry CurveFunctions[] = {
    {0x15c8596a69586e32ull, Function<FloatKey, CurveStyle::Step, CurveLoop::None, 2>()},
    {0x2f7067fc728f6b79ull, Function<FloatKey, CurveStyle::Linear, CurveLoop::None, 2>()},
    {0x6aacd2040be8eff3ull, Function<FloatKey, CurveStyle::Linear, CurveLoop::None, 3>()},
    {0x8aeab1e951606591ull, Function<FloatKey, CurveStyle::Step, CurveLoop::None, 4>()},
    {0xe3ad9399507b42caull, Function<FloatKey, CurveStyle::Linear, CurveLoop::None, 4>()},
    {0x7f17ad152a66fe9bull, Function<FloatKey, CurveStyle::Linear, CurveLoop::None, 5>()},
    {0x585574c9b4bc22ffull, Function<FloatKey, CurveStyle::Linear, CurveLoop::None, 6>()},
    {0xc4f4dcbd45727e75ull, Function<FloatKey, CurveStyle::Linear, CurveLoop::None, 7>()},
    {0x190924801cb7a05bull, Function<FloatKey, CurveStyle::Linear, CurveLoop::None, 8>()},
    {0xa4584eb8317ccd02ull, Function<FloatKey, CurveStyle::Linear, CurveLoop::None, 10>()},
    {0xf46e9b02c8a6e02dull, Function<FloatKey, CurveStyle::Linear, CurveLoop::None, 11>()},
    {0x5739ae66ea6db6a9ull, Function<FloatKey, CurveStyle::Linear, CurveLoop::None, 12>()},
    {0x0af02cdc79fed631ull, Function<FloatKey, CurveStyle::Linear, CurveLoop::Loop, 2>()},
    {0x84a889979ec72d42ull, Function<FloatKey, CurveStyle::Linear, CurveLoop::Loop, 3>()},
    {0x5c66cb26a0dbcfe8ull, Function<FloatKey, CurveStyle::Linear, CurveLoop::Loop, 4>()},
    {0x4eea911e656f18ddull, Function<FloatKey, CurveStyle::Linear, CurveLoop::Loop, 5>()},
    {0x34d6e7fcc2186045ull, Function<FloatKey, CurveStyle::Linear, CurveLoop::Loop, 7>()},
    {0x3f0644511b8758beull, Function<FloatKey, CurveStyle::Linear, CurveLoop::Loop, 8>()},
    {0x3b69dd265fd979b3ull, Function<FloatKey, CurveStyle::Linear, CurveLoop::RandomStart, 13>()},
    {0x7e494d9c38cb9d5eull, LifeFunction<FloatKey, CurveStyle::Linear, 2>()},
    {0xe23db7e95a8ec0aaull, LifeFunction<FloatKey, CurveStyle::Linear, 3>()},
    {0xd409fb94d57bbb3aull, LifeFunction<FloatKey, CurveStyle::Linear, 4>()},
    {0x21d7c608865122c3ull, LifeFunction<FloatKey, CurveStyle::Linear, 5>()},
    {0x6bebb7adaf7abb58ull, LifeFunction<FloatKey, CurveStyle::Linear, 6>()},
    {0x742c2ded232b4fa9ull, Function<Float2Key, CurveStyle::Linear, CurveLoop::None, 3>()},
    {0xa4f4f8c577617d09ull, Function<Float2Key, CurveStyle::Linear, CurveLoop::None, 5>()},
    {0x6f3270a9ab9803bdull, Function<Float2Key, CurveStyle::Linear, CurveLoop::None, 6>()},
    {0x1d795e0411901f81ull, Function<Float2Key, CurveStyle::Linear, CurveLoop::None, 7>()},
    {0x376d288c0aeafa2full, Function<Float2Key, CurveStyle::Linear, CurveLoop::None, 12>()},
    {0xb1a59d26480815bfull, Function<Float2Key, CurveStyle::Linear, CurveLoop::None, 17>()},
    {0xd02ae1309ff0ab9eull, Function<Float2Key, CurveStyle::Linear, CurveLoop::None, 21>()},
    {0x82fc7960eaeadd86ull, Function<Float2Key, CurveStyle::Linear, CurveLoop::Loop, 5>()},
    {0x1b8a8a99feb47413ull, Function<Float3Key, CurveStyle::Linear, CurveLoop::None, 2>()},
    {0x9a7407a13394ad97ull, Function<Float3Key, CurveStyle::Step, CurveLoop::None, 2>()},
    {0x45a4e0197e1a5f7dull, Function<Float3Key, CurveStyle::Step, CurveLoop::None, 3>()},
    {0x734108a55983e535ull, Function<Float3Key, CurveStyle::Step, CurveLoop::None, 7>()},
    {0x53bffd5862ae32feull, Function<Float3Key, CurveStyle::Linear, CurveLoop::None, 3>()},
    {0x6f0e13732da70b7eull, Function<Float3Key, CurveStyle::Linear, CurveLoop::None, 4>()},
    {0x3555d6f899d6a3bbull, Function<Float3Key, CurveStyle::Linear, CurveLoop::None, 5>()},
    {0x2ff871111e5cfd02ull, Function<Float3Key, CurveStyle::Linear, CurveLoop::None, 6>()},
    {0xf559a89ba221d222ull, Function<Float3Key, CurveStyle::Linear, CurveLoop::None, 7>()},
    {0x63d7c1f138915bc3ull, Function<Float3Key, CurveStyle::Linear, CurveLoop::None, 8>()},
    {0x4663cd4cdb091c3bull, Function<Float3Key, CurveStyle::Linear, CurveLoop::None, 9>()},
    {0x37a9d4de718a7711ull, Function<Float3Key, CurveStyle::Linear, CurveLoop::None, 10>()},
    {0x3051ccc8ae032054ull, Function<Float3Key, CurveStyle::Linear, CurveLoop::None, 11>()},
    {0x444e5655a61e4e9aull, Function<Float3Key, CurveStyle::Linear, CurveLoop::None, 12>()},
    {0xe4bd1d0f07918409ull, Function<Float3Key, CurveStyle::Linear, CurveLoop::None, 13>()},
    {0xbbc2ce216c520dceull, Function<Float3Key, CurveStyle::Linear, CurveLoop::Loop, 2>()},
    {0xf21baa6857797707ull, Function<Float3Key, CurveStyle::Linear, CurveLoop::Loop, 3>()},
    {0xa3bce1a91c00fef2ull, Function<Float3Key, CurveStyle::Linear, CurveLoop::Loop, 4>()},
    {0xbc62a0eda5a6fba3ull, Function<Float3Key, CurveStyle::Step, CurveLoop::Loop, 4>()},
    {0x2b8f2bc4d17e2537ull, Function<Float3Key, CurveStyle::Linear, CurveLoop::Loop, 5>()},
    {0x9c675f87f2dc7c53ull, Function<Float3Key, CurveStyle::Step, CurveLoop::Loop, 5>()},
    {0xb5b9c80ce0667185ull, Function<Float3Key, CurveStyle::Step, CurveLoop::Loop, 6>()},
    {0x0c8aa9a907125e92ull, Function<Float3Key, CurveStyle::Linear, CurveLoop::Loop, 6>()},
    {0xabcf83bbf84875daull, Function<Float3Key, CurveStyle::Linear, CurveLoop::Loop, 7>()},
    {0xa9478df91e978ba7ull, Function<Float3Key, CurveStyle::Linear, CurveLoop::Loop, 8>()},
    {0xd1cd15ee67220a8aull, Function<Float3Key, CurveStyle::Linear, CurveLoop::Loop, 11>()},
    {0xa61027e8d3795ce9ull, Function<Float3Key, CurveStyle::Linear, CurveLoop::RandomStart, 2>()},
    {0x60f6e70e90fbfa6full, Function<Float3Key, CurveStyle::Linear, CurveLoop::RandomStart, 3>()},
    {0x2989b99408db9084ull, Function<Float3Key, CurveStyle::Linear, CurveLoop::RandomStart, 5>()},
    {0xa757f0ed473a209bull, Function<Float3Key, CurveStyle::Step, CurveLoop::RandomStart, 7>()},
    {0xd2c14c18b5d18320ull, Function<Float3Key, CurveStyle::Linear, CurveLoop::RandomStart, 7>()},
    {0x1cab0fd7cd7ad6f4ull, Function<Float3Key, CurveStyle::Step, CurveLoop::RandomStart, 10>()},
    {0xca5fb33cb24c187bull, Function<Float3Key, CurveStyle::Step, CurveLoop::RandomStart, 11>()},
    {0xfd22be1c4488f0bbull, LifeFunction<Float3Key, CurveStyle::Linear, 2>()},
    {0xd836638eee370a96ull, LifeFunction<Float3Key, CurveStyle::Linear, 3>()},
    {0x51d6c63d6720017bull, LifeFunction<Float3Key, CurveStyle::Linear, 4>()},
    {0x5f23f4cb655220c3ull, LifeFunction<Float3Key, CurveStyle::Linear, 5>()},
    {0x0414b60a056b4ddcull, LifeFunction<Float3Key, CurveStyle::Linear, 6>()},
    {0x8b170981e2b97f92ull, LifeFunction<Float3Key, CurveStyle::Linear, 8>()},
    {0x43f31cd0c11ee14full, Function<IntKey, CurveStyle::Step, CurveLoop::None, 2>()},
    {0x47e500f73da9ac5cull, Function<IntKey, CurveStyle::Step, CurveLoop::None, 2>()},
    {0xf1b35ae9f8258eb3ull, Function<IntKey, CurveStyle::Step, CurveLoop::None, 3>()},
    {0x86411409e312d9fbull, Function<IntKey, CurveStyle::Step, CurveLoop::None, 4>()},
};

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
// emitter's +0x130 and +0x158), in the engine's order. True: the kind is one of them. A function our table lacks gives
// the value's zero (the engine has one for every id).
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
        if (state.pFunction == nullptr) return true;
        *pOut = reinterpret_cast<CurveFunction<Key>>(state.pFunction)(pKeys, *in.pTime - birthTime);
        return true;
    }
    case CurveInputKind::ParticleLife: {
        const auto& in = *static_cast<const ParticleLifeInput*>(pInput);
        const f32 birthTime = emitter.GetParticleFloat(in.birthTime, index);
        const s32 lifespan = emitter.GetParticleInt(in.lifespan, index);
        if (state.pFunction == nullptr) return true;
        *pOut = reinterpret_cast<LifeCurveFunction<Key>>(state.pFunction)(pKeys, lifespan, *in.pTime, birthTime);
        return true;
    }
    case CurveInputKind::ParticleAgeLooped: {
        const auto& in = *static_cast<const LoopedParticleAgeInput*>(pInput);
        const f32 birthTime = emitter.GetParticleFloat(in.birthTime, index);
        const f32 random = emitter.GetParticleFloat(in.random, index);
        // (the period is an optional the engine reads: not looped aborts)
        if ((in.isLooped & 1) == 0) std::abort();
        if (state.pFunction == nullptr) return true;
        *pOut = reinterpret_cast<LoopedCurveFunction<Key>>(state.pFunction)(pKeys, *in.pTime - birthTime, random,
                                                                            in.period);
        return true;
    }
    default: {
        const auto& in = *static_cast<const LoopedParticleLifeInput*>(pInput);
        const f32 birthTime = emitter.GetParticleFloat(in.birthTime, index);
        const s32 lifespan = emitter.GetParticleInt(in.lifespan, index);
        const f32 random = emitter.GetParticleFloat(in.random, index);
        if (state.pFunction == nullptr) return true;
        *pOut = reinterpret_cast<LoopedLifeCurveFunction<Key>>(state.pFunction)(pKeys, lifespan, *in.pTime, birthTime,
                                                                                random, in.period);
        return true;
    }
    }
}

// The engine's value is a variant: a curve of another type than the value's aborts
template <typename Key>
void UpdateKind(const ChannelValue& value, s32 firstKind, s32 firstLoopedKind, ValueType type) {
    decltype(Key::value) result{};
    if (!EvaluateKind<Key>(&result, value.animation, firstKind, firstLoopedKind)) return;
    if (value.type != static_cast<s32>(type)) std::abort();
    *static_cast<decltype(Key::value)*>(value.pValue) = result;
}

// The kinds whose state is only a function (FloatFunction, IntFunction, BoolFunction): it gets the value and gives the
// number. True: the kind is one of them
bool UpdateFunctionKind(const ChannelValue& value) {
    constexpr s32 FloatFunctionKind = 0x7;
    constexpr s32 IntFunctionKind = 0x4b;
    constexpr s32 BoolFunctionKind = 0x70;
    const s32 kind = value.animation.kind;
    if (kind != FloatFunctionKind && kind != IntFunctionKind && kind != BoolFunctionKind) return false;
    const AnyCurveFunction pFunction = *static_cast<const AnyCurveFunction*>(value.animation.pState);
    // (our curve source has no functions for these ids yet: it gives null)
    if (pFunction == nullptr) return true;
    switch (kind) {
    case FloatFunctionKind: {
        const f32 result = reinterpret_cast<f32 (*)(const ChannelValue*)>(pFunction)(&value);
        if (value.type != static_cast<s32>(ValueType::Float)) std::abort();
        *static_cast<f32*>(value.pValue) = result;
        break;
    }
    case IntFunctionKind: {
        const s32 result = reinterpret_cast<s32 (*)(const ChannelValue*)>(pFunction)(&value);
        if (value.type != static_cast<s32>(ValueType::Int)) std::abort();
        *static_cast<s32*>(value.pValue) = result;
        break;
    }
    default: {
        const bool result = reinterpret_cast<bool (*)(const ChannelValue*)>(pFunction)(&value);
        if (value.type != static_cast<s32>(ValueType::Bool)) std::abort();
        *static_cast<u8*>(value.pValue) = result ? 1 : 0;
        break;
    }
    }
    return true;
}

}  // namespace

AnyCurveFunction FindCurveFunction(u64 id) {
    for (const CurveFunctionEntry& entry : CurveFunctions) {
        if (entry.id == id) return entry.pFunction;
    }
    return nullptr;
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

nn::util::Float3 Float3ChannelRef::Evaluate() const {
    if (pAnimation->kind == AnimationKind_ConstantFloat3) return *static_cast<const nn::util::Float3*>(pAnimation->pState);
    nn::util::Float3 result{};
    EvaluateKind<Float3Key>(&result, *pAnimation, AnimationKind_Float3, AnimationKind_Float3Looped);
    return result;
}

nn::util::Float3 Float3ChannelRef::Evaluate(const ChannelParticle& particle) const {
    nn::util::Float3 result{};
    if (EvaluateParticleKind<Float3Key>(&result, *pAnimation, AnimationKind_Float3, particle)) return result;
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
