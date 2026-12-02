#include "nn/util/util_Matrix.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_System.h"

// The particle's emitter matrix (f_81291390), by the renderer's EmitterFollowType. Its own translation unit: the vfx
// tests that link vfx_ParticleSort.cpp or vfx_Renderer.cpp define CalcParticleMatrix as a stand-in.
namespace nn::vfx {
namespace {

// The emitter's matrix in its set
nn::util::MatrixColumnMajor4x3f CalcEmitterMatrix(const Emitter* pEmitter, const EmitterSet* pEmitterSet) {
    nn::util::MatrixColumnMajor4x3f matrix;
    nn::util::MatrixMultiply(&matrix, pEmitterSet->GetMatrix(), pEmitter->CalcLocalMatrix());
    return matrix;
}

const nn::util::Float4& GetAttributeRow(const u8* pRecord, const ParticleAttributeRef& attr) {
    return *reinterpret_cast<const nn::util::Float4*>(pRecord + attr.offset);
}

}  // namespace

nn::util::MatrixColumnMajor4x3f ParticleRenderer::CalcParticleMatrix(RenderInfo& info, s32 particle) {
    const Emitter* pEmitter = info.pEmitter;
    nn::util::MatrixColumnMajor4x3f matrix;
    const s32 followType = *m_pFollowType;
    if (followType == EmitterFollowType_All) return CalcEmitterMatrix(pEmitter, info.pEmitterSet);

    // the emitter matrix the particle kept (its attribute rows; their w the translation)
    const auto* pAttributes = static_cast<const ParticleAttributeBuffer*>(info.pEmitterField1f8);
    const u8* pRecord = pAttributes->pData + pAttributes->stride * static_cast<s64>(particle);
    const nn::util::Float4& row0 = GetAttributeRow(pRecord, pEmitter->GetEmitterMatrixRow0Attribute());
    const nn::util::Float4& row1 = GetAttributeRow(pRecord, pEmitter->GetEmitterMatrixRow1Attribute());
    const nn::util::Float4& row2 = GetAttributeRow(pRecord, pEmitter->GetEmitterMatrixRow2Attribute());
    nn::util::MatrixRowMajor4x3f kept;
    if (followType == EmitterFollowType_PosOnly) {
        // the kept axes at the emitter's position now
        nn::util::Float3 position;
        nn::util::VectorTransform(&position, pEmitter->CalcTranslate(), info.pEmitterSet->GetMatrix());
        kept = {{{row0.x, row0.y, row0.z, position.x},
                 {row1.x, row1.y, row1.z, position.y},
                 {row2.x, row2.y, row2.z, position.z}}};
    } else if (followType == EmitterFollowType_None) {
        kept = {{{row0.x, row0.y, row0.z, row0.w},
                 {row1.x, row1.y, row1.z, row1.w},
                 {row2.x, row2.y, row2.z, row2.w}}};
    } else {
        nn::util::MatrixIdentity(&matrix);
        return matrix;
    }
    nn::util::MatrixConvert(&matrix, kept);
    return matrix;
}

}  // namespace nn::vfx
