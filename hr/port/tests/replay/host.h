// The host side of hr/port/tests/replay.sh: the snapshot's memory mapped at its guest addresses, the entry registers
// and the engine's recorded hook calls, for an adapter (hr/port/tests/replay/<function>.cpp) that runs the port on
// that memory in place.
//
// The memory (host.cpp): every region of the snapshot (regions.txt, regions_host.txt; the image apart) reserved
// read-only at its address, then the base snapshot's mem.bin runs and the snapshot's own over them, each a private
// read-only mapping of the file (lazy: a page is read from disk when touched; a write copies it); the image one
// buffer (image.bin overlaid with the snapshot's image pages) at both image_mem and image_base. A store faults once
// per page; the handler records the page and makes it writable. At the end the written pages go to host.bin. The
// process runs without address randomisation (it re-executes itself) so its own mappings stay clear of the guest's.
#pragma once

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

namespace replay {

struct Regs {
    uint64_t x[31];
    uint64_t sp;
    uint64_t q[32][2];
    uint64_t fpcr;
};
extern Regs regs;

/// One engine call of a hooked callee (replay.py's record)
struct Call {
    std::string name;
    uint64_t x[8], d[8], sp;
    std::vector<std::pair<int, std::vector<uint8_t>>> ins;   // (register, the bytes at it at entry)
    uint64_t rx[2], rq[4][2];                                 // x0, x1, q0..q3 at its return
    std::vector<std::pair<uint64_t, std::vector<uint8_t>>> writes;
    int index = 0;                                            // (its number among the calls of its name)
};

/// The next engine call of `name`; null (a hook difference reported) when the engine made no more
const Call* next(const char* name);
/// A hook difference: "hook <name> #k: <what>" (replay.py counts them)
void differ(const Call& c, const char* what);
/// Compares a value argument bitwise
void expect(const Call& c, const char* what, uint64_t engine, uint64_t port);
/// Compares the bytes at the port's pointer with the engine's at register reg at the call (ins in functions.py)
void expect_in(const Call& c, int reg, const void* port, size_t n);

/// A range where the port passes its own object for the engine's (a stack local): engine address -> host pointer
struct Alias {
    uint64_t engine;
    void* host;
    size_t n;
};
/// Does the call's writes: into an alias's host object, else at the guest address
void apply(const Call& c, std::initializer_list<Alias> aliases);

template <class T> T at(uint64_t a) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v);
    return v;
}
inline float f32(uint64_t bits) {
    float f;
    const uint32_t u = (uint32_t)bits;
    std::memcpy(&f, &u, 4);
    return f;
}
inline uint32_t bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

/// A planted mutation (REPLAY_MUTATE=<id>, replay.sh --mutate <id>): whether the adapter should plant `id`
bool mutate(const char* id);

/// The adapter: runs the port on the entry registers (defined in hr/port/tests/replay/<function>.cpp)
void run();

}  // namespace replay
