#pragma once

#include "nn/types.h"

namespace nn::gfx {

class GpuAddress {
public:
    constexpr GpuAddress() : m_Address(0), m_Extra(0) {}
    constexpr explicit GpuAddress(u64 address, u64 extra = 0) : m_Address(address), m_Extra(extra) {}

    constexpr u64 GetValue() const { return m_Address; }
    constexpr u64 GetExtra() const { return m_Extra; }
    void Offset(isize offset) { m_Address = static_cast<u64>(static_cast<s64>(m_Address) + offset); }

private:
    u64 m_Address;
    u64 m_Extra;
};
static_assert(sizeof(GpuAddress) == 0x10);

class DescriptorSlot {
public:
    constexpr DescriptorSlot() : m_Value(~0ull) {}   // invalid, as the SDK's (0 is a valid slot)
    constexpr explicit DescriptorSlot(u64 value) : m_Value(value) {}

    constexpr u32 GetIndex() const { return static_cast<u32>(m_Value); }
    constexpr bool IsValid() const { return m_Value != ~0ull; }
    constexpr bool operator==(const DescriptorSlot&) const = default;

private:
    u64 m_Value;
};
static_assert(sizeof(DescriptorSlot) == 0x8);

}  // namespace nn::gfx
