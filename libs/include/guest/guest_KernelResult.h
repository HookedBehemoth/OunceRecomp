#pragma once

#include <cstdint>

namespace guest {

/// A Horizon result; 0 is success
enum class KernelResult : uint32_t {
    Success = 0,
    OutOfMemory = 0xCA01,
    InvalidCoreId = 0xE201,
    InvalidHandle = 0xE401,
    InvalidCombination = 0xE801,
    TimedOut = 0xEA01,
    InvalidEnum = 0xF001,
    InvalidState = 0xFA01,
};

}  // namespace guest
