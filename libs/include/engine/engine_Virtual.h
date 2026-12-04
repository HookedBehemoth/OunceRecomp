#pragma once

#include <cstring>
#include <type_traits>

#include "engine/engine_Calls.h"
#include "nn/types.h"

// A call of a function that an object of the game's decides: the one in its table of virtual functions, or one it keeps.
// For classes of the game's that libs does not have. Nothing checks the registers

namespace engine {

/// The registers of a call, filled in the order of the arguments
struct CodeRegisters {
    u64 wholes[8] = {};      // whole numbers and pointers
    f64 fractions[8] = {};   // only their first bytes, for an f32
    u32 wholeCount = 0;
    u32 fractionCount = 0;

    template <typename T>
    void Add(T value) {
        static_assert(std::is_scalar_v<T>, "a value the calling convention splits or copies");
        if constexpr (std::is_floating_point_v<T>) {
            std::memcpy(&fractions[fractionCount++], &value, sizeof value);
        } else if constexpr (std::is_null_pointer_v<T>) {
            wholes[wholeCount++] = 0;
        } else if constexpr (std::is_pointer_v<T>) {
            wholes[wholeCount++] = reinterpret_cast<u64>(value);
        } else if constexpr (sizeof(T) <= sizeof(u32)) {
            wholes[wholeCount++] = static_cast<u32>(value);
        } else {
            wholes[wholeCount++] = static_cast<u64>(value);
        }
    }
};

/// What a call gives back: one of the two holds it
struct CodeResult {
    u64 whole = 0;
    f64 fraction = 0.0;
};

/// Runs the game's code and counts the call under its name. The program that runs the translated code defines it
CodeResult RunCode(const char* pName, const void* pCode, const CodeRegisters& registers);

/// Calls code of the game's
template <typename Result, typename... Args>
Result CallCode(const char* pName, const void* pCode, Args... values) {
    static_assert((0 + ... + (std::is_floating_point_v<Args> ? 0 : 1)) <= 8 && (0 + ... + (std::is_floating_point_v<Args> ? 1 : 0)) <= 8,
                  "an argument that does not fit the registers");
    CodeRegisters registers;
    (registers.Add(values), ...);
    [[maybe_unused]] const CodeResult result = RunCode(pName, pCode, registers);
    if constexpr (std::is_void_v<Result>) {
        return;
    } else if constexpr (std::is_same_v<Result, bool>) {
        return (result.whole & 1) != 0;
    } else if constexpr (std::is_floating_point_v<Result>) {
        Result value;
        std::memcpy(&value, &result.fraction, sizeof value);
        return value;
    } else if constexpr (std::is_pointer_v<Result>) {
        return reinterpret_cast<Result>(result.whole);
    } else {
        return static_cast<Result>(result.whole);
    }
}

/// Calls function `index` of the object's table, with the object first
template <typename Result, typename... Args>
Result CallVirtual(const char* pName, usize index, const void* pObject, Args... values) {
    return CallCode<Result>(pName, GetVirtual(pObject, index), pObject, values...);
}

}  // namespace engine
