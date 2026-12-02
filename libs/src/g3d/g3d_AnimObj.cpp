#include "nn/g3d/g3d_AnimObj.h"

#include <limits>

#include "nn/util/util_BitArray.h"
#include "nn/util/util_BitUtil.h"

namespace nn::g3d {

namespace {

constexpr f32 NoFrame = std::numeric_limits<f32>::infinity();

}  // namespace

f32 PlayOnce(f32 frame, f32 start, f32 end, u64) {
    if (!(frame < end)) return end;
    return frame < start ? start : frame;
}

f32 PlayLoop(f32 frame, f32 start, f32 end, u64) {
    const f32 length = end - start;
    if (frame >= end) {
        if (length == 0.0f) return start;
        const f32 past = frame - end;
        return start + (past - length * static_cast<f32>(static_cast<s32>(past / length)));
    }
    if (frame < start) {
        if (length == 0.0f) return start;
        const f32 before = start - frame;
        return end - (before - length * static_cast<f32>(static_cast<s32>(before / length)));
    }
    return frame;
}

void AnimFrameCtrl::Initialize(s32 frameCount, bool loop) {
    value = 0.0f;
    unk04 = 0.0f;
    unk08 = static_cast<f32>(frameCount);
    step = 1.0f;
    pFunction = loop ? PlayLoop : PlayOnce;
    functionArg = 0;
}

void AnimContextTable::Reset() {
    lastFrame = NoFrame;
    if (count > capacity) return;
    for (s32 i = 0; i < count; ++i) {
        pContexts[i].frame = NoFrame;
        pContexts[i].flags = 0;
    }
}

void ModelAnimObj::InitializeTables(const MemoryBlock& bind, s32 bindCount, const MemoryBlock& context, s32 curveCount,
                                    const MemoryBlock& result, void* pMemory) {
    m_pMemory = pMemory;
    m_Bind.Initialize(bind.Get<u32>(pMemory), bindCount);
    m_Contexts.Initialize(context.Get<AnimCurveContext>(pMemory), curveCount);
    m_pResult = result.Get<void>(pMemory);
}

void ModelAnimObj::SetFile(s32 frameCount, bool loop, u16 animCount, s32 curveCount) {
    m_Bind.isBound = 0;
    m_FrameCtrl.Initialize(frameCount, loop);
    m_Bind.animCount = animCount;
    m_Contexts.count = curveCount;
    m_Contexts.Reset();
}

// ---- Skeletal animations ------------------------------------------------------

void SkeletalAnimObj::InitializeArgument::CalculateMemorySize() {
    layout.Reset();
    result.SetSize(ResultSize * static_cast<usize>(boneAnimCount), 8);
    bind.SetSize(sizeof(u32) * static_cast<usize>(GetBindCount(boneCount, boneAnimCount)), 8);
    contexts.SetSize(context && contextAllowed ? sizeof(AnimCurveContext) * static_cast<usize>(curveCount) : 0, 8);
    retargets.SetSize(retarget ? RetargetSize * static_cast<usize>(boneAnimCount) : 0, 0x10);
    layout.Append(result);
    layout.Append(bind);
    layout.Append(contexts);
    layout.Append(retargets);
}

void SkeletalAnimObj::Initialize(const InitializeArgument& arg, void* pMemory) {
    m_pRes = nullptr;
    InitializeTables(arg.bind, GetBindCount(arg.boneCount, arg.boneAnimCount), arg.contexts, arg.curveCount, arg.result, pMemory);
    m_ResultCount = arg.boneAnimCount;
    m_pRetargets = arg.retargets.Get<void>(pMemory);
}

void SkeletalAnimObj::SetResource(const ResSkeletalAnim& res) {
    m_pRes = &res;
    m_pBoneAnims = res.pBoneAnimArray;
    SetFile(res.frameCount, (res.flags & AnimFileFlag::Loop) != 0, res.boneAnimCount, res.curveCount);
}

void SkeletalAnimObj::BindModel(ModelObj& model) { detail::BindSkeletalAnim(*this, model); }

// ---- Material animations ------------------------------------------------------

void MaterialAnimObj::InitializeArgument::CalculateMemorySize() {
    layout.Reset();
    result.SetSize(sizeof(f32) * static_cast<usize>(curveCount), 8);
    bind.SetSize(sizeof(u32) * static_cast<usize>(GetBindCount(materialCount, materialAnimCount)), 8);
    subBind.SetSize(nn::util::AlignUp(sizeof(u16) * static_cast<usize>(subBindCount), sizeof(u32)), 8);
    contexts.SetSize(context && contextAllowed ? sizeof(AnimCurveContext) * static_cast<usize>(curveCount) : 0, 8);
    textures.SetSize(sizeof(void*) * static_cast<usize>(textureCount), 8);
    textureDescriptors.SetSize(sizeof(u64) * static_cast<usize>(textureCount), 8);
    layout.Append(result);
    layout.Append(bind);
    layout.Append(subBind);
    layout.Append(contexts);
    layout.Append(textures);
    layout.Append(textureDescriptors);
}

void MaterialAnimObj::Initialize(const InitializeArgument& arg, void* pMemory) {
    m_pRes = nullptr;
    InitializeTables(arg.bind, GetBindCount(arg.materialCount, arg.materialAnimCount), arg.contexts, arg.curveCount, arg.result,
                     pMemory);
    m_MaterialAnimCount = arg.materialAnimCount;
    m_SubBindCount = arg.subBindCount;
    m_TextureCount = arg.textureCount;
    m_CurveCount = arg.curveCount;
    m_pSubBind = arg.subBind.Get<u16>(pMemory);
    m_ppTextures = arg.textures.Get<const void*>(pMemory);
    m_pTextureDescriptors = arg.textureDescriptors.Get<u64>(pMemory);
}

void MaterialAnimObj::SetResource(const ResMaterialAnim& res) {
    m_pRes = &res;
    m_pMaterialAnims = res.pMaterialAnimArray;
    SetFile(res.frameCount, (res.flags & AnimFileFlag::Loop) != 0, res.materialAnimCount, res.curveCount);
    for (u32 i = 0; i < res.textureCount; ++i) {
        m_ppTextures[i] = res.ppTextures[i];
        m_pTextureDescriptors[i] = res.pTextureDescriptors[i];
    }
}

void MaterialAnimObj::BindModel(ModelObj& model) { detail::BindMaterialAnim(*this, model); }

// ---- Bone visibility animations -----------------------------------------------

void BoneVisibilityAnimObj::InitializeArgument::CalculateMemorySize() {
    layout.Reset();
    result.SetSize(sizeof(u32) * nn::util::DivideUp(static_cast<usize>(animCount), nn::util::BitArray::BitsPerWord), 8);
    bind.SetSize(sizeof(u32) * static_cast<usize>(GetBindCount(boneCount, animCount)), 8);
    contexts.SetSize(context && contextAllowed ? sizeof(AnimCurveContext) * static_cast<usize>(curveCount) : 0, 8);
    layout.Append(result);
    layout.Append(bind);
    layout.Append(contexts);
}

void BoneVisibilityAnimObj::Initialize(const InitializeArgument& arg, void* pMemory) {
    m_pRes = nullptr;
    InitializeTables(arg.bind, GetBindCount(arg.boneCount, arg.animCount), arg.contexts, arg.curveCount, arg.result, pMemory);
    m_AnimCount = static_cast<u16>(arg.animCount);
}

void BoneVisibilityAnimObj::SetResource(const ResBoneVisibilityAnim& res) {
    m_pRes = &res;
    m_pBindIndices = res.pBindIndexArray;
    m_CurveCount = res.curveCount;
    SetFile(res.frameCount, (res.flags & AnimFileFlag::Loop) != 0, res.animCount, res.curveCount);
}

void BoneVisibilityAnimObj::BindModel(ModelObj& model) { detail::BindBoneVisibilityAnim(*this, model); }

}  // namespace nn::g3d
