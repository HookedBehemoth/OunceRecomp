// The game's memory as the adapters read it: guest addresses to host bytes.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hr {

/// Guest memory: the host bytes at a guest address (n bytes readable / writable there), or nullptr
struct GuestMemory {
    virtual uint8_t* at(uint64_t address, size_t n) = 0;

protected:
    ~GuestMemory() = default;
};

}  // namespace hr
