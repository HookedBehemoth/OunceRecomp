#pragma once
// The calls of the game's functions that libs declares with GUEST_CALL, and the patches they declare with
// GUEST_REPLACE, GUEST_HOOK and GUEST_WRAP (libs/include/engine/engine_Boundary.h). ounce tool boundary writes their code
// (guest_calls_<shard>.cpp in the build folder; docs/boundary.md): a call is one of the lifted function's pointer, its
// arguments in the registers and on the stack where AAPCS64 places them, its result read where AAPCS64 returns it; a patch's entry is a guest
// function itself (hos_guest.h HOS_GUEST_PARAMS), which makes its arguments of its registers and returns its result's. The classification is the
// generator's (ounce/core/src/boundary.rs); this only moves bytes

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <type_traits>
#include <utility>

#include "guest/guest_Call.h"
#include "guest/hos_guest.h"

namespace guest {

/// x0 and x1 as a function returns them
struct WordPair { uint64_t x0, x1; };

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

/// A result larger than 16 bytes: the memory the caller gives in x8, which the callee fills
template <typename T>
class ResultMemory {
public:
    void* Get() { return m_Bytes; }
    T Take() const { return detail::FromBytes<T>(m_Bytes); }

private:
    alignas(T) unsigned char m_Bytes[sizeof(T)] = {};
};

/// debug.dlist (docs/dlist.md): a patch's label on the thread's issuer stack while its function runs, which happens only as a
/// capture records (hos_issuer_armed, hos_guest.h)
class IssuerScope {
public:
    explicit IssuerScope(const char* pLabel) : m_Depth(__builtin_expect(hos_issuer_armed != 0, 0) ? hos_issuer_push(pLabel) : -1) {}
    ~IssuerScope() {
        if (__builtin_expect(m_Depth >= 0, 0)) hos_issuer_pop(m_Depth);
    }
    IssuerScope(const IssuerScope&) = delete;
    IssuerScope& operator=(const IssuerScope&) = delete;

private:
    int m_Depth;
};

/// The guest's code has called the host: what logs read of it
[[gnu::always_inline]] inline void NoteCall(uint64_t sp, uint64_t lr) { hos_call_site.sp = sp, hos_call_site.lr = lr; }

// ---- a patch's entry: the game's call of a function that libs replaces (GUEST_REPLACE) or runs before (GUEST_HOOK). Its
// parameters are the call's registers, where AAPCS64 puts the arguments

/// x<n> as a parameter of type T (a whole number, an enum, a bool, a pointer or a reference)
template <typename T>
[[gnu::always_inline]] inline T Whole(uint64_t x) {
    return detail::FromWord<T>(x);
}
/// a float or a double from v<n>
template <typename T>
[[gnu::always_inline]] inline T Fraction(hos_v v) {
    return detail::FromBytes<T>(&v);
}
/// a homogeneous aggregate: a member of elem bytes from each register
template <typename T, typename... V>
[[gnu::always_inline]] inline T Fractions(size_t elem, V... vs) {
    static_assert((std::is_same_v<V, hos_v> && ...));
    unsigned char bytes[sizeof(T)] = {};
    size_t at = 0;
    ((std::memcpy(bytes + at, &vs, elem), at += elem), ...);
    return detail::FromBytes<T>(bytes);
}
/// a composite of 16 bytes or fewer: its bytes in order in x<n> and the next
template <typename T>
[[gnu::always_inline]] inline T Words(uint64_t first, uint64_t second = 0) {
    static_assert(sizeof(T) <= 16);
    const uint64_t words[2] = {first, second};
    return detail::FromBytes<T>(words);
}
/// the same as a function's result
template <typename T>
[[gnu::always_inline]] inline T Words(WordPair words) {
    return detail::FromBytes<T>(&words);
}
/// an argument on the guest's stack at offset from the call's SP (AAPCS64's stage C: the caller wrote it there): a whole
/// number, an enum, a bool, a pointer or a reference read as its register would hold it (an 8-byte slot, the bits above a
/// narrower one undefined)
template <typename T>
T StackWhole(uint64_t sp, uint32_t offset) {
    uint64_t word;
    std::memcpy(&word, reinterpret_cast<const void*>(sp + offset), sizeof word);
    return detail::FromWord<T>(word);
}
/// the same of anything else (a float, a composite of 16 bytes or fewer): its bytes there
template <typename T>
T StackBytes(uint64_t sp, uint32_t offset) {
    return detail::FromBytes<T>(reinterpret_cast<const void*>(sp + offset));
}

/// a result in x0: a whole number of 4 bytes or fewer zero-extended from 32 bits (w0), a bool 0 or 1
template <typename T>
[[gnu::always_inline]] inline uint64_t ToWhole(T value) {
    return detail::ToWord(value);
}
/// a result in v0 (s0 or d0), the rest of the register zero
template <typename T>
[[gnu::always_inline]] inline hos_v ToFraction(T value) {
    static_assert(std::is_floating_point_v<T>);
    hos_v v = {};
    std::memcpy(&v, &value, sizeof value);
    return v;
}
/// one register of a composite passed in several: the size bytes at offset, as an x or a v register holds them
template <typename R, typename T>
[[gnu::always_inline]] inline R Part(const T& value, size_t offset, size_t size) {
    R part = {};
    std::memcpy(&part, reinterpret_cast<const unsigned char*>(&value) + offset, size);
    return part;
}
/// an argument on the stack at offset from a call's SP: a whole number or a pointer as its register would hold it, anything
/// else its bytes (an __int128 too, which some C++ libraries call integral)
template <typename T>
[[gnu::always_inline]] inline void PutOnStack(uint64_t sp, uint32_t offset, const T& value) {
    if constexpr (sizeof(T) <= sizeof(uint64_t) && (std::is_integral_v<T> || std::is_enum_v<T> || std::is_pointer_v<T>)) {
        const uint64_t word = detail::ToWord(value);
        std::memcpy(reinterpret_cast<void*>(sp + offset), &word, sizeof word);
    } else {
        std::memcpy(reinterpret_cast<void*>(sp + offset), &value, sizeof value);
    }
}
/// a composite of 16 bytes or fewer: its bytes in x0 and, past 8 bytes, x1, the rest zero
template <typename T>
[[gnu::always_inline]] inline auto ToWords(const T& value) {
    static_assert(sizeof(T) <= 2 * sizeof(uint64_t) && IsPlain<T>);
    if constexpr (sizeof(T) <= sizeof(uint64_t)) {
        uint64_t word = 0;
        std::memcpy(&word, &value, sizeof value);
        return word;
    } else {
        WordPair words = {};
        std::memcpy(&words, &value, sizeof value);
        return words;
    }
}
/// a result of a class that is not trivially copyable: made in the memory the caller gave in x8, as the C++ ABI returns one
template <typename T>
void MakeObject(uint64_t x8, T&& value) {
    using U = std::remove_cvref_t<T>;
    std::construct_at(reinterpret_cast<U*>(x8), std::forward<T>(value));
}
/// a result larger than 16 bytes: written to the memory the caller gave in x8
template <typename T>
void FillMemory(uint64_t x8, const T& value) {
    static_assert(IsPlain<T>);
    std::memcpy(reinterpret_cast<void*>(x8), &value, sizeof value);
}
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

}  // namespace guest
