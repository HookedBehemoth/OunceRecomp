#pragma once

#include <cstddef>

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/os/os_Mutex.h"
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
    NvnMemoryPoolObject nvnMemoryPool;   // +0x000: the NVNmemoryPool of the code
    void* pMemory;                   // +0x100: the code's memory (heap_malloc)
    void* pAlignedMemory;            // +0x108: its first page
    void* pOutput;                   // +0x110: the compiler's output, copied (heap_malloc)
    NvnShaderData stages[6];         // +0x118: each stage's code address and control section
    s32 stageCount;                  // +0x178
    u8 reserved17c[4];
    u64 scratchMemory;               // +0x180: the stages' largest scratch memory (their section's +0x40)
    const void* pReflectionSection;  // +0x188: the output's section of kind 3, the reflection (FindInterfaceSlot)
};
static_assert(NN_OFFSETOF(OnlineCompiledShader, pMemory) == 0x100);
static_assert(NN_OFFSETOF(OnlineCompiledShader, pOutput) == 0x110);
static_assert(NN_OFFSETOF(OnlineCompiledShader, stages) == 0x118);
static_assert(NN_OFFSETOF(OnlineCompiledShader, stageCount) == 0x178);
static_assert(NN_OFFSETOF(OnlineCompiledShader, pReflectionSection) == 0x188);
static_assert(sizeof(OnlineCompiledShader) == 0x190);

/// gfx_shader_initialize: the program's NVN program (or, with a stage-6 code, its shader data) of its binary code, or
/// of its source through GLSLC. 0 made, 1 a code type it cannot make (intermediate), 3 NVN or the compiler refused it
GUEST_REPLACE(gfx_shader_initialize) s32 InitializeShader(Shader* pShader, const Device* pDevice, const ResShaderProgram* pProgram);
/// gfx_shader_finalize: the NVN program and what a compile kept, ended
GUEST_REPLACE(gfx_shader_finalize) void FinalizeShader(Shader* pShader, const Device* pDevice);

/// nn::gfx's NVN shader (0xe0 bytes, in a shader file's program, ResShaderProgram::pShader)
class Shader {
public:
    static constexpr u8 Flag_Separation = 1u << 0;
    /// m_StageBits of a shader that holds the stage-6 code's shader data in place of an NVN program
    static constexpr u32 StageBits_ShaderData = 0x100;

    bool IsInitialized() const { return m_State != 0; }
    const NvnProgramObject* GetProgram() const { return m_pProgram; }
    u32 GetStageBits() const { return m_StageBits; }
    bool IsSeparationEnabled() const { return (m_Flags & Flag_Separation) != 0; }

    void SetProgram(const NvnProgramObject* pProgram, u32 stageBits, bool separationEnabled = false) {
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
    const NvnProgramObject* m_pProgram = nullptr;   // +0x08: m_NvnProgram, or (StageBits_ShaderData) its three words
    NvnObjectStorage<NvnProgramObject, 0xc0> m_NvnProgram = {};   // +0x10
    const void* m_pReflection = nullptr;       // +0xd0: the program's reflection (ResShaderProgram +0x78)
    OnlineCompiledShader* m_pOnlineCompiled = nullptr;   // +0xd8: a shader compiled from source

    friend struct ShaderLayoutAssert;
    friend s32 InitializeShader(Shader* pShader, const Device* pDevice, const ResShaderProgram* pProgram);
    friend struct ShaderBuilder;   // (gfx_shader_initialize's steps)
    friend void FinalizeShader(Shader* pShader, const Device* pDevice);
};
static_assert(sizeof(Shader) == 0xe0);

/// A stage's code in a shader file (a source program's: +0x00 the source's length as a word, +0x08 the source)
struct ResShaderCode {
    u64 codeAddress = 0;                // +0x00: the code's GPU address (gfx_shader_binary_pool_init sets it)
    const void* pControl = nullptr;     // +0x08: the control section
    const u8* pCode = nullptr;          // +0x10: the code in the file
    u32 codeSize = 0;                   // +0x18
    u32 reserved1c = 0;
    const void* pDecomposed = nullptr;  // +0x20: the code's parts (ResShaderDecomposedCode), which initialize joins
    u32 scratchMemoryRecommended = 0;   // +0x28
    u32 scratchMemoryPerWarp = 0;       // +0x2c
    u64 unk30 = 0;                      // +0x30: a separable program's third word of the stage
};
static_assert(NN_OFFSETOF(ResShaderCode, codeSize) == 0x18);
static_assert(NN_OFFSETOF(ResShaderCode, scratchMemoryRecommended) == 0x28);
static_assert(NN_OFFSETOF(ResShaderCode, unk30) == 0x30);

/// A stage code's control section in parts (ResShaderCode::pDecomposed): gfx_shader_initialize copies them together
/// into the control section, each at its offset in the header part's words
struct ResShaderDecomposedCode {
    const u8* pHeader = nullptr;   // +0x00: copied first, its word +0x14 bytes
    const void* pParts[5]{};       // +0x08..+0x28: each where the header's words say (ShaderPartPlaces)
};
static_assert(sizeof(ResShaderDecomposedCode) == 0x30);

struct ResShaderProgram {
    static constexpr u8 Flag_Separation = 1u << 0;
    static constexpr u8 Flag_Decomposed = 1u << 1;   // the stages' code in parts (ResShaderCode::pDecomposed)

    static constexpr u8 CodeType_Binary = 0;
    static constexpr u8 CodeType_Intermediate = 1;
    static constexpr u8 CodeType_Source = 2;

    u8 flags = 0;                       // +0x00
    u8 codeType = 0;                    // +0x01: 0 binary, 1 intermediate, 2 source
    u8 reserved02 = 0;
    u8 stage6Kind = 0;                  // +0x03: a compiled stage-6 code's kind for GLSLC, through nn::gfx's table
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

namespace detail {

// GLSLC, NVN's online shader compiler, as gfx_shader_initialize drives it for a program of source code. The game takes
// its procs from the executable's imports, which the retail executable leaves null (its GOT words are 0 in the image)

/// GLSLC's version (its getVersion's result)
struct GlslcVersion {
    u32 apiMajor;
    u32 apiMinor;
    u32 gpuCodeMajor;   // +0x08
    u32 gpuCodeMinor;   // +0x0c
    u32 reserved10[9];
};
static_assert(sizeof(GlslcVersion) == 0x34);

/// GLSLC's options (its getDefaultOptions' result), as far as gfx_shader_initialize writes them
struct GlslcOptions {
    u64 unk00;                       // cleared after the defaults
    u64 flags;                       // +0x08
    u8 reserved10[0x18];
    u64 unk28;                       // cleared
    u32 unk30;                       // cleared
    u8 reserved34[0x24];
    u64 unk58;                       // cleared
    u32 unk60;                       // cleared
    u8 reserved64[0x3c];
    s32 unkA0;                       // +0xa0: the device's integer 0x7d
    u8 reservedA4[0xc];
};
static_assert(NN_OFFSETOF(GlslcOptions, unk28) == 0x28);
static_assert(NN_OFFSETOF(GlslcOptions, unk58) == 0x58);
static_assert(NN_OFFSETOF(GlslcOptions, unkA0) == 0xa0);
static_assert(sizeof(GlslcOptions) == 0xb0);

/// GLSLC's input: each stage's source and NVN stage
struct GlslcInput {
    const char* const* ppSources;    // +0x00
    const u32* pStages;              // +0x08: NVN stages
    u32 count;                       // +0x10
    u8 reserved14[0x1c];
    const u32* pStage6Kind;          // +0x30: a stage-6 code's kind, else null
    u8 reserved38[8];
    u64 unk40;                       // cleared
    u8 reserved48[0x18];
};
static_assert(NN_OFFSETOF(GlslcInput, pStage6Kind) == 0x30);
static_assert(sizeof(GlslcInput) == 0x60);

/// A compile's status (only the bytes gfx_shader_initialize reads)
struct GlslcCompilationStatus {
    u8 reserved00[0xc];
    u8 success;                      // +0x0c
    u8 allocationError;              // +0x0d
};

/// A section of GLSLC's output, 0x98 bytes from the output's +0xa8: kind 0 a stage's GPU code, 3 the reflection
struct GlslcSection {
    static constexpr u32 Type_GpuCode = 0;
    static constexpr u32 Type_Reflection = 3;

    u32 size;
    u32 dataOffset;                  // +0x04: the section's data, from the output's start
    u32 type;                        // +0x08
    u8 reserved0c[0x24];
    u32 controlOffset;               // +0x30: a GPU code's control section, from the data
    u32 codeOffset;                  // +0x34: its code, from the data
    u32 codeSize;                    // +0x38
    u32 reserved3c;
    u32 scratchMemory;               // +0x40
    u8 reserved44[0x54];
};
static_assert(NN_OFFSETOF(GlslcSection, controlOffset) == 0x30);
static_assert(NN_OFFSETOF(GlslcSection, scratchMemory) == 0x40);
static_assert(sizeof(GlslcSection) == 0x98);

/// GLSLC's output (only the words gfx_shader_initialize reads): its size, its sections
struct GlslcOutput {
    u8 reserved00[0x5c];
    u32 size;                        // +0x5c: of the whole output
    u8 reserved60[4];
    s32 sectionCount;                // +0x64
    u8 reserved68[0x40];
    GlslcSection sections[1];        // +0xa8
};
static_assert(NN_OFFSETOF(GlslcOutput, sectionCount) == 0x64);
static_assert(NN_OFFSETOF(GlslcOutput, sections) == 0xa8);

/// What a compile left: its status and output
struct GlslcResults {
    const GlslcCompilationStatus* pStatus;
    const GlslcOutput* pOutput;
};

/// GLSLC's compile object (0x150 bytes)
struct GlslcCompileObject {
    static constexpr s32 InitStatus_Success = 1;

    const GlslcResults* pLastResults;   // +0x000
    u8 reserved08[0x10];
    GlslcOptions options;               // +0x018
    GlslcInput input;                   // +0x0c8
    s32 initStatus;                     // +0x128
    u8 reserved12c[0x24];
};
static_assert(NN_OFFSETOF(GlslcCompileObject, options) == 0x18);
static_assert(NN_OFFSETOF(GlslcCompileObject, input) == 0xc8);
static_assert(NN_OFFSETOF(GlslcCompileObject, initStatus) == 0x128);
static_assert(sizeof(GlslcCompileObject) == 0x150);

/// nn::gfx's table of GLSLC's procs (gfx_glslc_procs_get's guarded static)
struct GlslcProcs {
    engine::GuestCode unk00;            // (the table counts as loaded when it is set)
    engine::GuestCode unk08;
    engine::GuestCode initialize;       // +0x10: (compile object) -> success
    engine::GuestCode finalize;         // +0x18: (compile object)
    engine::GuestCode compile;          // +0x20: (compile object) -> success
    engine::GuestCode getVersion;       // +0x28: () -> GlslcVersion
    engine::GuestCode unk30;
    engine::GuestCode getDefaultOptions;   // +0x38: () -> GlslcOptions
};
static_assert(sizeof(GlslcProcs) == 0x40);

/// libc++'s std::string in the game's code: short, byte 0 is the length * 2 and the characters follow it; long, word 0
/// is the capacity | 1, word 1 the length, word 2 the characters
struct GameString {
    u64 capacity;
    u64 length;
    char* pData;

    bool IsLong() const { return (capacity & 1) != 0; }
    const char* CStr() const { return IsLong() ? pData : reinterpret_cast<const char*>(this) + 1; }
};
static_assert(sizeof(GameString) == 0x18);

GUEST_CALL(gfx_glslc_procs_get) GlslcProcs* GetGlslcProcs();
/// The table's procs from the executable's imports: whether all are set
GUEST_CALL(gfx_glslc_procs_load) bool LoadGlslcProcs(GlslcProcs* pProcs);
GUEST_CODE() u8 CallGlslc(engine::GuestCode code, GlslcCompileObject* pObject);
GUEST_CODE() void CallGlslcFinalize(engine::GuestCode code, GlslcCompileObject* pObject);
GUEST_CODE() GlslcVersion CallGlslcGetVersion(engine::GuestCode code);
GUEST_CODE() GlslcOptions CallGlslcGetDefaultOptions(engine::GuestCode code);
GUEST_CALL(std_string_assign) GameString* AssignString(GameString* pString, const char* pText, u64 length);

/// The compile's lock (a static nn::os::Mutex of gfx_shader_initialize's), its guard, and its destructor's code
/// (nn::os::FinalizeMutex's), which the first lock registers with std_cxa_atexit
__attribute__((weak)) extern os::MutexType s_ShaderCompileMutex;
__attribute__((weak)) extern u64 s_ShaderCompileMutexGuard;
__attribute__((weak)) extern const unsigned char s_ShaderCompileMutexFinalize[];

}  // namespace detail

/// A resource's slot in a shader's stage (f_812c4fa0), from its reflection: kind 0 an input, 1 an output, 2 a
/// sampler, 3 a constant buffer, 4 a storage buffer, 5 to 8 images and others. -1: none
s32 FindInterfaceSlot(const Shader* pShader, ShaderStage stage, s32 kind, const char* pName);
/// A compute shader's work group size (f_812c5600)
void GetWorkGroupSize(const Shader* pShader, s32* pX, s32* pY, s32* pZ);

class ShaderProgram {
public:
    static bool Init(NvnProgramObject* pNativeProgram, const Device* pDevice) {
        return GetResourceBackend().ProgramInit(pNativeProgram, pDevice);
    }
    static void Finalize(NvnProgramObject* pNativeProgram) { GetResourceBackend().ProgramFinalize(pNativeProgram); }
    static bool SetShaders(NvnProgramObject* pNativeProgram, s32 count, const NvnShaderData* pShaders) {
        return GetResourceBackend().ProgramSetShaders(pNativeProgram, count, pShaders);
    }
};

}  // namespace nn::gfx
