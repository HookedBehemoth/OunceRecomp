#pragma once
// A call of a game function from the module. libs declares what it still needs from the game as ordinary functions; the
// module defines them with these calls. Porting one moves its definition into libs

#include <cstdint>
#include <cstring>
#include <type_traits>

#include "engine/engine_Calls.h"
#include "hr_host.h"
#include "image_symbols.h"
#include "patch.h"
#include "spine_calls.h"

// (the executable's: weak in a DSO module, strong when statically linked)
#ifdef HR_HOST_STATIC
#define HR_HOST_IMPORT_(ret, name, params, args) extern "C" ret name params;
#else
#define HR_HOST_IMPORT_(ret, name, params, args) extern "C" __attribute__((weak)) ret name params;
#endif
HR_HOST_EXE_IMPORTS(HR_HOST_IMPORT_)
#undef HR_HOST_IMPORT_

namespace hrhost {

/// A function of the game by its label. Its address and its registers are in games/oot/patches/image_symbols.h (GAME_FN)
template <typename Signature>
struct GameFunction {
    const char* pName;
    void (*pCode)(GuestContext*);
};
#define GAME_FUNCTION(label)                                                                                          \
    ([] {                                                                                                             \
        struct Signature { static constexpr HosGameSignature Get() { return f_##label##_signature; } };               \
        return hrhost::GameFunction<Signature>{#label, f_##label};                                                    \
    }())

namespace detail {
/// The registers of a call, filled in the order of the arguments: whole numbers and pointers, and numbers with a fraction
class CallArgs {
public:
    template <typename T>
    void Add(T value) {
        static_assert(std::is_scalar_v<T>, "a value the calling convention splits or copies");
        if constexpr (std::is_floating_point_v<T>) {
            std::memcpy(m_Args.v[m_Fractions], &value, sizeof value);
            m_Args.vs |= 1u << m_Fractions++;
        } else {
            if constexpr (std::is_pointer_v<T>) m_Args.x[m_Wholes] = reinterpret_cast<uint64_t>(value);
            else if constexpr (sizeof(T) <= sizeof(uint32_t)) m_Args.x[m_Wholes] = static_cast<uint32_t>(value);
            else m_Args.x[m_Wholes] = static_cast<uint64_t>(value);
            m_Args.xs |= 1u << m_Wholes++;
        }
    }
    const HosGuestArgs& Get() const { return m_Args; }

private:
    HosGuestArgs m_Args = {};
    int m_Wholes = 0;
    int m_Fractions = 0;
};

/// The letter of the register that holds a value of this type
template <typename T>
constexpr char GetRegisterLetter() {
    if constexpr (std::is_floating_point_v<T>) return sizeof(T) == sizeof(float) ? 's' : 'd';
    else return std::is_pointer_v<T> || sizeof(T) > sizeof(uint32_t) ? 'x' : 'w';
}

/// Whether the declared registers are those of these types, in order
template <typename... Args>
constexpr bool HasRegisters(const char* pDeclared) {
    int wholes = 0;
    int fractions = 0;
    const auto take = [&](char letter) {
        while (*pDeclared == ' ' || *pDeclared == ',') ++pDeclared;
        const bool isFraction = letter == 's' || letter == 'd';
        const char number = static_cast<char>('0' + (isFraction ? fractions++ : wholes++));
        if (pDeclared[0] != letter || pDeclared[1] != number) return false;
        pDeclared += 2;
        return true;
    };
    return (take(GetRegisterLetter<Args>()) && ...) && *pDeclared == '\0';
}

template <typename Result>
constexpr bool HasResult(const char* pDeclared) {
    if constexpr (std::is_void_v<Result>) return pDeclared[0] == 'n';   // none
    else return pDeclared[0] == GetRegisterLetter<Result>() && pDeclared[1] == '0';
}

template <typename Result>
Result GetResult(const HosGuestRet& ret) {
    if constexpr (std::is_void_v<Result>) {
        return;
    } else if constexpr (std::is_same_v<Result, bool>) {
        return (ret.x0 & 1) != 0;
    } else if constexpr (std::is_floating_point_v<Result>) {
        Result value;
        std::memcpy(&value, ret.v[0], sizeof value);
        return value;
    } else if constexpr (std::is_pointer_v<Result>) {
        return reinterpret_cast<Result>(ret.x0);
    } else {
        return static_cast<Result>(ret.x0);
    }
}
template <typename Result, typename... Args>
Result Run(const char* pName, uint64_t code, Args... values) {
    static_assert((0 + ... + (std::is_floating_point_v<Args> ? 0 : 1)) <= 8 && (0 + ... + (std::is_floating_point_v<Args> ? 1 : 0)) <= 8,
                  "an argument that does not fit the registers");
    CallArgs args;
    (args.Add(values), ...);
    HosGuestRet ret;
    hos_guest_fn(pName, 0, 0, code, &args.Get(), &ret);
    return GetResult<Result>(ret);
}
}  // namespace detail

/// Calls the function. Each call is counted (hr_host_spine_frame)
template <typename Result, typename Signature, typename... Args>
Result CallGame(GameFunction<Signature> function, Args... values) {
    static_assert(detail::HasRegisters<Args...>(Signature::Get().registers), "the arguments are not those of GAME_FN");
    static_assert(detail::HasResult<Result>(Signature::Get().result), "the result is not that of GAME_FN");
    CountCall(CallKind::Function, function.pName, 0);
    return detail::Run<Result>(function.pName, reinterpret_cast<uint64_t>(function.pCode), values...);
}

/// Calls function `index` of the object's virtual function table, with the object first. The object's class decides which
/// code runs: the count tells them apart. Nothing checks the registers
template <typename Result, typename... Args>
Result CallVirtual(const char* pName, usize index, const void* pObject, Args... values) {
    const auto code = reinterpret_cast<uint64_t>(engine::GetVirtual(pObject, index));
    CountCall(CallKind::Virtual, pName, code);
    return detail::Run<Result>(pName, code, pObject, values...);
}

/// Calls a function of the host program, not the game's (hr_host.h HR_HOST_EXE_IMPORTS): hr_host_<name>
#define CALL_HOST(name, ...) (hrhost::CountCall(hrhost::CallKind::System, #name, 0), hr_host_##name(__VA_ARGS__))

}  // namespace hrhost
