#include "nn/g3d/g3d_ResShaderParam.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_Trigonometric.h"

namespace nn::g3d {

namespace {

/// A plain parameter's value into the uniform block: a vector as is, a matrix row by row, each row padded to a
/// Float4.
void CopyPlainParam(ResShaderParam::Type type, void* pDst, const void* pSrc) {
    // Vectors: (type & 3) + 1 components; matrices Float<rows>x<columns>: (type & 3) + 1 columns.
    const usize rowBytes = sizeof(f32) * ((type & 3u) + 1u);
    if (type <= ResShaderParam::Type_Float4) {
        nn::util::CopyMemory(pDst, pSrc, rowBytes);
        return;
    }
    if (type > ResShaderParam::Type_Float4x4 + 1) return;

    const u32 rowCount = ((type - ResShaderParam::Type_Float2x2) >> 2) + 2;
    auto* pDstRows = static_cast<nn::util::Float4*>(pDst);
    const auto* pSrcBytes = static_cast<const u8*>(pSrc);
    for (u32 row = 0; row < rowCount; ++row) {
        nn::util::CopyMemory(&pDstRows[row], pSrcBytes + row * rowBytes, rowBytes);
    }
}

}  // namespace

u32 ResShaderParam::ConvertSrt2dCallback(void* pDst, const void* pSrc, const ResShaderParam*, const void*) {
    const auto* pSrt = static_cast<const Srt2d*>(pSrc);
    auto* pOut = static_cast<f32*>(pDst);

    f32 s = 0.0f;
    f32 c = 0.0f;
    nn::util::SinCosSample(&s, &c, pSrt->rotate);

    pOut[0] = pSrt->scale.x * c;
    pOut[1] = pSrt->scale.x * s;
    pOut[2] = -(pSrt->scale.y * s);
    pOut[3] = pSrt->scale.y * c;
    pOut[4] = pSrt->translation.x;
    pOut[5] = pSrt->translation.y;
    return sizeof(f32) * 6;
}

u32 ResShaderParam::ConvertSrt3dCallback(void* pDst, const void* pSrc, const ResShaderParam*, const void*) {
    const auto* pSrt = static_cast<const Srt3d*>(pSrc);

    f32 sx = 0.0f, cx = 0.0f;
    f32 sy = 0.0f, cy = 0.0f;
    f32 sz = 0.0f, cz = 0.0f;
    nn::util::SinCosEst(&sx, &cx, pSrt->rotate.x);
    nn::util::SinCosEst(&sy, &cy, pSrt->rotate.y);
    nn::util::SinCosEst(&sz, &cz, pSrt->rotate.z);

    const f32 c0x = cz * cy * pSrt->scale.x;
    const f32 c0y = sz * cy * pSrt->scale.x;
    const f32 c0z = -sy * pSrt->scale.x;

    const f32 c1x = (sy * cz * sx - sz * cx) * pSrt->scale.y;
    const f32 c1y = (sy * sz * sx + cz * cx) * pSrt->scale.y;
    const f32 c1z = (cy * sx) * pSrt->scale.y;

    const f32 c2x = (sy * cz * cx + sz * sx) * pSrt->scale.z;
    const f32 c2y = (sy * sz * cx - cz * sx) * pSrt->scale.z;
    const f32 c2z = (cy * cx) * pSrt->scale.z;

    const nn::util::MatrixRowMajor4x3f mtx = {{
        {c0x, c1x, c2x, pSrt->translation.x},
        {c0y, c1y, c2y, pSrt->translation.y},
        {c0z, c1z, c2z, pSrt->translation.z},
    }};
    nn::util::CopyMemory(pDst, &mtx, sizeof(mtx));
    return sizeof(mtx);
}

u32 ResShaderParam::ConvertTexSrtMayaCallback(void* pDst, const void* pSrc, const ResShaderParam*, const void*) {
    const auto* pSrt = static_cast<const TexSrt*>(pSrc);
    auto* pOut = static_cast<f32*>(pDst);

    f32 s = 0.0f;
    f32 c = 0.0f;
    nn::util::SinCosSample(&s, &c, pSrt->rotate);

    const f32 p = 0.5f * s - 0.5f;
    const f32 q = -0.5f * c;

    pOut[0] = pSrt->scale.x * c;
    pOut[1] = -(pSrt->scale.y * s);
    pOut[2] = pSrt->scale.x * s;
    pOut[3] = pSrt->scale.y * c;
    pOut[4] = pSrt->scale.x * (q - p - pSrt->translation.x);
    pOut[5] = pSrt->scale.y * (q + p + pSrt->translation.y) + 1.0f;
    return sizeof(f32) * 6;
}

u32 ResShaderParam::ConvertTexSrtMaxCallback(void* pDst, const void* pSrc, const ResShaderParam*, const void*) {
    const auto* pSrt = static_cast<const TexSrt*>(pSrc);
    auto* pOut = static_cast<f32*>(pDst);

    f32 s = 0.0f;
    f32 c = 0.0f;
    nn::util::SinCosSample(&s, &c, pSrt->rotate);

    const f32 sxc = pSrt->scale.x * c;
    const f32 sxs = pSrt->scale.x * s;
    const f32 syc = pSrt->scale.y * c;
    const f32 sys = pSrt->scale.y * s;

    const f32 txh = pSrt->translation.x + 0.5f;
    const f32 tyh = pSrt->translation.y - 0.5f;

    pOut[0] = sxc;
    pOut[1] = -sys;
    pOut[2] = sxs;
    pOut[3] = syc;
    pOut[4] = sxs * tyh - sxc * txh + 0.5f;
    pOut[5] = syc * tyh + sys * txh + 0.5f;
    return sizeof(f32) * 6;
}

u32 ResShaderParam::ConvertTexSrtSoftimageCallback(void* pDst, const void* pSrc, const ResShaderParam*, const void*) {
    const auto* pSrt = static_cast<const TexSrt*>(pSrc);
    auto* pOut = static_cast<f32*>(pDst);

    f32 s = 0.0f;
    f32 c = 0.0f;
    nn::util::SinCosSample(&s, &c, pSrt->rotate);

    const f32 sxc = pSrt->scale.x * c;
    const f32 sxs = pSrt->scale.x * s;
    const f32 syc = pSrt->scale.y * c;
    const f32 sys = pSrt->scale.y * s;

    pOut[0] = sxc;
    pOut[1] = sys;
    pOut[2] = -sxs;
    pOut[3] = syc;
    pOut[4] = sxs - sxc * pSrt->translation.x - sxs * pSrt->translation.y;
    pOut[5] = -syc - sys * pSrt->translation.x + syc * pSrt->translation.y + 1.0f;
    return sizeof(f32) * 6;
}

u32 ResShaderParam::ConvertTexSrtCallback(void* pDst, const void* pSrc, const ResShaderParam* pParam, const void* pUserPtr) {
    const auto* pSrt = static_cast<const TexSrt*>(pSrc);
    switch (pSrt->mode) {
    case TexSrt::Mode_Maya:
        return ConvertTexSrtMayaCallback(pDst, pSrc, pParam, pUserPtr);
    case TexSrt::Mode_Max:
        return ConvertTexSrtMaxCallback(pDst, pSrc, pParam, pUserPtr);
    case TexSrt::Mode_Softimage:
        return ConvertTexSrtSoftimageCallback(pDst, pSrc, pParam, pUserPtr);
    }
    return 0;
}

void ResShaderParam::InstallDefaultConverter() {
    switch (m_Type) {
    case Type_Srt2d:
        m_pConvertCallback = &ConvertSrt2dCallback;
        break;
    case Type_Srt3d:
        m_pConvertCallback = &ConvertSrt3dCallback;
        break;
    case Type_TexSrt:
        m_pConvertCallback = &ConvertTexSrtCallback;
        break;
    default:
        m_pConvertCallback = nullptr;
        break;
    }
}

u32 ResShaderParam::Convert(void* pDst, const void* pSrc, const void* pUserPtr) const {
    if (m_pConvertCallback) {
        return m_pConvertCallback(pDst, pSrc, this, pUserPtr);
    }
    CopyPlainParam(m_Type, pDst, pSrc);
    return 0;
}

}  // namespace nn::g3d
