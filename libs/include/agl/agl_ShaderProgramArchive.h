#pragma once

#include "agl/agl_Draw.h"
#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_Buffer.h"

namespace sead {
class Heap;
}

namespace agl {

/// ResBinaryShaderArchiveData::flags
enum class ShaderArchiveFlag : u32 {
    None = 0,
    Swapped = 1u << 0,   // its words are in the host's order
    Relocated = 1u << 1,   // its stage records' reflection lists are pointers
    NamesInBody = 1u << 2,   // the reflection's names are offsets from the body
};
NN_UTIL_ENUM_FLAGS(ShaderArchiveFlag)

/// A binary shader archive (a .sharcb file) as the engine keeps it in memory. Past the head, at +0x150, its body: the
/// stage records' table at programsOffset (a u32 offset of the program list from the table, the record count, the
/// records from +8, each starting with its size), the program list (the count at +4, the programs from +8: size,
/// variation data size, kind bits, first stage record, then the variation data), the code at codeOffset from the file
struct ResBinaryShaderArchiveData {
    static constexpr u64 BodyOffset = 0x150;

    u8 reserved00[0x0c];
    ShaderArchiveFlag flags;                 // +0x0c: Flag_*
    u8 reserved10[4];
    u32 programsOffset;        // +0x14: the stage records' table, from the body
    u32 codeSize;              // +0x18
    u32 codeOffset;            // +0x1c: from the file
    NvnMemoryPoolObject nvnMemoryPool;   // +0x20: the code's pool (its buffer address 0: not made yet)
    NvnBufferObject nvnBuffer;           // +0x120: a buffer over the code

    u8* GetBody() { return reinterpret_cast<u8*>(this) + BodyOffset; }
    u8* GetTable() { return GetBody() + programsOffset; }
};
static_assert(NN_OFFSETOF(ResBinaryShaderArchiveData, flags) == 0x0c);
static_assert(NN_OFFSETOF(ResBinaryShaderArchiveData, codeOffset) == 0x1c);
static_assert(NN_OFFSETOF(ResBinaryShaderArchiveData, nvnBuffer) == 0x120);
static_assert(sizeof(ResBinaryShaderArchiveData) == ResBinaryShaderArchiveData::BodyOffset);

class ResBinaryShaderArchive {
public:
    /// shader_sharcb_load: the code's pool (flags 0x62, a host pool) and buffer made on the first set-up, the file's
    /// words put in the host's order once, and its stage records' reflection lists made pointers (on the first set-up
    /// only when resolvePointers says so); true
    GUEST_REPLACE(shader_sharcb_load) bool SetUp(bool resolvePointers);

private:
    bool SetUpInRole(bool resolvePointers);

public:

    ResBinaryShaderArchiveData* pData = nullptr;
};
static_assert(sizeof(ResBinaryShaderArchive) == 8);

/// agl's shader program archive: a program (agl::ShaderProgram) for each of the binary archive's programs
class ShaderProgramArchive {
public:
    static constexpr u32 CreateFlag_Bit2 = 1u << 2;   // m_Flags bit 0
    static constexpr u32 CreateFlag_Bit3 = 1u << 3;   // m_Flags bit 2

    /// sharcb_programs_build: the binary archive set up, its programs made from the heap (null: the thread's current
    /// heap), each program's variations built and given their kind, stage records and code address; the source archive
    /// set up too when agl's source compile is on; then every program and variation marked to be made and resolved
    GUEST_REPLACE(sharcb_programs_build) void CreateWithOption(ResBinaryShaderArchiveData* pBinary, void* pSource,
                                                               u32 flags, sead::Heap* pHeap);
    /// sharcb_programs_destroy (the destructors' body): with a source archive, its lists given back
    /// (shader_archive_source_programs_free, the two plain lists freed, shader_archive_source_records_free) and the
    /// archive forgotten; each program destroyed, the last first, and their memory freed; the binary archive's code
    /// buffer and pool finalized and the archive forgotten; +0x44 cleared
    GUEST_REPLACE(sharcb_programs_destroy) void Destroy();
    /// The index of the program of the name, -1: none (shader_program_find_by_name)
    GUEST_REPLACE(shader_program_find_by_name) s32 FindProgram(const char* const* ppName) const;
    /// The program of the name, null: none
    const ShaderProgram* GetProgram(const char* const* ppName) const {
        const s32 index = FindProgram(ppName);
        return index >= 0 && static_cast<u32>(index) < programCount ? &pPrograms[index] : nullptr;
    }

    u8 reserved00[0x20];
    ResBinaryShaderArchive binary;   // +0x20
    void* pSource;                   // +0x28: the source archive (sharcb_source_archive_setup)
    u32 programCount;                // +0x30
    u8 reserved34[4];
    ShaderProgram* pPrograms;        // +0x38: programCount, 0x170 each
    u32 variationCount;              // +0x40: the programs' own and their variations', added up
    u16 unk44;                       // +0x44
    u16 flags;                       // +0x46
    sead::Buffer<u8> sourcePrograms;   // +0x48: the source archive's 0x340-byte objects
    sead::Buffer<u8> sourceRecords;    // +0x58: its 0x58-byte objects
    sead::Buffer<u8> sourceList68;     // +0x68
    sead::Buffer<u8> sourceList78;     // +0x78
};
static_assert(NN_OFFSETOF(ShaderProgramArchive, binary) == 0x20);
static_assert(NN_OFFSETOF(ShaderProgramArchive, programCount) == 0x30);
static_assert(NN_OFFSETOF(ShaderProgramArchive, pPrograms) == 0x38);
static_assert(NN_OFFSETOF(ShaderProgramArchive, variationCount) == 0x40);
static_assert(NN_OFFSETOF(ShaderProgramArchive, flags) == 0x46);
static_assert(NN_OFFSETOF(ShaderProgramArchive, sourcePrograms) == 0x48);
static_assert(sizeof(ShaderProgramArchive) == 0x88);

// ---- the game's ----

/// (keep, words, bytes): each 32-bit word through agl's byte-order function (the table's identity or swap, by keep's
/// low bit)
GUEST_CALL(sharcb_words_swap) void SwapArchiveWords(u32 keep, void* pWords, u64 size);
/// A list of the archive (*ppList): its 8-byte head and each record's first 0x10 bytes swapped
GUEST_CALL(sharcb_list_swap) void SwapArchiveList(u8* const* ppList, u32 keep);
GUEST_CALL(sharcb_list_swap_b) void SwapArchiveListKeepNone(u8* const* ppList);
GUEST_CALL(sharcb_list_swap_c) void SwapArchiveSubList(u8* const* ppList, u32 keep);
/// A stage record's reflection lists made pointers, their names from pNames (null: the record)
GUEST_CALL(sharcb_stage_relocate) void RelocateStageRecord(u8* const* ppRecord, u8* pNames);
/// A program's variations (its holder at +8) from its variation data
GUEST_CALL(shader_program_variations_build) void BuildProgramVariations(ShaderProgram* pProgram, const u8** ppData,
                                                                        const u8* pEnd, sead::Heap* pHeap);
/// A list of the source archive's 0x340-byte objects given back: each destroyed (its virtual +0), the last first, the
/// memory freed and the list emptied
GUEST_CALL(shader_archive_source_programs_free) void FreeSourcePrograms(sead::Buffer<u8>* pList);
/// The same for a list of its 0x58-byte objects
GUEST_CALL(shader_archive_source_records_free) void FreeSourceRecords(sead::Buffer<u8>* pList);
GUEST_CALL(sharcb_source_archive_setup) void SetUpSourceArchive(ShaderProgramArchive* pArchive, void* pSource,
                                                                sead::Heap* pHeap);

}  // namespace agl
