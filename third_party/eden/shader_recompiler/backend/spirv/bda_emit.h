// SPDX-FileCopyrightText: Copyright 2026 OunceRecomp contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// (fork, native-vk) Storage buffers read through device addresses. The addresses that the game keeps for its GPU memory are the
// device addresses of the pools' buffers (libs/src/vk/vk_memory.cpp). A stage's storage buffer is the address in the constant
// buffer word that Eden's storage buffer pass found for it, plus the offset the pass computed, which is relative to the
// address rounded down to min_ssbo_alignment (StorageOffset). A slot with nothing bound has address 0, and a read there gives 0
// as on the console: addresses below kNullEnd go to the null window, a sparse buffer with nothing bound, where loads read 0 and
// stores and atomics are dropped (residencyNonResidentStrict). Its address is pushed at NULL_WINDOW_PUSH_OFFSET.
//
// Kept apart from EmitContext so that tests/test_bda_emit.py can build these on a bare Sirit::Module and run spirv-val.
#include <cstdint>
#include <map>
#include <sirit/sirit.h>

namespace Shader::Backend::SPIRV::Bda {

using Sirit::Id;

constexpr std::uint32_t kNullEndShift = 30;
constexpr std::uint64_t kNullEnd = 1ULL << kNullEndShift;   // (no buffer lies below: address 0 and what a program adds to it)

/// Why a stage's storage buffers stay on descriptors (Info::bda_why, BdaStage in spirv_emit_context.cpp): one bit for each
/// condition the stage meets, so that a log names all of them. kWideAllowed: the ones RX_VK_DESC_HEAP_BDA=2 translates
enum Why : std::uint32_t {
    kWhyMeshFallback = 1u << 0,    // (the compute fallback's task and mesh stages, and its generated vertex stage)
    kWhyRenderArea = 1u << 1,      // (the render area's push block; =2: the null window's address in that block)
    kWhyRenderAreaScale = 1u << 2, // (and the rescaling words, which share its offsets)
    kWhyGlobalOff = 1u << 3,       // (global memory with RX_VK_BDA_GLOBAL=0)
    kWhyNativeBounds = 1u << 4,    // (Info::native_global_bounds: the candidates' search; =2: the accesses translated instead)
    kWhyMeshFirst = 1u << 5,       // (the task stage under RX_VK_MESH_FIRST: its own block)
    kWhyCasLoop = 1u << 6,         // (inc/dec, f32/f16x2/f32x2 atomics: CAS loops; =2: the loops on a device address)
    kWhyNoU32View = 1u << 7,       // (no constant buffer read as u32 words; =2: the view declared)
    kWhyTable = 1u << 8,           // (a storage table, count > 1: the global tables, c0+0x880; =2: no base, the accesses translated)
    kWhyMissLog = 1u << 9,         // (RX_VK_MISS_LOG's buffer at c0+0xff0)
    kWhyUnaligned = 1u << 10,      // (an address word not on a u32 boundary)
    kWhyUndeclared = 1u << 11,     // (its address in a constant buffer the stage does not declare)
    kWhyCaps = 1u << 12,           // (the device lacks int64/8/16-bit storage or descriptor aliasing)
};
constexpr std::uint32_t kWhyBits = 13;
// (fork, E6 fallbacks.md 3: the compute fallback's task and mesh stages too: their push block holds the fallback's addresses
// below the null window's address (MESH_FALLBACK_PUSH_END = NULL_WINDOW_PUSH_OFFSET), so a job thread can make their descriptors
// as a heap program's; the generated vertex stage has no storage buffers)
constexpr std::uint32_t kWideAllowed = kWhyRenderArea | kWhyNativeBounds | kWhyCasLoop | kWhyNoU32View | kWhyTable | kWhyMeshFallback;
inline const char* WhyName(std::uint32_t bit) {
    static const char* const names[kWhyBits] = {"mesh fallback", "render area",     "render area with rescaling",
                                                "global off",    "native bounds",   "mesh first",
                                                "CAS loop",      "no u32 cbuf view", "table (count > 1)",
                                                "miss log",      "unaligned word",  "cbuf not declared",
                                                "device caps"};
    return bit < kWhyBits ? names[bit] : "?";
}

/// The basic types the helpers use, as the module defines them
struct Types {
    Id u1, u32, u64, void_t;
};

/// Pointer types to a value of one type at a device address: a Block struct of the value (as glslang makes buffer
/// references; NVIDIA's compiler crashed on pointers to bare scalars, spirv_emit_context.cpp psb_load), and its member
struct PtrTypes {
    Id block{}, member{};
};

/// Made once a type (Sirit merges equal declarations: a second Block decoration of the same struct would be a duplicate)
class PtrCache {
public:
    PtrTypes Get(Sirit::Module& m, Id type) {
        auto it{cache.find(type.value)};
        if (it == cache.end()) {
            const Id block{m.TypeStruct(type)};
            m.Decorate(block, spv::Decoration::Block);
            m.MemberDecorate(block, 0, spv::Decoration::Offset, 0U);
            it = cache.emplace(type.value, PtrTypes{m.TypePointer(spv::StorageClass::PhysicalStorageBuffer, block),
                                                    m.TypePointer(spv::StorageClass::PhysicalStorageBuffer, type)})
                     .first;
        }
        return it->second;
    }

private:
    std::map<std::uint32_t, PtrTypes> cache;
};

/// The pointer to the `type` at device address `address`
inline Id PointerAt(Sirit::Module& m, const Types& t, PtrTypes p, Id address) {
    return m.OpAccessChain(p.member, m.OpConvertUToPtr(p.block, address), m.Constant(t.u32, 0U));
}

/// Where an access at `address` (u64) goes: there, rounded down to `alignment` (Eden's storage offsets are from the address so
/// rounded: StorageOffset), or for an address of nothing bound the null window, which begins at null_window
inline Id Resolve(Sirit::Module& m, const Types& t, Id null_window, Id address, std::uint64_t alignment) {
    // (address < kNullEnd, as a shift and a comparison of 32 bits: AMD has a 64-bit "less than" in the vector unit alone, at a sixteenth
    // of its rate, where these two are scalar for an address that is the same for all lanes: 3.5 % of the pixel shaders' time)
    const Id high{m.OpUConvert(t.u32, m.OpShiftRightLogical(t.u64, address, m.Constant(t.u32, kNullEndShift)))};
    const Id is_null{m.OpIEqual(t.u1, high, m.Constant(t.u32, 0U))};
    const Id at{m.OpSelect(t.u64, is_null, m.OpIAdd(t.u64, null_window, address), address)};
    return alignment == 1 ? at : m.OpBitwiseAnd(t.u64, at, m.Constant(t.u64, ~(alignment - 1)));
}

/// An address a stage computed from what it read (global memory): where the pools' addresses end (`pools_end`, a u64 in whole MB)
/// or past it no pool lies, and it is read as address 0 is, in the null window. Without this a read there loses the device on
/// NVIDIA (an MMU fault): the spider webs' vertex stage in the Deku Tree read 16 GiB past every pool in its light probe lookup
/// (program 927f31eddda79218; the driver named the address, 0x8dc800000 with the pools ending at 0x4ea000000)
inline Id GlobalAddress(Sirit::Module& m, const Types& t, Id address, Id pools_end) {
    constexpr std::uint32_t kShift = 20;   // (MB, compared as 32 bits: as Resolve's)
    const Id at_mb{m.OpUConvert(t.u32, m.OpShiftRightLogical(t.u64, address, m.Constant(t.u32, kShift)))};
    const Id end_mb{m.OpUConvert(t.u32, m.OpShiftRightLogical(t.u64, pools_end, m.Constant(t.u32, kShift)))};
    return m.OpSelect(t.u64, m.OpULessThan(t.u1, at_mb, end_mb), address, m.Constant(t.u64, std::uint64_t{0}));
}

/// One access: its pointer, and the alignment its loads and stores state (PhysicalStorageBuffer accesses must)
struct Access {
    Id pointer{};
    std::uint32_t align{};
    Id address{};   // (the u64 the pointer was made of: the CAS loops take it, DefineCasLoop)
};

/// The access of a `type` value at byte `offset` (u32) of the buffer whose device address is `base`
inline Access Make(Sirit::Module& m, const Types& t, PtrCache& ptrs, Id type, std::uint32_t align, Id base, Id offset) {
    const Id address{m.OpIAdd(t.u64, base, m.OpUConvert(t.u64, offset))};
    return {PointerAt(m, t, ptrs.Get(m, type), address), align, address};
}

inline Id Load(Sirit::Module& m, const Access& a, Id type) {
    return m.OpLoad(type, a.pointer, spv::MemoryAccessMask::Aligned, a.align);
}
inline void Store(Sirit::Module& m, const Access& a, Id value) {
    m.OpStore(a.pointer, value, spv::MemoryAccessMask::Aligned, a.align);
}

/// (RX_VK_DESC_HEAP_BDA=2) value_type f(u64 address, value_type b): Eden's storage CAS loop (spirv_emit_context.cpp CasLoop) on
/// the u32 word at a device address: the word read, op(word as value_type, b) compare-exchanged in until it holds or `max_tries`
/// attempts were made, the old value returned. `op` is value_type op(value_type, value_type) (CasFunction). The word holds a
/// u32, an f32 or f16x2 (bitcast), or an f32x2 packed as two halves (`packed_half`, needs GLSL.std.450). Defined before main
inline Id DefineCasLoop(Sirit::Module& m, const Types& t, PtrCache& ptrs, Id value_type, Id op, bool packed_half,
                        std::uint32_t max_tries) {
    const bool is_u32{value_type.value == t.u32.value};
    const Id zero{m.Constant(t.u32, 0U)};
    const Id scope{m.Constant(t.u32, static_cast<std::uint32_t>(spv::Scope::Device))};
    const Id fn{m.OpFunction(value_type, spv::FunctionControlMask::MaskNone, m.TypeFunction(value_type, t.u64, value_type))};
    const Id address{m.OpFunctionParameter(t.u64)};
    const Id op_b{m.OpFunctionParameter(value_type)};
    m.AddLabel();
    const Id fn_u32{m.TypePointer(spv::StorageClass::Function, t.u32)};
    // (the function's variables before any other instruction: the expected word, the attempts)
    const Id expected_var{m.AddLocalVariable(fn_u32, spv::StorageClass::Function)};
    const Id tries_var{m.AddLocalVariable(fn_u32, spv::StorageClass::Function)};
    m.OpStore(tries_var, zero);
    const Id word_pointer{PointerAt(m, t, ptrs.Get(m, t.u32), address)};
    m.OpStore(expected_var, m.OpLoad(t.u32, word_pointer, spv::MemoryAccessMask::Aligned, 4U));
    const Id loop_header{m.OpLabel()};
    const Id continue_block{m.OpLabel()};
    const Id merge_block{m.OpLabel()};
    m.OpBranch(loop_header);
    m.AddLabel(loop_header);
    m.OpLoopMerge(merge_block, continue_block, spv::LoopControlMask::MaskNone);
    m.OpBranch(continue_block);
    m.AddLabel(continue_block);
    const auto from_word{[&](Id word) {
        if (packed_half) {
            return m.OpUnpackHalf2x16(value_type, word);
        }
        return is_u32 ? word : m.OpBitcast(value_type, word);
    }};
    const Id expected{m.OpLoad(t.u32, expected_var)};
    const Id new_value{m.OpFunctionCall(value_type, op, from_word(expected), op_b)};
    const Id new_word{packed_half ? m.OpPackHalf2x16(t.u32, new_value) : is_u32 ? new_value : m.OpBitcast(t.u32, new_value)};
    const Id result{m.OpAtomicCompareExchange(t.u32, word_pointer, scope, zero, zero, new_word, expected)};
    m.OpStore(expected_var, result);
    const Id success{m.OpIEqual(t.u1, result, expected)};
    const Id tries{m.OpIAdd(t.u32, m.OpLoad(t.u32, tries_var), m.Constant(t.u32, 1U))};
    m.OpStore(tries_var, tries);
    const Id done{m.OpLogicalOr(t.u1, success, m.OpUGreaterThanEqual(t.u1, tries, m.Constant(t.u32, max_tries)))};
    m.OpBranchConditional(done, merge_block, loop_header);
    m.AddLabel(merge_block);
    m.OpReturnValue(from_word(result));
    m.OpFunctionEnd();
    return fn;
}

} // namespace Shader::Backend::SPIRV::Bda
