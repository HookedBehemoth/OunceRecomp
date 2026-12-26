// The interpolation of the light probes at the models' points.

#include "gsys/gsys_EnvUniformBlock.h"
#include "gsys/gsys_LightProbePoints.h"
#include "nn/os/os_Atomic.h"

namespace gsys {

namespace {

constexpr s32 kUniformPointCount = 0;
constexpr s32 kUniformView = 1;
constexpr s32 kUniformEnv = 2;
constexpr s32 kStoragePoints = 0;
constexpr s32 kStorageProbes = 1;
constexpr s32 kStorageResult = 2;
constexpr s32 kStorageShadingAnalysis = 3;
constexpr s32 kStorageUnk4 = 4;
constexpr s32 kTextureInnerMaskLinear = 0;
constexpr s32 kTextureInnerMaskNearest = 1;
constexpr s32 kGroups = 8;
constexpr u32 kPointsPerGroupShift = 10;

// The program's first uniform block
struct PointCount {
    u32 count;
    u32 groups;
};

void BindUniform(agl::JobHolder& holder, const agl::ShaderProgram& program, s32 slot, const agl::UniformBlock& block) {
    program.state.Update(program);
    block.Bind(holder, program.GetUniformBlockLocation(static_cast<u32>(slot)), 0);
}

void BindStorage(agl::JobHolder& holder, const agl::ShaderProgram& program, s32 slot, const agl::ShaderStorageBlock& block) {
    program.state.Update(program);
    block.Bind(holder, program.GetStorageBlockLocation(static_cast<u32>(slot)), 0);
}

/// The view's first environment block, written by its first use in the frame
const agl::UniformBlock& UseEnvBlock(RmViewRecord& view) {
    EnvUniformBlock& env = view.envBlocks.mBuffer[0];
    if (nn::os::AtomicRef<u32>(env.writeClaimed).fetch_or(1) == 0) view.WriteEnvBlock(0);
    return env.block;
}

}  // namespace

u32 LightProbePoints::WritePoints(u64 thisFrame) {
    auto* pPoints = reinterpret_cast<LightProbePoint*>(pointBlock.GetMemberData(0));
    const s32 first = nextSlot;
    u32 count = 0;
    s32 oldCount = 0;
    bool isFull = false;
    for (s32 i = 0; i < slotCount; ++i) {
        const s32 index = (first + i) % slotCount;
        if (oldCount >= MaxOldPoints) {
            nextSlot = index;
            isFull = true;
        }
        LightProbePointSlot& slot = pSlots[static_cast<u32>(index) < static_cast<u32>(slotCount) ? index : 0];
        nn::os::LockMutex(&slot.mutex);
        if (slot.point.slot > 0) {
            const bool isNew = slot.frame == thisFrame;
            if (isNew || !isFull) {
                if (!isNew) oldCount += 1;
                pPoints[count] = slot.point;
                count += 1;
            }
        }
        nn::os::UnlockMutex(&slot.mutex);
    }
    return count;
}

const agl::ShaderProgram& LightProbePoints::SelectProgram() const {
    const agl::ShaderProgramVariations& variations = *pProgram->pVariations;
    u32 index = 0;
    for (u32 i = 0; i < OptionCount; ++i) index += options[i] * variations.GetOptionStride(i);
    return *variations.GetVariation(index);
}

void LightProbePoints::SetPoint(s32 slot, const nn::util::Float3& position) {
    LightProbePointSlot& point = pSlots[static_cast<u32>(slot) < static_cast<u32>(slotCount) ? slot : 0];
    nn::os::LockMutex(&point.mutex);
    point.point = {position, slot};
    point.frame = frame;
    nn::os::UnlockMutex(&point.mutex);
}

void LightProbePoints::SetView(const LightProbeViewEvent& event) { SetView(event.pCamera->frustum, agl::GetGraphicsDepthMode()); }

void LightProbePoints::SetView(const sead::Frustum& frustum, sead::DepthMode graphicsDepthMode) {
    constexpr s32 Member_View = 0;
    const f32 clipMax = static_cast<u32>(graphicsDepthMode) < 2 ? 1.0f : 0.0f;
    view.view = frustum.view;
    view.projection = frustum.projection;
    view.clipMin = graphicsDepthMode != sead::DepthMode::kMinusOneToOne ? 0.0f : -1.0f;
    view.invClipRange = 1.0f / (clipMax - view.clipMin);
    viewBlock.FlipCopy();
    *reinterpret_cast<View*>(viewBlock.GetMemberData(Member_View)) = view;
}

void LightProbePoints::Dispatch(agl::JobHolder& holder, const LightProbeDispatchArg& arg) {
    if (isReady != 1) return;
    pointBlock.SetCurrentCopy(pointBlock.GetNextCopy());
    const u64 thisFrame = frame;
    nn::os::AtomicRef<u64>(frame).fetch_add(1);

    if (slotCount < 1) return;
    const u32 count = WritePoints(thisFrame);
    if (count == 0) return;

    const LightProbeSettings* pSettings = GetLightProbeSettings();
    if (pSettings == nullptr || (pSettings->flagsE20 & LightProbeSettings::FlagE20_Probes) == 0) return;

    const agl::ShaderProgram& program = SelectProgram();
    const agl::ShaderStorageBlock& analysisBlock = pSettings->pShadingAnalysis->block;
    program.Activate(holder);
    const PointCount pointCount = {count, (count >> kPointsPerGroupShift) + 1};
    const agl::UniformBlock& countBlock = *agl::AllocFrameUniformBlock(&pointCount, sizeof(pointCount));
    BindUniform(holder, program, kUniformPointCount, countBlock);
    BindUniform(holder, program, kUniformView, viewBlock);
    BindUniform(holder, program, kUniformEnv, UseEnvBlock(*arg.pView));
    BindStorage(holder, program, kStoragePoints, pointBlock);
    BindStorage(holder, program, kStorageProbes, GetLightProbeBlock());
    BindStorage(holder, program, kStorageResult, resultBlock);
    BindStorage(holder, program, kStorageShadingAnalysis, analysisBlock);
    BindStorage(holder, program, kStorageUnk4, unkBlock180);
    program.BindTextureSampler(holder, kTextureInnerMaskLinear, *arg.pInnerMaskLinear);
    program.BindTextureSampler(holder, kTextureInnerMaskNearest, *arg.pInnerMaskNearest);
    holder.commandBuffer.Dispatch(kGroups, 1, 1);

    agl::ShaderStorageBlock::BarrierOption option;
    option.flags = agl::ShaderStorageBlock::BarrierFlag_Indirect;
    resultBlock.Barrier(holder, option);
}

}  // namespace gsys
