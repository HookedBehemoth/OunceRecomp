#pragma once
// The calls of the game's functions that libs and hrhost declare with GUEST_CALL, and the patches they declare with
// GUEST_REPLACE, GUEST_HOOK and GUEST_WRAP (libs/include/engine/engine_Boundary.h). ounce tool boundary writes their code
// (guest_calls_<shard>.cpp in the build folder; docs/boundary.md): a call puts its arguments where AAPCS64 places them
// through a GuestCall, runs the lifted function, and reads the result where AAPCS64 returns it; a patch's entry reads its
// arguments from the game's call through a PatchEntry and writes its result there. The classification is the
// generator's (ounce/builder/src/boundary.rs); this only moves bytes

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <type_traits>
#include <utility>

#include "guest/hos_guest.h"
#include "guest/guest_CallCounts.h"

namespace hrhost {

/// a type the boundary copies as bytes (by value: in registers, on the stack, or a copy the caller makes)
template <typename T>
inline constexpr bool IsPlain = std::is_trivially_copyable_v<T> && std::is_trivially_destructible_v<T>;

namespace detail {
template <typename T>
T FromBytes(const void* pBytes) {
    struct Bytes { unsigned char b[sizeof(T)]; } bytes;
    std::memcpy(bytes.b, pBytes, sizeof(T));
    return std::bit_cast<T>(bytes);
}
/// a whole number, an enum, a bool or a pointer as a general register holds it: 4 bytes or fewer zero-extended from 32
/// bits (a smaller signed one sign-extended to 32 bits first)
template <typename T>
uint64_t ToWord(T value) {
    if constexpr (std::is_null_pointer_v<T>) return 0;
    else if constexpr (std::is_pointer_v<T>) return reinterpret_cast<uint64_t>(value);
    else if constexpr (std::is_enum_v<T>) return ToWord(static_cast<std::underlying_type_t<T>>(value));
    else if constexpr (sizeof(T) <= sizeof(uint32_t)) return static_cast<uint32_t>(value);
    else return static_cast<uint64_t>(value);
}
/// the same register read as a parameter of type T: a reference names the memory at its address, a bool is its lowest
/// bit, a narrower whole number the register's low bits (AAPCS64 leaves the bits above them undefined)
template <typename T>
T FromWord(uint64_t word) {
    if constexpr (std::is_reference_v<T>) return *reinterpret_cast<std::remove_reference_t<T>*>(word);
    else if constexpr (std::is_same_v<T, bool>) return (word & 1) != 0;
    else if constexpr (std::is_null_pointer_v<T>) return nullptr;
    else if constexpr (std::is_pointer_v<T>) return reinterpret_cast<T>(word);
    else if constexpr (std::is_enum_v<T>) return static_cast<T>(static_cast<std::underlying_type_t<T>>(word));
    else return static_cast<T>(word);
}
}  // namespace detail

/// the code pointer in the slot (a byte offset) of the object's vtable: the game's table, which the object holds first
inline uint64_t VirtualCode(const void* pObject, uint32_t slot) {
    uint64_t table, code;
    std::memcpy(&table, pObject, sizeof table);
    std::memcpy(&code, reinterpret_cast<const void*>(table + slot), sizeof code);
    return code;
}

/// One call: StackSize bytes of stack arguments (a multiple of 16)
template <uint32_t StackSize>
class GuestCall {
public:
    explicit GuestCall(const char* pLabel) : m_pLabel(pLabel) {}

    /// a whole number, an enum, a bool or a pointer in x<reg>
    template <typename T>
    void Whole(int reg, T value) {
        m_Args.x[reg] = detail::ToWord(value);
        m_Args.xs |= 1u << reg;
    }
    /// a float or a double in v<reg>
    template <typename T>
    void Fraction(int reg, T value) {
        static_assert(std::is_floating_point_v<T>);
        std::memcpy(m_Args.v[reg], &value, sizeof value);
        m_Args.vs |= 1u << reg;
    }
    /// a homogeneous aggregate: count members of elem bytes, one a register from v<reg>
    template <typename T>
    void Fractions(int reg, int count, size_t elem, const T& value) {
        const auto* pBytes = reinterpret_cast<const unsigned char*>(&value);
        for (int i = 0; i < count; i++) {
            std::memcpy(m_Args.v[reg + i], pBytes + i * elem, elem);
            m_Args.vs |= 1u << (reg + i);
        }
    }
    /// a composite of 16 bytes or fewer: its bytes in order in x<reg> and the next
    template <typename T>
    void Words(int reg, const T& value) {
        static_assert(sizeof(T) <= 16);
        uint64_t words[2] = {};
        std::memcpy(words, &value, sizeof value);
        for (size_t i = 0; i < (sizeof(T) + 7) / 8; i++) {
            m_Args.x[reg + i] = words[i];
            m_Args.xs |= 1u << (reg + i);
        }
    }
    /// an argument on the stack at offset: a whole number or a pointer as its register would hold it, anything else
    /// its bytes
    template <typename T>
    void Stack(uint32_t offset, const T& value) {
        static_assert(StackSize > 0);
        if constexpr (std::is_integral_v<T> || std::is_enum_v<T> || std::is_pointer_v<T>) {
            const uint64_t word = detail::ToWord(value);
            std::memcpy(m_Stack + offset, &word, sizeof word);
        } else {
            std::memcpy(m_Stack + offset, &value, sizeof value);
        }
    }

    /// runs the function; each call is counted (hr_host_spine_frame)
    void Run(void (*pCode)(GuestContext*)) {
        CountCall(CallKind::Function, m_pLabel, 0);
        hos_guest_call(m_pLabel, reinterpret_cast<uint64_t>(pCode), &m_Args, StackSize ? m_Stack : nullptr, StackSize, &m_Ret);
    }
    /// runs the code a virtual function's slot holds (VirtualCode), counted with it
    void RunCode(uint64_t code) {
        CountCall(CallKind::Virtual, m_pLabel, code);
        hos_guest_call(m_pLabel, code, &m_Args, StackSize ? m_Stack : nullptr, StackSize, &m_Ret);
    }

    /// the result in x0: a bool its lowest bit, as the game's callers test it
    template <typename T>
    T ResultWhole() const {
        if constexpr (std::is_reference_v<T>) return *reinterpret_cast<std::remove_reference_t<T>*>(m_Ret.x0);
        else if constexpr (std::is_same_v<T, bool>) return (m_Ret.x0 & 1) != 0;
        else if constexpr (std::is_pointer_v<T>) return reinterpret_cast<T>(m_Ret.x0);
        else if constexpr (std::is_enum_v<T>) return static_cast<T>(static_cast<std::underlying_type_t<T>>(m_Ret.x0));
        else return static_cast<T>(m_Ret.x0);
    }
    template <typename T>
    T ResultFraction() const {
        return detail::FromBytes<T>(m_Ret.v[0]);
    }
    template <typename T>
    T ResultFractions(int count, size_t elem) const {
        unsigned char bytes[sizeof(T)] = {};
        for (int i = 0; i < count; i++) std::memcpy(bytes + i * elem, m_Ret.v[i], elem);
        return detail::FromBytes<T>(bytes);
    }
    template <typename T>
    T ResultWords() const {
        const uint64_t words[2] = {m_Ret.x0, m_Ret.x1};
        return detail::FromBytes<T>(words);
    }

private:
    const char* m_pLabel;
    HosGuestArgs m_Args = {};
    HosGuestRet m_Ret = {};
    alignas(16) unsigned char m_Stack[StackSize ? StackSize : 1] = {};
};

/// A result larger than 16 bytes: the memory the caller gives in x8, which the callee fills
template <typename T>
class ResultMemory {
public:
    void* Get() { return m_Bytes; }
    T Take() const { return detail::FromBytes<T>(m_Bytes); }

private:
    alignas(T) unsigned char m_Bytes[sizeof(T)] = {};
};

/// debug.dlist (docs/dlist.md): a patch entry's body run with the patch's label on the thread's issuer stack, which the
/// generated entry (ounce/builder/src/boundary.rs) does only while a capture records (hos_issuer_armed, hos_guest.h).
/// Out of line and cold, so an entry off the capture is its body after one predicted-false test of a global
[[gnu::noinline, gnu::cold]] inline void Issued(const char* pLabel, void (*pBody)(GuestContext*), GuestContext* pContext) {
    const int depth = hos_issuer_push(pLabel);
    pBody(pContext);
    hos_issuer_pop(depth);
}

/// A patch's entry: the game's call of a function that libs replaces (GUEST_REPLACE) or runs before (GUEST_HOOK), its
/// arguments read from the call's context (and the guest's stack at its SP) and its result written there, where AAPCS64
/// puts them. Nothing else of the
/// context is written: the caller sees the registers PATCH_FUNC's adapter leaves (runtime/patch.h). The context's layout:
/// hos_guest.h HOS_CTX_X and HOS_CTX_V, which the runtime checks against its own
class PatchEntry {
public:
    explicit PatchEntry(GuestContext* pContext) : m_pBytes(reinterpret_cast<unsigned char*>(pContext)) {}

    /// x<reg> as a parameter of type T (a whole number, an enum, a bool, a pointer or a reference)
    template <typename T>
    T Whole(int reg) const {
        return detail::FromWord<T>(X(reg));
    }
    /// a float or a double from v<reg>
    template <typename T>
    T Fraction(int reg) const {
        return detail::FromBytes<T>(V(reg));
    }
    /// a homogeneous aggregate: count members of elem bytes, one a register from v<reg>
    template <typename T>
    T Fractions(int reg, int count, size_t elem) const {
        unsigned char bytes[sizeof(T)] = {};
        for (int i = 0; i < count; i++) std::memcpy(bytes + i * elem, V(reg + i), elem);
        return detail::FromBytes<T>(bytes);
    }
    /// a composite of 16 bytes or fewer: its bytes in order in x<reg> and the next
    template <typename T>
    T Words(int reg) const {
        static_assert(sizeof(T) <= 16);
        const uint64_t words[2] = {X(reg), sizeof(T) > 8 ? X(reg + 1) : 0};
        return detail::FromBytes<T>(words);
    }

    /// an argument on the guest's stack at offset from the call's SP (AAPCS64's stage C: the caller wrote it there, and
    /// the lift keeps SP in the context for a patch that takes one): a whole number, an enum, a bool, a pointer or a
    /// reference read as its register would hold it (an 8-byte slot, the bits above a narrower one undefined)
    template <typename T>
    T StackWhole(uint32_t offset) const {
        uint64_t word;
        std::memcpy(&word, reinterpret_cast<const void*>(X(31) + offset), sizeof word);
        return detail::FromWord<T>(word);
    }
    /// the same of anything else (a float, a composite of 16 bytes or fewer): its bytes there
    template <typename T>
    T StackBytes(uint32_t offset) const {
        return detail::FromBytes<T>(reinterpret_cast<const void*>(X(31) + offset));
    }

    /// the result in x0: a whole number of 4 bytes or fewer zero-extended from 32 bits (w0), a bool 0 or 1
    template <typename T>
    void SetWhole(T value) {
        const uint64_t word = detail::ToWord(value);
        std::memcpy(m_pBytes + HOS_CTX_X, &word, sizeof word);
    }
    /// the result in v0 (s0 or d0), the rest of the register zero
    template <typename T>
    void SetFraction(T value) {
        static_assert(std::is_floating_point_v<T>);
        std::memset(m_pBytes + HOS_CTX_V, 0, 16);
        std::memcpy(m_pBytes + HOS_CTX_V, &value, sizeof value);
    }
    /// a composite of 16 bytes or fewer: its bytes in x0 and, past 8 bytes, x1, the rest of the register zero (a
    /// GUEST_REPLACE's pair: the lift takes x1 as written too)
    template <typename T>
    void SetWords(const T& value) {
        static_assert(sizeof(T) <= 2 * sizeof(uint64_t) && IsPlain<T>);
        uint64_t words[2] = {};
        std::memcpy(words, &value, sizeof value);
        std::memcpy(m_pBytes + HOS_CTX_X, words, sizeof(T) > sizeof(uint64_t) ? sizeof words : sizeof words[0]);
    }
    /// a result of a class that is not trivially copyable: made in the memory the caller gave in x8, as the C++ ABI
    /// returns one
    template <typename T>
    void SetObject(T&& value) {
        using U = std::remove_cvref_t<T>;
        std::construct_at(reinterpret_cast<U*>(X(8)), std::forward<T>(value));
    }
    /// a result larger than 16 bytes: written to the memory the caller gave in x8
    template <typename T>
    void SetMemory(const T& value) {
        static_assert(IsPlain<T>);
        std::memcpy(reinterpret_cast<void*>(X(8)), &value, sizeof value);
    }

private:
    uint64_t X(int reg) const {
        uint64_t word;
        std::memcpy(&word, m_pBytes + HOS_CTX_X + 8 * reg, sizeof word);
        return word;
    }
    const unsigned char* V(int reg) const { return m_pBytes + HOS_CTX_V + 16 * reg; }

    unsigned char* m_pBytes;
};

/// A supervisor call's entry (GUEST_SVC): the registers the lifted code hands over as values, x0 and x1 returned as one
/// 16-byte number, the results after them written to pMore (runtime/patch.h SVC). A register it does not set keeps its value
class SvcEntry {
public:
    SvcEntry(const uint64_t (&registers)[8], uint64_t* pMore) : m_pMore(pMore) { std::memcpy(m_Registers, registers, sizeof m_Registers); }

    /// x<reg> as a parameter of type T (a class of 8 bytes or fewer: its bytes)
    template <typename T>
    T Get(int reg) const {
        if constexpr (std::is_class_v<T>) return detail::FromBytes<T>(&m_Registers[reg]);
        else return detail::FromWord<T>(m_Registers[reg]);
    }
    /// a result in x<reg>
    template <typename T>
    void Set(int reg, T value) {
        uint64_t word = 0;
        if constexpr (std::is_class_v<T>) std::memcpy(&word, &value, sizeof value);
        else word = detail::ToWord(value);
        (reg < 2 ? m_Result[reg] : m_pMore[reg - 2]) = word;
    }
    unsigned __int128 Take() const { return m_Result[0] | static_cast<unsigned __int128>(m_Result[1]) << 64; }

private:
    uint64_t m_Registers[8];
    uint64_t m_Result[2] = {};
    uint64_t* m_pMore;
};

}  // namespace hrhost
