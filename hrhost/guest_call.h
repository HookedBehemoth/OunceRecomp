#pragma once
// The calls of the game's functions that libs and hrhost declare with GUEST_CALL (libs/include/engine/engine_Boundary.h).
// ounce tool boundary writes their bodies (guest_calls.cpp in the build folder; docs/boundary.md): each puts its
// arguments where AAPCS64 places them through a GuestCall, runs the lifted function, and reads the result where AAPCS64
// returns it. The classification is the generator's (ounce/builder/src/boundary.rs); this only moves bytes

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

#include "hos_guest.h"
#include "spine_calls.h"

// (a lifted function's name: in the module the executable opens, a weak reference the loader binds)
#ifdef HOS_IMAGE_IMPORT
#define HRHOST_GAME_FN extern "C" __attribute__((weak))
#else
#define HRHOST_GAME_FN extern "C"
#endif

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
}  // namespace detail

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

}  // namespace hrhost
