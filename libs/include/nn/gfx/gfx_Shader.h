#pragma once

#include <cstddef>

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/types.h"
#include "nn/util/util_BinaryFormat.h"

namespace nn::gfx {

class Shader;
class Device;
class MemoryPool;
struct ResShaderProgram;

/// What gfx_shader_initialize keeps of a shader compiled from source (0x190 bytes, the game's heap): the code's own pool
/// and memory, the compiler's output, and each stage's NVN shader data
struct OnlineCompiledShader {
    /// An NVNshaderData: a stage's code address and control section
    struct StageData {
        u64 codeAddress;
        const void* pControl;
    };

    u8 nvnMemoryPool[0x100];         // +0x000: the NVNmemoryPool of the code
    void* pMemory;                   // +0x100: the code's memory (heap_malloc)
    void* pAlignedMemory;            // +0x108: its first page
    void* pOutput;                   // +0x110: the compiler's output, copied (heap_malloc)
    StageData stages[6];             // +0x118
    s32 stageCount;                  // +0x178
    u8 reserved17c[4];
    u64 scratchMemory;               // +0x180: the stages' largest scratch memory (their section's +0xe8)
    const void* pComputeSection;     // +0x188: the output's section of kind 3
};
static_assert(NN_OFFSETOF(OnlineCompiledShader, pMemory) == 0x100);
static_assert(NN_OFFSETOF(OnlineCompiledShader, pOutput) == 0x110);
static_assert(NN_OFFSETOF(OnlineCompiledShader, stages) == 0x118);
static_assert(NN_OFFSETOF(OnlineCompiledShader, stageCount) == 0x178);
static_assert(NN_OFFSETOF(OnlineCompiledShader, pComputeSection) == 0x188);
static_assert(sizeof(OnlineCompiledShader) == 0x190);

/// gfx_shader_initialize: 0 made, 1 a code type it cannot make, 3 NVN or the compiler refused it (the game's, with its
/// compiler; the host claims its pool)
GUEST_CALL(gfx_shader_initialize) s32 InitializeShader(Shader* pShader, const Device* pDevice, const ResShaderProgram* pProgram);
/// gfx_shader_finalize: the NVN program and what a compile kept, ended
GUEST_REPLACE(gfx_shader_finalize) void FinalizeShader(Shader* pShader, const Device* pDevice);

/// nn::gfx's NVN shader (0xe0 bytes, in a shader file's program, ResShaderProgram::pShader)
class Shader {
public:
    static constexpr u8 Flag_Separation = 1u << 0;
    /// m_StageBits of a shader that holds the stage-6 code's shader data in place of an NVN program
    static constexpr u32 StageBits_ShaderData = 0x100;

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
    const void* m_pProgram = nullptr;          // +0x08: m_NvnProgram, or (StageBits_ShaderData) its three words
    u8 m_NvnProgram[0xc0] = {};                // +0x10: the NVNprogram
    const void* m_pReflection = nullptr;       // +0xd0: the program's reflection (ResShaderProgram +0x78)
    OnlineCompiledShader* m_pOnlineCompiled = nullptr;   // +0xd8: a shader compiled from source

    friend struct ShaderLayoutAssert;
    friend s32 InitializeShader(Shader* pShader, const Device* pDevice, const ResShaderProgram* pProgram);
    friend void FinalizeShader(Shader* pShader, const Device* pDevice);
};
static_assert(sizeof(Shader) == 0xe0);

/// A stage's code in a shader file
struct ResShaderCode {
    u64 codeAddress = 0;                // +0x00: the code's GPU address (gfx_shader_binary_pool_init sets it)
    const void* pControl = nullptr;     // +0x08: the control section
    const u8* pCode = nullptr;          // +0x10: the code in the file
    u32 codeSize = 0;                   // +0x18
    u32 reserved1c = 0;
    const void* pDecomposed = nullptr;  // +0x20: the code's parts, which a separable program's initialize joins
    u32 scratchMemoryRecommended = 0;   // +0x28
    u32 scratchMemoryPerWarp = 0;       // +0x2c
    u64 unk30 = 0;                      // +0x30: a separable program's third word of the stage
};
static_assert(NN_OFFSETOF(ResShaderCode, codeSize) == 0x18);
static_assert(NN_OFFSETOF(ResShaderCode, scratchMemoryRecommended) == 0x28);
static_assert(NN_OFFSETOF(ResShaderCode, unk30) == 0x30);

struct ResShaderProgram {
    static constexpr u8 Flag_Separation = 1u << 0;
    static constexpr u8 Flag_Decomposed = 1u << 1;   // the stages' code in parts (ResShaderCode::pDecomposed)

    u8 flags = 0;                       // +0x00
    u8 codeType = 0;                    // +0x01: 0 binary, 1 intermediate, 2 source
    u8 reserved02 = 0;
    u8 stage6Kind = 0;                  // +0x03: the stage-6 code's NVN stage, through nn::gfx's table
    u8 reserved04[4] = {};
    ResShaderCode* pCodes[9]{};         // +0x08: the stages' codes
    u8 reserved50[0x18] = {};
    Shader* pShader = nullptr;          // +0x68
    u8 reserved70[8] = {};
    const void* pReflection = nullptr;  // +0x78
};
static_assert(NN_OFFSETOF(ResShaderProgram, pReflection) == 0x78);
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
    u8 reserved10[4] = {};
    u8 unk14 = 0;                       // +0x14: cleared by Initialize
    u8 reserved15[7] = {};
    s32 variationCount = 0;
    ResShaderVariation* pVariations = nullptr;
    ResShaderMemoryPoolData* pMemoryPoolData = nullptr;   // +0x28

    /// gfx_shader_binary_pool_init: the code's pool, the file's own (flags 0x64, a host pool) without one given, and each
    /// binary program's stages' code addresses in it (offset: where the container lies in the given pool)
    GUEST_REPLACE(gfx_shader_binary_pool_init) void Initialize(const Device* pDevice, MemoryPool* pMemoryPool,
                                                               std::ptrdiff_t offset, std::size_t size);
    void Initialize(const Device* pDevice) { Initialize(pDevice, nullptr, 0, 0); }
    void InitializeInRole(const Device* pDevice, MemoryPool* pMemoryPool, std::ptrdiff_t offset, std::size_t size);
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
