#include "nn/util/util_Matrix.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_System.h"

#include <cmath>

// The particle's emitter matrix (f_81291390), by the renderer's EmitterFollowType. Its own translation unit: the vfx
// tests that link vfx_ParticleSort.cpp or vfx_Renderer.cpp define CalcParticleMatrix as a stand-in.
namespace nn::vfx {
namespace {

constexpr f32 DegreeToRadian = 0.017453292f;
constexpr f32 Pi = 3.1415927f;
constexpr f32 HalfPi = 1.5707964f;
constexpr f32 TwoPi = 6.2831855f;
constexpr f32 InvTwoPi = 0.15915494f;

// The polynomials of nn::util's vector sine and cosine (the tables g_84ca2be8 / g_84ca2bf0 point at), the highest
// power first: sin r = r (1 - s4 r^2 + s3 r^4 - s2 r^6 + s1 r^8 - s0 r^10), cos r = 1 - c4 r^2 + ... - c0 r^10
constexpr f32 SinCoefficients[5] = {2.47284309e-08f, 2.7582978e-06f, 0.000198422887f, 0.00833334588f, 0.166666672f};
constexpr f32 CosCoefficients[5] = {2.62119528e-07f, 2.47702974e-05f, 0.00138885865f, 0.0416666567f, 0.5f};

// The engine's vector sine and cosine (by lane): the angle brought into [-pi, pi] (to the nearest turn, ties to
// even), then into [-pi/2, pi/2] (the cosine's sign flipped)
void SinCosEst(f32* pOutSin, f32* pOutCos, f32 radian) {
    f32 r = radian - TwoPi * std::nearbyint(radian * InvTwoPi);
    f32 cosSign = 1.0f;
    if (r > HalfPi) {
        r = Pi - r;
        cosSign = -1.0f;
    } else if (r < -HalfPi) {
        r = -Pi - r;
        cosSign = -1.0f;
    }
    const f32 r2 = r * r;

    f32 s = SinCoefficients[1] - r2 * SinCoefficients[0];
    s = r2 * s - SinCoefficients[2];
    s = r2 * s + SinCoefficients[3];
    s = r2 * s - SinCoefficients[4];
    s = r2 * s + 1.0f;
    *pOutSin = r * s;

    f32 c = CosCoefficients[1] - r2 * CosCoefficients[0];
    c = r2 * c - CosCoefficients[2];
    c = r2 * c + CosCoefficients[3];
    c = r2 * c - CosCoefficients[4];
    c = r2 * c + 1.0f;
    *pOutCos = cosSign * c;
}

// The emitter's matrix in its set: the scale, then the rotation about x, y and z (degrees), then the translation
nn::util::MatrixColumnMajor4x3f CalcEmitterMatrix(const Emitter* pEmitter, const EmitterSet* pEmitterSet) {
    const nn::util::Float3& scale = pEmitter->GetScale();
    const nn::util::Float3 rotate = pEmitter->CalcRotate();
    const nn::util::Float3 translate = pEmitter->CalcTranslate();

    f32 sinX, cosX, sinY, cosY, sinZ, cosZ;
    SinCosEst(&sinX, &cosX, rotate.x * DegreeToRadian);
    SinCosEst(&sinY, &cosY, rotate.y * DegreeToRadian);
    SinCosEst(&sinZ, &cosZ, rotate.z * DegreeToRadian);

    nn::util::MatrixColumnMajor4x3f local;
    local.c[0] = {cosY * cosZ * scale.x, cosY * sinZ * scale.x, -sinY * scale.x, 0.0f};
    local.c[1] = {(sinY * cosZ * sinX - sinZ * cosX) * scale.y, (sinY * sinZ * sinX + cosZ * cosX) * scale.y,
                  cosY * sinX * scale.y, 0.0f};
    local.c[2] = {(sinY * cosZ * cosX + sinZ * sinX) * scale.z, (sinY * sinZ * cosX - cosZ * sinX) * scale.z,
                  cosY * cosX * scale.z, 0.0f};
    local.c[3] = {translate.x, translate.y, translate.z, 0.0f};

    nn::util::MatrixColumnMajor4x3f matrix;
    nn::util::MatrixMultiply(&matrix, pEmitterSet->GetMatrix(), local);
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
