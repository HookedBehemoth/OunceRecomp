#pragma once

#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/types.h"
#include "nn/util/util_BinaryFormat.h"

namespace nn::gfx {

class Shader {
public:
    static constexpr u8 Flag_Separation = 1u << 0;

    bool IsInitialized() const { return m_State != 0; }
    const void* GetProgram() const { return m_pProgram; }
    u32 GetStageBits() const { return m_StageBits; }
    bool IsSeparationEnabled() const { return (m_Flags & Flag_Separation) != 0; }

    void SetProgram(const void* pProgram, u32 stageBits, bool separationEnabled = false) {
        m_pProgram = pProgram;
        m_StageBits = stageBits;
        m_Flags = separationEnabled ? static_cast<u8>(m_Flags | Flag_Separation)
                                    : static_cast<u8>(m_Flags & ~Flag_Separation);
    }

private:
    u8 m_State = 0;                            // +0x00
    u8 m_Flags = 0;                            // +0x01
    [[maybe_unused]] u8 m_Reserved02[2] = {};  // +0x02
    u32 m_StageBits = 0;                       // +0x04
    const void* m_pProgram = nullptr;          // +0x08

    friend struct ShaderLayoutAssert;
};
static_assert(sizeof(Shader) == 0x10);

struct ResShaderProgram {
    u8 reserved00[0x68] = {};
    Shader* pShader = nullptr;
};
static_assert(NN_OFFSETOF(ResShaderProgram, pShader) == 0x68);

struct ResShaderVariation {
    ResShaderProgram* pPrograms[3]{};
    u8 reserved18[0x40 - 0x18] = {};
};
static_assert(sizeof(ResShaderVariation) == 0x40);

struct ResShaderContainer : nn::util::BinaryBlockHeader {
    u8 reserved10[0x0c] = {};
    s32 variationCount = 0;
    ResShaderVariation* pVariations = nullptr;
};
static_assert(NN_OFFSETOF(ResShaderContainer, variationCount) == 0x1c);
static_assert(NN_OFFSETOF(ResShaderContainer, pVariations) == 0x20);

struct ResShaderFile {
    nn::util::BinaryFileHeader header{};

    ResShaderContainer* GetContainer() { return static_cast<ResShaderContainer*>(header.GetFirstBlock()); }
    const ResShaderContainer* GetContainer() const {
        return static_cast<const ResShaderContainer*>(header.GetFirstBlock());
    }
};

struct ShaderLayoutAssert {
    static_assert(NN_OFFSETOF(Shader, m_Flags) == 0x01);
    static_assert(NN_OFFSETOF(Shader, m_StageBits) == 0x04);
    static_assert(NN_OFFSETOF(Shader, m_pProgram) == 0x08);
};

/// A resource's slot in a shader's stage (f_812c4fa0), from its reflection: kind 0 an input, 1 an output, 2 a
/// sampler, 3 a constant buffer, 4 a storage buffer, 5 to 8 images and others. -1: none
s32 FindInterfaceSlot(const Shader* pShader, ShaderStage stage, s32 kind, const char* pName);
/// A compute shader's work group size (f_812c5600)
void GetWorkGroupSize(const Shader* pShader, s32* pX, s32* pY, s32* pZ);

class ShaderProgram {
public:
    static bool Init(void* pNativeProgram, const void* pDevice) {
        return GetResourceBackend().ProgramInit(pNativeProgram, pDevice);
    }
    static void Finalize(void* pNativeProgram) { GetResourceBackend().ProgramFinalize(pNativeProgram); }
    static bool SetShaders(void* pNativeProgram, s32 count, const void* pShaders) {
        return GetResourceBackend().ProgramSetShaders(pNativeProgram, count, pShaders);
    }
};

}  // namespace nn::gfx
