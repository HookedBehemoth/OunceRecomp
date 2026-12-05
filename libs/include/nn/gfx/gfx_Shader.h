#pragma once

#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/types.h"

namespace nn::gfx {

class Shader {
public:
    static constexpr u8 Flag_Separation = 1u << 0;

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
    [[maybe_unused]] u8 m_Reserved00 = 0;      // +0x00
    u8 m_Flags = 0;                            // +0x01
    [[maybe_unused]] u8 m_Reserved02[2] = {};  // +0x02
    u32 m_StageBits = 0;                       // +0x04
    const void* m_pProgram = nullptr;          // +0x08

    friend struct ShaderLayoutAssert;
};
static_assert(sizeof(Shader) == 0x10);

struct ShaderLayoutAssert {
    static_assert(NN_OFFSETOF(Shader, m_Flags) == 0x01);
    static_assert(NN_OFFSETOF(Shader, m_StageBits) == 0x04);
    static_assert(NN_OFFSETOF(Shader, m_pProgram) == 0x08);
};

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
