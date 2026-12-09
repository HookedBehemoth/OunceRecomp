#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace nn::g3d {

struct Srt2d {
    nn::util::Float2 scale;
    f32 rotate;
    nn::util::Float2 translation;
};
static_assert(sizeof(Srt2d) == 0x14);

struct Srt3d {
    nn::util::Float3 scale;
    nn::util::Float3 rotate;
    nn::util::Float3 translation;
};
static_assert(sizeof(Srt3d) == 0x24);

struct TexSrt {
    enum Mode : u32 {
        Mode_Maya = 0,
        Mode_Max = 1,
        Mode_Softimage = 2,
    };

    Mode mode;
    nn::util::Float2 scale;
    f32 rotate;
    nn::util::Float2 translation;
};
static_assert(sizeof(TexSrt) == 0x18);

class ResShaderParam {
public:
    enum Type : u8 {
        Type_Bool = 0x00,
        Type_Bool2 = 0x01,
        Type_Bool3 = 0x02,
        Type_Bool4 = 0x03,
        Type_Int = 0x04,
        Type_Int2 = 0x05,
        Type_Int3 = 0x06,
        Type_Int4 = 0x07,
        Type_Uint = 0x08,
        Type_Uint2 = 0x09,
        Type_Uint3 = 0x0a,
        Type_Uint4 = 0x0b,
        Type_Float = 0x0c,
        Type_Float2 = 0x0d,
        Type_Float3 = 0x0e,
        Type_Float4 = 0x0f,
        Type_Float2x2 = 0x10,
        Type_Float2x3 = 0x11,
        Type_Float2x4 = 0x12,
        Type_Float3x2 = 0x14,
        Type_Float3x3 = 0x15,
        Type_Float3x4 = 0x16,
        Type_Float4x2 = 0x18,
        Type_Float4x3 = 0x19,
        Type_Float4x4 = 0x1a,
        Type_Srt2d = 0x1c,
        Type_Srt3d = 0x1d,
        Type_TexSrt = 0x1e,   // the last with a converter: the engine's table has 0x1c..0x1e and its walk no upper bound
    };

    using ConvertCallback = u32 (*)(void* pDst, const void* pSrc, const ResShaderParam* pParam, const void* pUserPtr);

    static u32 ConvertSrt2dCallback(void* pDst, const void* pSrc, const ResShaderParam* pParam, const void* pUserPtr);
    static u32 ConvertSrt3dCallback(void* pDst, const void* pSrc, const ResShaderParam* pParam, const void* pUserPtr);
    static u32 ConvertTexSrtCallback(void* pDst, const void* pSrc, const ResShaderParam* pParam, const void* pUserPtr);
    static u32 ConvertTexSrtMayaCallback(void* pDst, const void* pSrc, const ResShaderParam* pParam, const void* pUserPtr);
    static u32 ConvertTexSrtMaxCallback(void* pDst, const void* pSrc, const ResShaderParam* pParam, const void* pUserPtr);
    static u32 ConvertTexSrtSoftimageCallback(void* pDst, const void* pSrc, const ResShaderParam* pParam, const void* pUserPtr);

    Type GetType() const { return m_Type; }
    u16 GetOffset() const { return m_Offset; }
    ConvertCallback GetConvertCallback() const { return m_pConvertCallback; }

    void SetType(Type type) { m_Type = type; }
    void SetOffset(u16 offset) { m_Offset = offset; }
    void SetConvertCallback(ConvertCallback pCallback) { m_pConvertCallback = pCallback; }

    void InstallDefaultConverter();
    u32 Convert(void* pDst, const void* pSrc, const void* pUserPtr = nullptr) const;

private:
    ConvertCallback m_pConvertCallback = nullptr;    // +0x00
    const char* m_pName = nullptr;                   // +0x08
    u16 m_Offset = 0;                                // +0x10
    Type m_Type = Type_Float;                        // +0x12
    u8 m_Pad13[5] = {};                              // +0x13

    friend struct ResShaderParamLayoutAssert;
};
static_assert(sizeof(ResShaderParam) == 0x18);

struct ResShaderParamLayoutAssert {
    static_assert(NN_OFFSETOF(ResShaderParam, m_pConvertCallback) == 0x00);
    static_assert(NN_OFFSETOF(ResShaderParam, m_Offset) == 0x10);
    static_assert(NN_OFFSETOF(ResShaderParam, m_Type) == 0x12);
};

}  // namespace nn::g3d
