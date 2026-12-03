// The choice of the 3D's scale
#include "gsys/gsys_ResolutionControl.h"

#include <algorithm>
#include <atomic>
#include <cmath>

#include "engine/engine_Calls.h"

namespace gsys {

namespace {

constexpr f32 kPerLine = 0.0009259259f;   // (1 / 1080)
constexpr f32 kCost60Base = 7.0f;
constexpr f32 kHalfPi = 1.5707964f;

/// How long the parts of a frame take on the GPU, in milliseconds
struct CostModel {
    f32 with5B;
    f32 without5B;
    f32 base;
    f32 perCount40;
    f32 perCount3CPair;
    f32 fixedPart;
    f32 fill;
    f32 fillWithBase;   // (the start's)

    f32 GetPart5B(const ResolutionFrame& frame) const { return frame.flag5B != 0 ? with5B : without5B; }
};
constexpr CostModel kCostModels[] = {
    {4.9f, 0.4f, 14.0f, 2.25e-05f, 6e-05f, 3.9f, 6.2999997f, 13.299999f},
    {4.3f, 1.3f, 13.0f, 1.5e-05f, 3e-05f, 3.3f, 4.2f, 11.2f},
};
const CostModel& GetModel(const ResolutionFrame& frame) { return kCostModels[frame.model == 1 ? 1 : 0]; }

struct GpuTimeSource {
    u8 reserved00[0xc] = {};
    f32 time = 0.0f;   // +0xc
};
static_assert(NN_OFFSETOF(GpuTimeSource, time) == 0xc);

struct FrameTimer {
    u8 reserved00[0x18] = {};
    f32 frameTime = 0.0f;   // +0x18
};
static_assert(NN_OFFSETOF(FrameTimer, frameTime) == 0x18);

f32 GetGpuTime() { return (*static_cast<GpuTimeSource* const*>(engine::GetAddresses().pGpuTimeSource))->time; }
f32 GetFrameTime() { return (*static_cast<FrameTimer* const*>(engine::GetAddresses().pFrameTimer))->frameTime; }

void SetFlag(u32& flags, u32 flag) { std::atomic_ref<u32>(flags).fetch_or(flag, std::memory_order_relaxed); }
void ClearFlag(u32& flags, u32 flag) { std::atomic_ref<u32>(flags).fetch_and(~flag, std::memory_order_relaxed); }

const ResolutionLevel& GetLevel(const ResolutionNode& node) {
    return *reinterpret_cast<const ResolutionLevel*>(reinterpret_cast<const u8*>(&node) - NN_OFFSETOF(ResolutionLevel, node));
}

struct Angles {
    f32 x;
    f32 y;
    f32 z;
};

Angles CalcAngles(const f32 (&m)[12]) {
    constexpr f32 kEpsilon = 1.1920929e-06f;
    const f32 size = m[8] < 0.0f ? -m[8] : m[8];
    if (1.0f - size < kEpsilon) return {0.0f, (m[8] * -kHalfPi) / size, std::atan2(-m[1], m[2] * -m[8])};
    Angles angles;
    angles.x = std::atan2(m[9], m[10]);
    if (m[8] > 1.0f) {
        angles.y = -kHalfPi;
    } else if (m[8] < -1.0f) {
        angles.y = kHalfPi;
    } else {
        angles.y = std::asin(-m[8]);
    }
    angles.z = std::atan2(m[4], m[0]);
    return angles;
}

s8 CountDown(s8 value) { return value > 1 ? static_cast<s8>(value - 1) : s8{0}; }

}  // namespace

f32 ResolutionControl::CalcSize(f32 scale) const {
    const f32 size = scale * frame.referenceSize;
    const s32 whole = static_cast<s32>(size);
    const s32 stepped = frame.sizeStep != 0 ? whole / frame.sizeStep * frame.sizeStep : 0;
    const bool fits = size == std::trunc(size) && whole == stepped;
    return fits ? std::trunc(size) : static_cast<f32>(stepped);
}

f32 ResolutionControl::GetLevelScale(s32 wantedLevel) const {
    if (wantedLevel == NoLevel && (flags & Flag_NoLevelIsFirst) == 0) return 1.0f;
    const u32 index = static_cast<u32>(std::max(wantedLevel, 0));
    for (const ResolutionNode* pNode = levels.pNext; pNode != &levels; pNode = pNode->pNext) {
        const ResolutionLevel& found = GetLevel(*pNode);
        if (found.index == index) return CalcSize(found.scale) / frame.outputSize;
    }
    return 1.0f;
}

s32 ResolutionControl::SelectLevel(f32 cost, s32 currentLevel) {
    constexpr f32 kSpare = 3.0f;
    constexpr f32 kTimePerLevel = 6.0f;
    const f32 pairs = static_cast<f32>(frame.count3C / 2);
    const f32 count40 = static_cast<f32>(frame.count40);
    const f32 fillPart = frame.cost60 + kCost60Base;
    {
        const CostModel& model = GetModel(frame);
        const f32 lines = frame.referenceSize * kPerLine;
        f32 time = ((cost + kSpare) + model.fixedPart) + model.GetPart5B(frame);
        time = std::fma(lines * lines, model.fill + fillPart, time);
        time = time + model.base;
        time = std::fma(model.perCount3CPair, pairs, time);
        estimate = std::fma(model.perCount40, count40, time);
    }
    if (estimate < budget) return 0;

    s32 best = levelCount - 1;
    const CostModel& model = kCostModels[frame.model != 0 ? 1 : 0];
    const f32 raiseMargin = frame.model != 0 ? -2.0f : -4.0f;
    const f32 fillPerLine = (model.fill + fillPart) * kPerLine;
    f32 rest = model.GetPart5B(frame) + (model.base + model.fixedPart);
    rest = std::fma(model.perCount3CPair, pairs, rest);
    rest = std::fma(model.perCount40, count40, rest);
    const f32 perOutput = 1.0f / frame.outputSize;
    u32 bestIndex = 100;
    s32 place = 0;
    for (const ResolutionNode* pNode = levels.pNext; pNode != &levels; pNode = pNode->pNext, ++place) {
        const ResolutionLevel& candidate = GetLevel(*pNode);
        const f32 size = CalcSize(candidate.scale);
        const f32 ratio = size * perOutput;
        const f32 margin = ratio > frame.leastScale && currentLevel > place ? raiseMargin : 0.0f;
        f32 time = std::fma(ratio * ratio, cost, rest);
        time = std::fma(size * fillPerLine, size * kPerLine, time);
        if ((flags & Flag_LimitCost) != 0) {
            const f32 limit = std::fma(static_cast<f32>(currentLevel - place), kTimePerLevel, frame.gpuTime);
            time = time < limit ? time : limit;
        }
        if (time + kSpare < margin + budget && candidate.index < bestIndex) {
            best = place;
            bestIndex = candidate.index;
        }
    }
    return best;
}

void ResolutionControl::FillSamples(f32 cost, f32 frameTime) {
    for (s32 i = 0; i < static_cast<s32>(sampleCount); ++i) pSamples[i] = {cost, frameTime};
}

void ResolutionControl::AddSample(f32 gpuTime, f32 frameTime) {
    constexpr u32 kSamples = 2000;
    const ResolutionFrame& measured = frameBefore;   // (the GPU's time is two frames old)
    const CostModel& model = GetModel(measured);
    const f32 ratio = measured.renderedSize / measured.outputSize;
    const f32 lines = measured.renderedSize * kPerLine;
    f32 others = (lines * lines) * (model.fill + (measured.cost60 + kCost60Base));
    others = std::fma(model.perCount3CPair, static_cast<f32>(measured.count3C / 2), others);
    others = std::fma(-model.perCount40, static_cast<f32>(measured.count40), -others);
    others = others - ((model.fixedPart + model.base) + model.GetPart5B(measured));
    f32 cost = gpuTime + others;
    if (ratio > 0.0f) cost = cost / (ratio * ratio);

    sampleIndex = static_cast<s32>((static_cast<u32>(sampleIndex) + 1) % kSamples);
    if ((flags & Flag_ResetSamples) != 0) {
        FillSamples(cost, frameTime);
        sampleWait = 2;
        ClearFlag(flags, Flag_ResetSamples);
    } else if (sampleWait == 0) {
        GetSample(sampleIndex) = {cost, frameTime};
    }
}

f32 ResolutionControl::PredictCost() const {
    const s32 count = static_cast<s32>(sampleCount);
    const s32 oldest = sampleIndex + 1 >= count ? 0 : sampleIndex + 1;
    s32 used = 0;
    f32 span = 0.0f;
    for (s32 i = sampleIndex;;) {
        const s32 at = i < 0 ? count - 1 : i;
        span = GetSample(at).time + span;
        if (span > sampleWindow) break;
        ++used;
        if (at == oldest) break;
        i = at - 1;
    }

    // A straight line through the costs, at the next frame's time
    u32 first = static_cast<u32>(sampleIndex + 1 + count - used);
    if (sampleCount != 0) first %= sampleCount;
    f32 time = 0.0f;
    f32 sumCostTime = 0.0f;
    f32 sumTime = 0.0f;
    f32 sumCost = 0.0f;
    f32 sumTimeTime = 0.0f;
    for (s32 i = static_cast<s32>(first);; ++i) {
        if (i >= count) i = 0;
        const ResolutionSample& sample = GetSample(i);
        if (sample.cost < 0.0f) return 0.0f;
        sumCostTime = std::fma(sample.cost, time, sumCostTime);
        sumTimeTime = std::fma(time, time, sumTimeTime);
        sumTime = time + sumTime;
        sumCost = sample.cost + sumCost;
        time = sample.time + time;
        if (i == sampleIndex) break;
    }
    const f32 n = static_cast<f32>(used);
    const f32 slope = std::fma(sumCostTime, n, -(sumCost * sumTime));
    const f32 offset = std::fma(sumCost, sumTimeTime, -(sumTime * sumCostTime));
    const f32 divisor = std::fma(sumTimeTime, n, -(sumTime * sumTime));
    const f32 at = std::fma(GetSample(sampleIndex).time, 2.0f, time);
    return std::fma(at, slope, offset) / divisor;
}

bool ResolutionControl::IsTurningFast() const {
    constexpr f32 kFast = 5.0f;   // radians a second
    const ResolutionSample sample = GetSample(sampleIndex);
    const Angles now = CalcAngles(frame.camera);
    const Angles before = CalcAngles(frameBefore.camera);
    if (sample.time == 0.0f || sample.cost == -1.0f) return false;
    const f32 x = now.x - before.x;
    const f32 y = now.y - before.y;
    const f32 z = now.z - before.z;
    return std::sqrt(std::fma(x, x, std::fma(y, y, z * z))) / sample.time > kFast;
}

ResolutionChoice ResolutionControl::UpdateDynamic(f32 gpuTime) {
    constexpr f32 kBudgetByMode[] = {-3.0f, -12.0f, -16.0f};
    constexpr f32 kMostTime = 1000.0f;
    constexpr f32 kCount40Change = 4e-05f;
    constexpr f32 kCount3CChange = 8e-05f;
    constexpr f32 kShortWait = 0.16666667f;
    constexpr f32 kModel0StartScale = 1.7777778f;

    if (frame.mode < 3) budget = (budgetOverride > 0.0f ? budgetOverride : budgetBase) + kBudgetByMode[frame.mode];
    frame.cost60 = frame.cost50;
    if (frame.flag58 == 1) frame.cost60 = frame.cost50 + 8.0f;
    const f32 frameTime = GetFrameTime();
    if (gpuTime < kMostTime) lastGpuTime = gpuTime;

    if (measureWait == 0 && (frame.flag5B & 1) == 0 && (frame.isHeld & 1) == 0) {
        AddSample(gpuTime, frameTime);
        const f32 predicted = PredictCost();
        const f32 newest = GetSample(sampleIndex).cost;
        const s32 more40 = std::max(frame.count40 - lastFrame.count40, 0);
        const s32 more3C = std::max(frame.count3C - lastFrame.count3C, 0);
        f32 cost = newest > predicted ? newest : predicted;
        cost = std::fma(static_cast<f32>(more40), kCount40Change, cost);
        costs[2] = costs[1];
        costs[1] = costs[0];
        costs[0] = std::fma(static_cast<f32>(more3C), kCount3CChange, cost);
    }

    const auto choose = [this](f32 scale) {
        return ResolutionChoice{scale, lastLevel == level ? ResolutionChoice::State_Same : ResolutionChoice::State_Changed};
    };
    if ((flags & Flag_Restart) != 0) {
        raiseWait = static_cast<u8>(raiseDelay);
        lowerWait = static_cast<u8>(lowerDelay);
        measureWait = 0;
        turnWait = 0;
        if ((frame.isHeld & 1) == 0) {
            const CostModel& model = GetModel(frame);
            const f32 lines = frame.renderedSize * kPerLine;
            f32 time = model.GetPart5B(frame) + (model.fixedPart + model.base);
            time = std::fma(model.perCount3CPair, static_cast<f32>(frame.count3C / 2), time);
            time = std::fma(model.perCount40, static_cast<f32>(frame.count40), time);
            time = std::fma(lines * lines, model.fillWithBase + frame.cost50, time);
            f32 cost = startTime - time;
            if (frame.model == 0) cost = cost * kModel0StartScale;
            FillSamples(cost, frameTime);
            sampleWait = 2;
            level = SelectLevel(cost, 0);
            const f32 scale = GetLevelScale(level);
            ClearFlag(flags, Flag_Restart);
            return choose(scale);
        }
        ClearFlag(flags, Flag_Restart);
    }

    f32 scale = GetLevelScale(level);
    s32 wanted = level;
    if ((frame.isHeld & 1) == 0) {
        const bool isUrgent = ((frame.flag5B | (frame.cost60 != 0.0f ? 1 : 0)) & 1) != 0;
        wanted = SelectLevel(costs[0], level);
        if (isUrgent && wanted > level) raiseWait = 0;
    }
    if (wanted == level) {
        raiseWait = static_cast<u8>(std::min<s32>(static_cast<s8>(raiseDelay), raiseWait + 1));
        lowerWait = static_cast<u8>(std::min<s32>(lowerDelay, lowerWait + 1));
        if ((flags & Flag_FastTurn) != 0) {
            const s32 wait = static_cast<s32>(static_cast<f32>(lowerDelay) * kShortWait);
            lowerWait = static_cast<u8>(std::min<s32>(wait, lowerWait + 1));
        }
        return choose(scale);
    }
    if (wanted < level) {
        if (lowerWait != 0) {
            --lowerWait;
            return choose(scale);
        }
        ClearFlag(flags, Flag_FastTurn);
        raiseWait = static_cast<u8>(raiseDelay);
        lowerWait = static_cast<u8>(lowerDelay - 1);
    } else {
        if (raiseWait != 0) {
            --raiseWait;
            return choose(scale);
        }
        if (turnWait > 0 || IsTurningFast()) SetFlag(flags, Flag_FastTurn);
        lowerWait = static_cast<u8>(lowerDelay);
        if ((flags & Flag_FastTurn) != 0) lowerWait = static_cast<u8>(static_cast<s32>(static_cast<f32>(lowerDelay) * kShortWait));
        raiseWait = static_cast<u8>(raiseDelay - 1);
    }
    level = wanted;
    return choose(GetLevelScale(level));
}

ResolutionChoice ResolutionControl::Update(const ResolutionFrame& now) {
    const engine::Calls& calls = engine::GetCalls();
    frameBefore = lastFrame;
    lastFrame = frame;
    frame = now;
    const u8 levelBefore = static_cast<u8>(level);
    const f32 gpuTime = GetGpuTime();
    frame.gpuTime = gpuTime;

    ResolutionChoice choice;
    const f32 playersScale = calls.fixed_render_scale();   // (0: not yet)
    if (playersScale > 0.0f || (flags & Flag_Dynamic) == 0) {
        constexpr u32 kMostLevel = 0xfffffffd;
        choice.scale = playersScale > 0.0f ? playersScale : 1.0f;
        choice.state = static_cast<u32>(lastLevel) > kMostLevel ? ResolutionChoice::State_Same : ResolutionChoice::State_Fixed;
    } else {
        calls.dynamic_resolution_ran();
        choice = UpdateDynamic(gpuTime);
    }
    sampleWait = CountDown(sampleWait);
    measureWait = CountDown(measureWait);
    turnWait = CountDown(turnWait);
    lastLevel = levelBefore;
    return choice;
}

}  // namespace gsys
