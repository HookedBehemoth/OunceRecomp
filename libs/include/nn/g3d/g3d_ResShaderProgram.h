#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_BinaryFormat.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_ResDic.h"

// A shader program file (bfsha): its shading models, each with a program for every choice of its options that is used
namespace nn::g3d {

struct ResShaderArchive;
struct ResShaderProgram;
struct ResShadingModelData;

/// ResShaderOption::flags
enum class ResShaderOptionFlag : u8 {
    None = 0,
    Uniform = 1u << 0,   // the choice goes to the option block's key, not the program's
};
NN_UTIL_ENUM_FLAGS(ResShaderOptionFlag)

/// An option of a shading model: its choices and where the choice lies in a program's key
struct ResShaderOption {
    u8 reserved00[8] = {};                         // +0x00
    const nn::util::ResDic* pChoices = nullptr;    // +0x08: the choices' texts
    u8 reserved10[0x0a] = {};                      // +0x10
    u16 defaultChoice = 0;                         // +0x1a
    u8 reserved1c[2] = {};                         // +0x1c
    ResShaderOptionFlag flags = ResShaderOptionFlag::None;   // +0x1e
    u8 keyOffset = 0;                              // +0x1f: a dynamic option's: the static key's words
    u32 mask = 0;                                  // +0x20
    u8 keyIndex = 0;                               // +0x24
    u8 shift = 0;                                  // +0x25
    u8 reserved26[2] = {};                         // +0x26

    /// The choice's bits in a dynamic key (f_814f20b0)
    void WriteDynamicKey(u32* pKey, s32 choice) const;
};
static_assert(sizeof(ResShaderOption) == 0x28);
static_assert(NN_OFFSETOF(ResShaderOption, defaultChoice) == 0x1a);
static_assert(NN_OFFSETOF(ResShaderOption, flags) == 0x1e);
static_assert(NN_OFFSETOF(ResShaderOption, mask) == 0x20);
static_assert(NN_OFFSETOF(ResShaderOption, shift) == 0x25);

/// A vertex attribute of a shading model; its name is the dictionary's
struct ResShaderAttribute {
    static constexpr u8 NoLocation = 0xff;
    u8 index = 0;             // +0x00
    u8 location = NoLocation; // +0x01: in the vertex stage
};
static_assert(sizeof(ResShaderAttribute) == 0x02);

/// The programs of one static key: their dynamic keys, sorted, in the shading model's key table
struct ResProgramRange {
    const u32* pBegin = nullptr;   // +0x00: the first program's dynamic key
    const u32* pEnd = nullptr;     // +0x08
};

/// What a shader program file's programs share: its options and keys, the names of their blocks, where each stage's slots lie
struct ResShadingModelData {
    static constexpr u8 NoColumn = 0xff;
    static constexpr s32 NoProgram = -1;

    u8 reserved00[8] = {};                                 // +0x00
    const ResShaderOption* pStaticOptions = nullptr;       // +0x08
    const nn::util::ResDic* pStaticOptionDic = nullptr;    // +0x10
    const ResShaderOption* pDynamicOptions = nullptr;      // +0x18
    const nn::util::ResDic* pDynamicOptionDic = nullptr;   // +0x20: null without dynamic options
    const ResShaderAttribute* pAttributes = nullptr;       // +0x28
    const nn::util::ResDic* pAttributeDic = nullptr;       // +0x30
    u8 reserved38[8] = {};                                 // +0x38
    const nn::util::ResDic* pSamplerDic = nullptr;         // +0x40
    u8 reserved48[0x18] = {};                              // +0x48
    const nn::util::ResDic* pUniformBlockDic = nullptr;    // +0x60
    u8 reserved68[0x10] = {};                              // +0x68
    const nn::util::ResDic* pStorageBlockDic = nullptr;    // +0x78
    u8 reserved80[8] = {};                                 // +0x80
    ResShaderProgram* pPrograms = nullptr;                 // +0x88
    const u32* pKeyTable = nullptr;                        // +0x90: a static and a dynamic key per program
    ResShaderArchive* pArchive = nullptr;                  // +0x98
    u8 reserveda0[8] = {};                                 // +0xa0
    nn::util::BinaryFileHeader* pShaderFile = nullptr;     // +0xa8: the file (bnsh) of its programs' code
    nn::os::MutexType* pMutex = nullptr;                   // +0xb0: held while a program is made; null: none
    const u8* pStageColumns = nullptr;                     // +0xb8: a stage's column in a block's row, or NoColumn
    u8 stageCount = 0;                                     // +0xc0
    u8 reservedc1[7] = {};                                 // +0xc1
    void* pUserPtr = nullptr;                              // +0xc8: gsys's: the programs as they are drawn (DrawProgramTable), or null
    u8 reservedd0[0x16] = {};                              // +0xd0
    u16 dynamicOptionCount = 0;                            // +0xe6
    u16 programCount = 0;                                  // +0xe8
    u8 staticKeyLength = 0;                                // +0xea: in words
    u8 dynamicKeyLength = 0;                               // +0xeb
    u8 attributeCount = 0;                                 // +0xec
    u8 samplerCount = 0;                                   // +0xed
    u8 reservedee[0x0b] = {};                              // +0xee
    u8 ownStageColumns[6] = {};                            // +0xf9: for pStageColumns, in a file that has none
    u8 rowSize = 0;                                        // +0xff: the slots of a block

    /// The program with the dynamic key among those of a static key, or NoProgram
    GUEST_REPLACE() s32 FindProgram(const ResProgramRange& range, const u32* pDynamicKey) const;
    /// A key no program has, so that the next look-up is made
    GUEST_REPLACE() void WriteInvalidDynamicKey(u32* pDynamicKey) const;

    /// A program made the first time it is chosen (the game's callback of the archive, f_814f26c0): its code, else its
    /// intermediate code, else its source. (An archive of another graphics API's programs has their slots filled in after
    /// that, by name: none of the game's has)
    static void SetupProgram(const nn::gfx::Device* pDevice, ResShadingModelData* pModel, s32 index);
};
static_assert(sizeof(ResShadingModelData) == 0x100);
static_assert(NN_OFFSETOF(ResShadingModelData, pDynamicOptions) == 0x18);
static_assert(NN_OFFSETOF(ResShadingModelData, pAttributes) == 0x28);
static_assert(NN_OFFSETOF(ResShadingModelData, pSamplerDic) == 0x40);
static_assert(NN_OFFSETOF(ResShadingModelData, pUniformBlockDic) == 0x60);
static_assert(NN_OFFSETOF(ResShadingModelData, pStorageBlockDic) == 0x78);
static_assert(NN_OFFSETOF(ResShadingModelData, pUserPtr) == 0xc8);
static_assert(NN_OFFSETOF(ResShadingModelData, pPrograms) == 0x88);
static_assert(NN_OFFSETOF(ResShadingModelData, pShaderFile) == 0xa8);
static_assert(NN_OFFSETOF(ResShadingModelData, pStageColumns) == 0xb8);
static_assert(NN_OFFSETOF(ResShadingModelData, dynamicOptionCount) == 0xe6);
static_assert(NN_OFFSETOF(ResShadingModelData, attributeCount) == 0xec);
static_assert(NN_OFFSETOF(ResShadingModelData, ownStageColumns) == 0xf9);
static_assert(NN_OFFSETOF(ResShadingModelData, rowSize) == 0xff);

/// ResShaderProgram::flags
enum class ResShaderProgramFlag : u16 {
    None = 0,
    NotMade = 1u << 0,        // made when it is first chosen
    Made = 1u << 1,
    Binary = 1u << 2,         // ... of which code
    Source = 1u << 3,
    Intermediate = 1u << 4,
};
NN_UTIL_ENUM_FLAGS(ResShaderProgramFlag)

/// A program of a shader file
struct ResShaderProgram {
    const u32* pSamplerSlots = nullptr;            // +0x00: a row of slots per sampler, -1 for none
    u8 reserved08[8] = {};                         // +0x08
    const u32* pUniformBlockSlots = nullptr;       // +0x10: ... per block
    const u32* pStorageBlockSlots = nullptr;       // +0x18
    const nn::gfx::ResShaderVariation* pVariation = nullptr;   // +0x20: its code
    ResShadingModelData* pModel = nullptr;         // +0x28
    u32 attributeBits = 0;                         // +0x30: the shading model's attributes that it reads
    ResShaderProgramFlag flags = ResShaderProgramFlag::None;   // +0x34
    u8 reserved36[0x40 - 0x36] = {};               // +0x36

    /// A location (agl::LocationWord): the mesh stages' slots in a mesh program (f_801803a0, f_801805a0)
    u32 FindSamplerLocation(const char* pName, u32 length) const;
    u32 FindUniformBlockLocation(const char* pName, u32 length) const;
    u32 FindStorageBlockLocation(const char* pName, u32 length) const;
    /// What it was made of its code; null: it is not made (f_80444a90)
    const nn::gfx::Shader* GetShader() const;
    /// Makes it unless it is made (f_814f1f50)
    void Update(const nn::gfx::Device* pDevice);
    /// Whether its code can be made a program here: made and ended again (f_814f14c0)
    bool TryBinary(const nn::gfx::Device* pDevice);
};
static_assert(sizeof(ResShaderProgram) == 0x40);
static_assert(NN_OFFSETOF(ResShaderProgram, pVariation) == 0x20);
static_assert(NN_OFFSETOF(ResShaderProgram, pModel) == 0x28);
static_assert(NN_OFFSETOF(ResShaderProgram, flags) == 0x34);

/// ResShaderArchive::flags
enum class ResShaderArchiveFlag : u16 {
    None = 0,
    HasBinary = 1u << 1,
    BinaryUsable = 1u << 3,   // the programs' code is this device's
    Setup = 1u << 7,
};
NN_UTIL_ENUM_FLAGS(ResShaderArchiveFlag)

/// The shading models of a shader program file (nn::g3d's name)
struct ResShaderArchive {
    const nn::util::ResString* pName = nullptr;    // +0x00
    u8 reserved08[8] = {};                         // +0x08
    ResShadingModelData* pModels = nullptr;        // +0x10
    u8 reserved18[0x10] = {};                      // +0x18
    /// +0x28: what makes a program; null until Setup. Only ResShaderProgram::Update calls it
    void (*pSetupProgram)(const nn::gfx::Device* pDevice, ResShadingModelData* pModel, s32 index) = nullptr;
    nn::os::MutexType* pMutexes = nullptr;         // +0x30: one per shading model, or null
    u8 reserved38[8] = {};                         // +0x38
    u16 modelCount = 0;                            // +0x40
    ResShaderArchiveFlag flags = ResShaderArchiveFlag::None;   // +0x42

    /// The code's pools made, every program marked to be made when it is chosen; pMutexes: room for one per shading model
    GUEST_REPLACE() void Setup(const nn::gfx::Device* pDevice, nn::os::MutexType* pMutexes);
};
static_assert(NN_OFFSETOF(ResShaderArchive, pModels) == 0x10);
static_assert(NN_OFFSETOF(ResShaderArchive, pSetupProgram) == 0x28);
static_assert(NN_OFFSETOF(ResShaderArchive, pMutexes) == 0x30);
static_assert(NN_OFFSETOF(ResShaderArchive, modelCount) == 0x40);
static_assert(NN_OFFSETOF(ResShaderArchive, flags) == 0x42);

/// A shading model with a static key: the programs its options leave (as far as the look-up of a program reads it)
struct ShadingModelObj {
    const ResShadingModelData* pModel = nullptr;   // +0x00
    u8 reserved08[0x18] = {};                      // +0x08
    ResProgramRange range;                         // +0x20
};
static_assert(NN_OFFSETOF(ShadingModelObj, range) == 0x20);

/// The program that dynamic options choose
struct ShaderSelector {
    const ShadingModelObj* pModelObj = nullptr;    // +0x00
    u32* pDynamicKey = nullptr;                    // +0x08: the choices asked for
    u32* pUniformKey = nullptr;                    // +0x10: ... of the options that go to the option block
    u32* pProgramKey = nullptr;                    // +0x18: those of pProgram
    ResShaderProgram* pProgram = nullptr;          // +0x20: null: none has the choices

    /// The program of the choices, made if it is not; false when none has them
    GUEST_REPLACE() bool UpdateProgram(const nn::gfx::Device* pDevice);
    GUEST_REPLACE() void WriteDynamicKey(s32 option, s32 choice);
    /// Every option's default choice
    GUEST_REPLACE() void ResetDynamicKey();
};
static_assert(sizeof(ShaderSelector) == 0x28);

}  // namespace nn::g3d
