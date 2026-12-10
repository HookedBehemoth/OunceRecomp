#pragma once

#include <cstddef>

#include "engine/engine_Boundary.h"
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

class Device;
class MemoryPool;

/// A stage's code in a shader file
struct ResShaderCode {
    u8 reserved00[0x28] = {};
    u32 scratchMemoryRecommended = 0;   // +0x28
    u32 scratchMemoryPerWarp = 0;       // +0x2c
};

struct ResShaderProgram {
    u8 reserved00[0x08] = {};
    const ResShaderCode* pCodes[9]{};   // +0x08: the stages' codes
    u8 reserved50[0x18] = {};
    Shader* pShader = nullptr;
};
static_assert(NN_OFFSETOF(ResShaderProgram, pCodes) == 0x08);
static_assert(NN_OFFSETOF(ResShaderProgram, pShader) == 0x68);

struct ResShaderVariation {
    ResShaderProgram* pPrograms[3]{};
    u8 reserved18[0x40 - 0x18] = {};
};
static_assert(sizeof(ResShaderVariation) == 0x40);

/// The memory pool of a shader file's code
struct ResShaderMemoryPoolData {
    u8 info[0x20] = {};                         // the pool's info
    MemoryPool* pMemoryPool = nullptr;          // +0x20: the file's own pool
    u8 reserved28[8] = {};
    MemoryPool* pCurrentMemoryPool = nullptr;   // +0x30: the pool the code is in (the file's own, or one given)
};
static_assert(NN_OFFSETOF(ResShaderMemoryPoolData, pCurrentMemoryPool) == 0x30);

struct ResShaderContainer : nn::util::BinaryBlockHeader {
    u8 reserved10[0x0c] = {};
    s32 variationCount = 0;
    ResShaderVariation* pVariations = nullptr;
    ResShaderMemoryPoolData* pMemoryPoolData = nullptr;   // +0x28

    /// gfx_shader_binary_pool_init (the game's; the host claims the pool): the code's pool, the file's own without one
    /// given
    GUEST_CALL(gfx_shader_binary_pool_init) void Initialize(const Device* pDevice, MemoryPool* pMemoryPool,
                                                            std::ptrdiff_t offset, std::size_t size);
    void Initialize(const Device* pDevice) { Initialize(pDevice, nullptr, 0, 0); }
    /// f_812c4040: the file's own pool ended if the code is in it
    void Finalize(const Device* pDevice);
};
static_assert(NN_OFFSETOF(ResShaderContainer, variationCount) == 0x1c);
static_assert(NN_OFFSETOF(ResShaderContainer, pVariations) == 0x20);
static_assert(NN_OFFSETOF(ResShaderContainer, pMemoryPoolData) == 0x28);

struct ResShaderFile {
    nn::util::BinaryFileHeader header{};

    ResShaderContainer* GetContainer() { return static_cast<ResShaderContainer*>(header.GetFirstBlock()); }
    const ResShaderContainer* GetContainer() const {
        return static_cast<const ResShaderContainer*>(header.GetFirstBlock());
    }
    /// f_812bd190: the file, relocated if it was not
    static ResShaderFile* ResCast(ResShaderFile* pFile);
};

/// gfx_shader_initialize, gfx_shader_finalize: the game's nn::gfx Shader (with its compiler; the host claims its pool).
/// 0: made, 1 to 3: why not
GUEST_CALL(gfx_shader_initialize) s32 InitializeShader(Shader* pShader, const Device* pDevice,
                                                      const ResShaderProgram* pProgram);
GUEST_CALL(gfx_shader_finalize) void FinalizeShader(Shader* pShader, const Device* pDevice);

/// f_812c40a0 (nn::gfx's NvnGetMaxRecommendedScratchMemorySize): the scratch memory the files' first programs want,
/// in the device's granularity
u32 GetMaxRecommendedScratchMemorySize(const Device* pDevice, ResShaderFile* const* ppFiles, s32 count);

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
