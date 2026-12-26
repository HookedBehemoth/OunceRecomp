// The shadows' members of a view's block
#include "agl/agl_DrawContext.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"
#include "nn/util/util_Matrix.h"

namespace gsys {

namespace {

using nn::util::Float4;
using nn::util::MatrixRowMajor4x3f;
using nn::util::MatrixRowMajor4x4f;

/// Of a shadow that is off: every point is at 0
constexpr MatrixRowMajor4x4f kNoMatrix = {{{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 1}}};
constexpr f32 kNoSplit = 3.40282347e38f;

template <typename T>
void WriteMember(const agl::UniformBlock& block, s32 member, const T& value) {
    nn::util::CopyMemory(block.GetMemberData(member), &value, sizeof(value));
}

void WriteMatrix(const agl::UniformBlock& block, s32 member, const MatrixRowMajor4x4f& matrix, s32 index = 0) {
    constexpr s32 kRows = 4;
    block.WriteMemberVectors(member, reinterpret_cast<const Float4*>(matrix.m), kRows, index * kRows);
}

/// 0 to 1; a value that is none stays it
f32 Clamp(f32 value) { return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value; }

void WriteStaticShadow(const SunShadowModule& module, const agl::UniformBlock& block, SunShadowViewValues& values) {
    const f32* pMin = module.staticShadowBoxMin;
    const f32* pMax = module.staticShadowBoxMax;
    const bool isEmpty = pMin[0] > pMax[0] || pMin[1] > pMax[1] || pMin[2] > pMax[2];
    const bool isOn = NN_UTIL_HAS_ANY(module.flags, SunShadowModuleFlag::StaticDepthShadow) && module.pParam->staticDepthShadow == 1 && !isEmpty;
    if (isOn) {
        values.staticMatrix = module.staticShadowDraw.texMatrix;
        values.staticValues[0] = module.esmExponent;
        values.staticValues[1] = module.staticShadowBias;
    }
    WriteMatrix(block, ViewBlockStaticMatrixMember, isOn ? values.staticMatrix : kNoMatrix);
    WriteMember(block, ViewBlockStaticShadowMember, values.staticValues);
}

void WriteMaskedShadows(const SunShadowModule& module, u32 view, const agl::UniformBlock& block, SunShadowViewValues& values) {
    constexpr u16 kLastSlot = SunShadowViewValues::MaskedCount;   // (the last one has no place in the values)
    const s32 count = static_cast<s32>(module.shadowEntryCount);
    for (s32 i = 0; i < count; ++i) {
        const ShadowEntry& entry = module.pShadowEntries[i];
        const ShadowEntryObject* pObject = entry.pObject;
        if (pObject == nullptr || static_cast<s32>(pObject->viewMask & 1u << (view & 31)) <= 0) continue;
        if (pObject->GetKind() != ShadowEntryObject::GetBoundKind() || pObject->textureSlot > kLastSlot) continue;
        const MatrixRowMajor4x4f& matrix = entry.pShadows[view < entry.shadowCount ? view : 0].pRecords[0].texMatrix;
        if (pObject->textureSlot < kLastSlot) values.masked[pObject->textureSlot] = matrix;
        WriteMatrix(block, ViewBlockMaskedMatrixMember, matrix, pObject->textureSlot);
    }
}

void WriteCascades(const SunShadowModule& module, const RmViewRecord& view, const agl::UniformBlock& block, SunShadowViewValues& values) {
    const DepthShadowParam& param = *module.pParam;
    const u32 slot = view.viewSlot;
    const bool isOn = param.createDepthShadow == 1 && param.depthShadow == 1 && (param.maskedLightShadowOnly & 1) == 0 && (module.viewEnable >> (slot & 31) & 1) != 0;
    const SunShadow& shadow = module.GetShadow(slot);

    for (f32& split : values.splits) split = kNoSplit;
    values.splits[0] = 0.0f;
    for (s32 k = 0; k < SunShadowViewValues::CascadeCount; ++k) {
        MatrixRowMajor4x4f& matrix = values.cascades[k];
        matrix = kNoMatrix;
        if (isOn && k < shadow.cascadeCount) {
            matrix = shadow.GetRecord(k).texMatrix;
            if (param.matrixViewCoordinate == 1) matrix = nn::util::MatrixMultiplyFusedWLast(matrix, view.pCameras->inverseView);
            values.splits[k] = shadow.pCascadeNear[k + 1] - ((module.overrideEnable & 1) != 0 ? module.splitOffset : 0.0f);
        }
        WriteMatrix(block, ViewBlockCascadeMatrixMember, matrix, k);
    }
    values.mapSize = {1.0f, 1.0f, 1.0f, 1.0f};
    if (isOn) {
        const f32 width = static_cast<f32>(static_cast<s32>(shadow.target.mapWidth)), height = static_cast<f32>(static_cast<s32>(shadow.target.mapHeight));
        values.mapSize = {width, height, 1.0f / width, 1.0f / height};
        values.texelOffset[0] = param.pcfOffset / width;
        values.texelOffset[1] = param.pcfOffset / height;
    }
    WriteMember(block, ViewBlockShadowMember, values);
    WriteMember(block, ViewBlockCascadeSplitMember, values.splits);
    WriteMember(block, ViewBlockCascadeOffsetMember, values.texelOffset);
}

void WriteProjectionShadows(const SunShadowModule& module, const RmViewRecord& view, const agl::UniformBlock& block) {
    constexpr s32 kMaxShadows = 2;
    MatrixRowMajor4x3f matrices[kMaxShadows] = {MatrixRowMajor4x3f::Identity(), MatrixRowMajor4x3f::Identity()};
    f32 weights[kMaxShadows] = {1.0f, 1.0f};
    for (s32 i = 0; i < module.projectionShadowCount && i < kMaxShadows; ++i) {
        const ProjectionShadow& shadow = module.pProjectionShadows[i];
        if (shadow.enabled != 1) continue;
        weights[i] = Clamp(shadow.density.ref()) * Clamp(shadow.weight);
        MatrixRowMajor4x4f matrix = shadow.worldToTexture;
        if (module.pParam->projectionViewCoordinate == 1) matrix = nn::util::MatrixMultiplyFusedWLast(matrix, view.pCameras[view.cameraIndex].inverseView);
        constexpr s32 kSourceRows[] = {0, 1, 3};   // (the third is w)
        for (s32 row = 0; row < 3; ++row) nn::util::CopyMemory(matrices[i].m[row], matrix.m[kSourceRows[row]], sizeof(Float4));
    }
    WriteViewProjectionTextures(block, matrices[0], matrices[1], weights[0], weights[1]);
}

}  // namespace

void SunShadowModule::WriteViewBlock(RmViewRecord& view) {
    const agl::UniformBlock& block = view.pCameras->viewBlock;
    SunShadowViewValues values;
    WriteStaticShadow(*this, block, values);
    WriteMaskedShadows(*this, view.viewSlot, block, values);
    WriteCascades(*this, view, block, values);
    WriteProjectionShadows(*this, view, block);
}

}  // namespace gsys
