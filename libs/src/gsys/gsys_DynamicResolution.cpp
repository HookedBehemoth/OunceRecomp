// The dynamic resolution: the GPU's time inside a budget
#include "gsys/gsys_DynamicResolution.h"

#include <algorithm>

namespace gsys {

namespace {

constexpr f32 kResolutionStep = 0.01f;
constexpr f32 kLargestRatioMin = 0.999f;
constexpr f32 kTriedValue = 0.001f;
constexpr s32 kLastStep = 4;

}  // namespace

f32 GpuTime::GetLastTime() const {
    if (sampleCount == 0) return time;
    return pSamples[position - (position < capacity ? 0 : capacity)].time;
}

void GpuTime::Clear() {
    position = 0;
    sampleCount = 0;
}

void GpuTimeResolution::Adjust(f32 timeLeft) {
    const f32 step = timeLeft * kResolutionStep;
    ratio += step * (step < 0.0f ? gainDown * scaleDown : gainUp * scaleUp);
    if (ratioMin >= 1.0f) ratioMin = kLargestRatioMin;
    if (ratio < ratioMin) ratio = ratioMin;
    if (ratio > 1.0f) ratio = 1.0f;
}

void DynamicResolution::UpdateState(DynamicResolutionFrame& frame, u32 index) {
    using Frame = DynamicResolutionFrame;
    const bool isCurrent = currentFrame == index;
    const bool isActive = (frame.history & Frame::History_BeforeLast) != 0;
    frame.history = static_cast<u8>(frame.history << 1 | (isCurrent ? Frame::History_Last : 0));
    GpuTime& gpuTime = GetGpuTimes().Get(index);
    if (isActive) {
        frame.time = gpuTime.time;
        frame.lastTime = gpuTime.GetLastTime();
    }
    const f32 time = (flags1d & Flag1d_LastTime) != 0 ? frame.lastTime : frame.time;
    const f32 timeLeft = budget - time;
    const f32 difference = timeLeft < 0.0f ? -timeLeft : timeLeft;
    const bool canTryFeature = (actionMask & Action_Feature) != 0;
    const bool canTryValue = (actionMask & Action_Value) != 0;

    bool isCleared = false;
    s32 next = frame.nextState;
    for (;;) {
        switch (next) {
            case Frame::State_Full:
                if (!isActive) break;
                if (timeLeft > 0.0f) {
                    next = frame.nextState = Frame::State_Steady;
                } else if (canTryValue && frame.value > 0.0f) {
                    frame.value = 0.0f;
                    isCleared = true;
                } else if (canTryFeature && (frame.isFeatureOff & 1) == 0) {
                    frame.isFeatureOff = 1;
                    isCleared = true;
                } else {
                    next = frame.nextState = Frame::State_Resolution;
                }
                break;
            case Frame::State_Steady:
                if (!isActive) break;
                if (timeLeft < 0.0f) {
                    next = frame.nextState = Frame::State_Full;
                } else if (canTryFeature && frame.isFeatureOff == 1 && frame.featureCost < timeLeft) {
                    next = frame.nextState = Frame::State_TryFeature;
                } else if (canTryValue && frame.value == 0.0f && frame.valueCost < timeLeft) {
                    next = frame.nextState = Frame::State_TryValue;
                }
                break;
            case Frame::State_TryFeature:
                isCleared = true;
                if (frame.step == 0) {
                    if (isCurrent) {
                        frame.isFeatureOff = 0;
                        frame.step = 1;
                        frame.timeBefore = frame.time;
                    }
                } else if (frame.step == 1) {
                    frame.isFeatureOff = 1;
                    frame.step = 2;
                } else if (frame.step == 2) {
                    const f32 cost = frame.time - frame.timeBefore + costMargin;
                    if (frame.featureCostMin < cost) frame.featureCost = cost;
                    frame.step = 3;
                } else if (frame.step == 3) {
                    if (!isActive) break;
                    if (frame.isFeatureOff == 1 && frame.featureCost < timeLeft) {
                        frame.isFeatureOff = 0;
                    } else {
                        next = frame.nextState = Frame::State_Steady;
                    }
                    frame.step = kLastStep;
                } else if (frame.step != kLastStep || isActive) {
                    next = frame.nextState = Frame::State_Steady;
                }
                break;
            case Frame::State_TryValue:
                isCleared = true;
                if (frame.step == 0) {
                    if (isCurrent) {
                        frame.value = kTriedValue;
                        frame.step = 1;
                        frame.timeBefore = frame.time;
                    }
                } else if (frame.step == 1) {
                    frame.value = 0.0f;
                    frame.step = 2;
                } else if (frame.step == 2) {
                    const f32 cost = frame.time - frame.timeBefore + costMargin;
                    if (frame.valueCostMin < cost) frame.valueCost = cost;
                    frame.step = 3;
                } else if (frame.step == 3) {
                    if (!isActive) break;
                    if (frame.value == 0.0f && frame.valueCost < timeLeft) {
                        frame.value = kTriedValue;
                    } else {
                        next = frame.nextState = Frame::State_Steady;
                    }
                } else if (frame.step != kLastStep || isActive) {
                    next = frame.nextState = Frame::State_Steady;
                }
                break;
            case Frame::State_Resolution:
                if (!isActive || ((flags1d & Flag1d_DeadZone) != 0 && difference < deadZone)) break;
                frame.resolution.Adjust(timeLeft);
                if (frame.resolution.ratio == 1.0f) frame.nextState = Frame::State_Steady;
                next = frame.nextState;
                break;
            default:
                break;
        }
        const s32 before = frame.state;
        frame.state = next;
        if (before == next) break;
        frame.step = 0;
    }
    if (isCleared) gpuTime.Clear();
}

void DynamicResolution::AddRecord(DynamicResolutionFrame& frame, u32 index) {
    using Record = DynamicResolutionFrame::Record;
    Record& record = frame.GetRecord();
    record.time = static_cast<u8>(static_cast<s32>(frame.time));
    record.featureCost = static_cast<u8>(static_cast<s32>(frame.featureCost));
    record.valueCost = static_cast<u8>(static_cast<s32>(frame.valueCost));
    record.ratio = static_cast<u8>(static_cast<s32>(frame.resolution.ratio * 100.0f));

    constexpr u8 set = Record::Flag_Current | Record::Flag_Active | Record::Flag_ValueOff | 1u << Record::FlagBit_FeatureOff |
                       Record::Flag_LowResolution;
    u8 value = static_cast<u8>(frame.isFeatureOff << Record::FlagBit_FeatureOff);
    if (currentFrame == index) value |= Record::Flag_Current;
    // (the history has this update's bit too by now)
    if ((frame.history & DynamicResolutionFrame::History_BeforeLast << 1) != 0) value |= Record::Flag_Active;
    if (frame.value == 0.0f) value |= Record::Flag_ValueOff;
    if (frame.resolution.ratio != 1.0f) value |= Record::Flag_LowResolution;
    record.flags = static_cast<u8>((record.flags & ~set) | value);
}

void DynamicResolution::Update(s32 pipelineCount, RenderPipeline* const* ppPipelines) {
    const GpuTimes& gpuTimes = GetGpuTimes();
    currentFrame = gpuTimes.currentFrame;

    for (s32 index = 0; index < frameCount && static_cast<u32>(index) < gpuTimes.frameCount; ++index) {
        DynamicResolutionFrame& frame = pFrames[index];
        const bool isOn = (flags & Flag_On) != 0;
        for (s32 i = 0; i < frame.actionCount; ++i) {
            for (s32 k = 0; k < pipelineCount; ++k) frame.ppActions[i]->Begin(k, *ppPipelines[k], isOn);
        }
        if (!isOn) {
            for (s32 i = 0; i < frame.actionCount; ++i) {
                for (s32 k = 0; k < pipelineCount; ++k) frame.ppActions[i]->Reset(k, *ppPipelines[k]);
            }
            return;
        }

        UpdateState(frame, static_cast<u32>(index));
        for (s32 i = 0; i < frame.actionCount; ++i) {
            GpuTimeAction& action = *frame.ppActions[i];
            action.Update();
            const bool isUsed = (actionMask >> (i & 31) & 1) != 0;
            for (s32 k = 0; k < pipelineCount; ++k) {
                if (isUsed) action.Apply(k, *ppPipelines[k]);
                else action.Reset(k, *ppPipelines[k]);
            }
        }
        AddRecord(frame, static_cast<u32>(index));
    }

    for (s32 i = 0; i < frameCount; ++i) {
        const u32 next = pFrames[i].recordIndex + 1;
        pFrames[i].recordIndex = next < static_cast<u32>(DynamicResolutionFrame::RecordCount) ? next : 0;
    }
}

}  // namespace gsys
