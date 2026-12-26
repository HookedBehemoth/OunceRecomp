// The GPU addresses of the game's memory: numbers of NVN's kind, which the game and its shaders keep in memory, and the
// CPU memory behind each. Any thread may ask.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>

namespace vk {

/// The addresses of memory pools lie below this (39 bits, as on the console)
inline constexpr uint64_t kAddressLimit = 1ull << 39;
/// The addresses of virtual pools begin here: textures' storage that no memory is behind
inline constexpr uint64_t kVirtualBase = 1ull << 40;
/// Addresses left unused after each virtual pool: the transient targets' slots lie past the end of the pool of the game's
/// DynamicTextureAllocator, so that the game's arenas keep the whole pool and a slot can be as large as its target needs
inline constexpr uint64_t kVirtualTail = 2ull << 30;

/// A pool's addresses and the CPU memory behind them
struct AddressRange {
    uint64_t gpu = 0;
    uint64_t cpu = 0;
    uint64_t size = 0;
    bool isMapped = false;   // the CPU memory is a Vulkan mapping (RetargetAddresses)
};

/// Addresses for size bytes at a CPU address (0: with no CPU memory behind them), 64 KB apart from any other's. Fatal when there are none left
uint64_t ReserveAddresses(uint64_t cpu, uint64_t size);
/// No CPU memory is behind the range that begins there any more: neither address leads to the other. The GPU addresses stay
/// taken until ReleaseAddresses
void ForgetCpuMemory(uint64_t gpu);
/// The range that begins there forgotten
void ReleaseAddresses(uint64_t gpu);
/// The CPU memory behind the range that begins there is a Vulkan mapping from now on, for every read and write by GPU
/// address, and for the GPU address of a pointer into the mapping
void RetargetAddresses(uint64_t gpu, uint64_t cpu);
/// Addresses for a virtual pool; never given again
uint64_t ReserveVirtualAddresses(uint64_t size);

/// The GPU address of CPU memory in a pool (0: in none)
uint64_t GetGpuAddress(uint64_t cpu);
/// The pool that holds a CPU address; false without one
bool FindAddressRange(uint64_t cpu, AddressRange* pOut);

/// The CPU memory at a GPU address (null: in no pool)
uint8_t* GetCpuPointer(uint64_t gpu);
/// Whether the CPU memory at a GPU address is a Vulkan mapping: what the GPU writes there the CPU reads
bool IsMapped(uint64_t gpu);
/// How many of size bytes from the address on lie in its pool
uint64_t GetContiguousSize(uint64_t gpu, uint64_t size);
/// size bytes at a GPU address copied; false when some of them are in no pool (those before them are copied)
bool ReadBytes(uint64_t gpu, uint8_t* pOut, uint64_t size);
bool WriteBytes(uint64_t gpu, const uint8_t* pData, uint64_t size);
/// The same into and from values (size in bytes)
template <typename T>
bool ReadMemory(uint64_t gpu, T* pOut, uint64_t size) {
    static_assert(std::is_trivially_copyable_v<T>);
    return ReadBytes(gpu, reinterpret_cast<uint8_t*>(pOut), size);
}
template <typename T>
bool WriteMemory(uint64_t gpu, const T* pData, uint64_t size) {
    static_assert(std::is_trivially_copyable_v<T>);
    return WriteBytes(gpu, reinterpret_cast<const uint8_t*>(pData), size);
}

/// The ranges in the order of their GPU addresses, as many as fit; how many there are
size_t ListAddressRanges(std::span<AddressRange> out);
/// Those behind Vulkan mappings, in the order of their CPU addresses
size_t ListMappedRanges(std::span<AddressRange> out);

}  // namespace vk
