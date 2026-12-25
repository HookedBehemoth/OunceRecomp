#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "guest/guest_Context.h"

/// What debug.guestlog and debug.watch share: places in the guest's memory named by an expression, and who wrote there
/// (docs/graphics/pass-manifest.md)
namespace ounce {

/// An item of `<expr>[:<bytes>],...`. An expression is a hex number, [<expr>] (the 64-bit value at that address), $<name> (a
/// root that a patch sets) or @<hex> (the address that a GPU address maps to), each followed by +<hex> or -<hex> terms. A
/// number in the static image is an address as labels.txt has it
struct GuestItem {
    static constexpr int kMaxSize = 64;

    std::string expression;
    int size;   ///< 1 to kMaxSize
};
std::vector<GuestItem> ParseGuestItems(const char* pList, int defaultSize);

/// Nothing: no expression, a root that is not set yet, or a pointer that cannot be read
std::optional<uint64_t> EvaluateGuestExpression(const std::string& expression);
/// False: not readable (an object of the game's may lie in the host's memory, which no table of the guest's names)
bool ReadGuestBytes(uint64_t address, uint8_t* pOut, size_t size);
/// In hex, and as words and floats when there are whole ones
std::string FormatGuestBytes(const uint8_t* pBytes, int size);

/// Who writes, as a fault finds it
struct GuestWriter {
    uint64_t pc;          ///< from the executable's start: tools/re/samap.py names the function
    uint64_t frames[3];   ///< the guest's return addresses, innermost first
    const char* pThread;
    int64_t present;

    /// The calling thread, at the instruction. For a fault's handler: it allocates nothing
    static GuestWriter Capture(uintptr_t pc);
    std::string Format() const;
};

/// At each present: debug.guestlog's items at debug.dump's present (else debug.blockdump's, else debug.drawlog's), and
/// debug.memfind's search at its own
void LogGuestMemory();

}  // namespace ounce
