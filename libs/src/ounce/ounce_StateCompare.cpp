// What a function's calls leave, written for ounce statecmp (docs/twin.md, "When the twin can't run the body").
//
// A statecmp build (ounce build <game> --statecmp <name>) has the lift make f_<address> call hos_statecmp_enter, then the function (the
// game's lifted body in a reference build; a patch's entry, libs' port, in the other), then hos_statecmp_leave (ounce/lift part.rs).
// Every call that reaches f_<address> is seen: a BL, a tail branch, a code pointer, a GUEST_CALL's body. A function of libs that calls
// the port by its C++ name does not reach it.
//
// debug.statecmp is the spec, its lines separated by ';', and debug.statecmp_out the file; ounce statecmp sets both:
//   calls N              the first N calls only (0: all)
//   follow D S           from each object, every word that points into the guest's memory outside the image, or into a pool mapped
//                        from Vulkan, is followed D levels deep, S bytes there
//   obj ROOT[,OFF]... N  N bytes at ROOT (x0..x7: the register at the call; ret: x0 after it), each OFF first the pointer at that
//                        offset of what the call left (x0,0x10 is what x0+0x10 points to)
// The file has for each call, as text:
//   call <n> <entry> <thread> <lr>   range <kind> <base> <size>...   arg <k> <value>...   ret <value>
//   obj <path> <address> <size> <bytes in hex>...   code <value> <guest address>...   end
// kind: image, heap, sys, vamm, region, gpu. A code line is a word that is a host function's pointer, which differs between builds, and
// the function's address in the guest. ounce statecmp makes the pointers relative to their range or to an object of the same call, and
// compares the calls of two builds.
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "guest/guest_Memory.h"
#include "guest/guest_Thread.h"
#include "hos.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "host/host_Settings.h"
#include "ounce/ounce_SettingKeys.h"
#include "vk_address_map.h"

namespace ounce {

namespace {

using Hex = unsigned long long;
constexpr int kArguments = 8;

struct WantedObject {
    static constexpr int kResult = -1;

    std::string path;   ///< as the spec has it
    int argument;       ///< or kResult
    std::vector<uint64_t> offsets;
    uint64_t size;
};
struct Spec {
    uint64_t calls = 0, depth = 0, followedSize = 0;
    std::vector<WantedObject> objects;
};

/// A line of the spec, read from the left
class SpecLine {
public:
    explicit SpecLine(std::string text) : m_Text(std::move(text)), m_pAt(m_Text.c_str()) {}

    bool Take(const char* pWord) {
        SkipSpace();
        const size_t length = std::strlen(pWord);
        if (std::strncmp(m_pAt, pWord, length) != 0) return false;
        m_pAt += length;
        return true;
    }
    uint64_t TakeNumber() {
        SkipSpace();
        char* pEnd;
        const uint64_t value = std::strtoull(m_pAt, &pEnd, 0);
        if (pEnd == m_pAt) Stop("a number is missing");
        m_pAt = pEnd;
        return value;
    }
    void SkipSpace() { m_pAt += std::strspn(m_pAt, " "); }
    bool IsAtEnd() {
        SkipSpace();
        return *m_pAt == 0;
    }
    const char* GetPosition() const { return m_pAt; }
    [[noreturn]] void Stop(const char* pWhy) const { host::Fatal("statecmp: debug.statecmp: %s: %s", m_Text.c_str(), pWhy); }

private:
    std::string m_Text;
    const char* m_pAt;
};

WantedObject ReadObject(SpecLine& line) {
    line.SkipSpace();
    const char* pStart = line.GetPosition();
    WantedObject object{};
    if (line.Take("ret")) {
        object.argument = WantedObject::kResult;
    } else {
        if (!line.Take("x") || *line.GetPosition() < '0' || *line.GetPosition() >= '0' + kArguments) line.Stop("the root is x0..x7 or ret");
        object.argument = static_cast<int>(line.TakeNumber());
        if (object.argument >= kArguments) line.Stop("the root is x0..x7 or ret");
    }
    while (*line.GetPosition() == ',' && line.Take(",")) object.offsets.push_back(line.TakeNumber());
    object.path.assign(pStart, line.GetPosition());
    object.size = line.IsAtEnd() ? 0 : line.TakeNumber();
    if (object.size == 0) line.Stop("no size");
    return object;
}
Spec ReadSpec(const char* pText) {
    Spec spec;
    for (const char* pLine = pText; *pLine != 0;) {
        const size_t length = std::strcspn(pLine, ";");
        SpecLine line(std::string(pLine, length));
        pLine += length + (pLine[length] == ';');
        if (line.IsAtEnd()) continue;
        if (line.Take("calls ")) spec.calls = line.TakeNumber();
        else if (line.Take("follow ")) spec.depth = line.TakeNumber(), spec.followedSize = line.TakeNumber();
        else if (line.Take("obj ")) spec.objects.push_back(ReadObject(line));
        else line.Stop("calls N, follow D S or obj ROOT[,OFF]... N");
        if (!line.IsAtEnd()) line.Stop("more than that");
    }
    return spec;
}

/// The guest's memory at a call, and the pools that lie in Vulkan's
class Ranges {
public:
    void Take() {
        guest::Memory& memory = guest::GetMemory();
        std::vector<guest::MemoryRange> guests(static_cast<size_t>(memory.CopyRanges(nullptr, 0)) + kSpare);
        const auto guestCount = static_cast<size_t>(memory.CopyRanges(guests.data(), static_cast<int>(guests.size())));
        size_t poolCount;
        while ((poolCount = vk::ListAddressRanges(m_Pools)) > m_Pools.size()) m_Pools.resize(poolCount + kSpare);
        // (one that is left out would leave its objects out of the comparison, unseen)
        if (guestCount > guests.size()) host::Fatal("statecmp: the guest made %zu memory ranges meanwhile", guestCount - guests.size() + kSpare);
        m_Ranges.clear();
        m_Addresses.clear();
        for (size_t i = 0; i < poolCount; ++i) {   // (first: one may lie in a region)
            if (m_Pools[i].isMapped) m_Ranges.push_back({m_Pools[i].cpu, m_Pools[i].size, "gpu"});
        }
        for (size_t i = 0; i < poolCount; ++i) m_Addresses.push_back({m_Pools[i].gpu, m_Pools[i].size, "address"});
        for (size_t i = 0; i < guestCount; ++i) m_Ranges.push_back({guests[i].base, guests[i].size, GetName(guests[i].kind)});
    }
    struct Range {
        uint64_t base, size;
        const char* pKind;

        bool IsImage() const { return std::strcmp(pKind, "image") == 0; }
        bool IsPool() const { return std::strcmp(pKind, "gpu") == 0; }
    };
    /// Null: [address, address + size) lies in none
    const Range* Find(uint64_t address, uint64_t size) const {
        const auto holds = [&](const Range& range) { return address >= range.base && address - range.base < range.size && size <= range.size - (address - range.base); };
        const auto found = std::ranges::find_if(m_Ranges, holds);
        return found != m_Ranges.end() ? &*found : nullptr;
    }
    const std::vector<Range>& GetAll() const { return m_Ranges; }
    /// The GPU addresses of the pools, which are no memory of the CPU's
    const std::vector<Range>& GetAddresses() const { return m_Addresses; }

private:
    static constexpr int kSpare = 64;

    static const char* GetName(guest::MemoryKind kind) {
        switch (kind) {
            case guest::MemoryKind::Image: return "image";
            case guest::MemoryKind::Heap: return "heap";
            case guest::MemoryKind::System: return "sys";
            case guest::MemoryKind::VirtualHeap: return "vamm";
            case guest::MemoryKind::Region: break;
        }
        return "region";
    }
    std::vector<vk::AddressRange> m_Pools;
    std::vector<Range> m_Ranges;
    std::vector<Range> m_Addresses;
};

struct Call {
    uint64_t entry, number, arguments[kArguments], caller;
};

/// One call's objects, and its text
class Dump {
public:
    Dump(const Spec& spec, const Ranges& ranges) : m_Spec(spec), m_Ranges(ranges) {}

    void Collect(const Call& call, uint64_t result) {
        for (const WantedObject& wanted : m_Spec.objects) {
            const uint64_t root = wanted.argument == WantedObject::kResult ? result : call.arguments[wanted.argument];
            if (const std::optional<uint64_t> address = Follow(root, wanted.offsets)) Add(*address, wanted.size, 0, wanted.path);
        }
        // (breadth first; the list grows meanwhile)
        for (size_t i = 0; i < m_Objects.size(); ++i) FollowWords(i);
        NoteCode(result);
    }
    void Write(std::FILE* pFile, const Call& call, uint64_t result) const {
        const guest::Thread* pSelf = guest::Thread::Current();
        std::fprintf(pFile, "call %llu %#llx %llu %#llx\n", static_cast<Hex>(call.number), static_cast<Hex>(call.entry), static_cast<Hex>(pSelf ? pSelf->GetId() : 0),
                     static_cast<Hex>(call.caller));
        const auto write = [&](const std::vector<Ranges::Range>& ranges) {
            for (const Ranges::Range& range : ranges) std::fprintf(pFile, "range %s %#llx %#llx\n", range.pKind, static_cast<Hex>(range.base), static_cast<Hex>(range.size));
        };
        write(m_Ranges.GetAll());
        write(m_Ranges.GetAddresses());
        for (int i = 0; i < kArguments; ++i) std::fprintf(pFile, "arg %d %#llx\n", i, static_cast<Hex>(call.arguments[i]));
        std::fprintf(pFile, "ret %#llx\n", static_cast<Hex>(result));
        for (const Object& object : m_Objects) {
            std::fprintf(pFile, "obj %s %#llx %#llx ", object.path.c_str(), static_cast<Hex>(object.address), static_cast<Hex>(object.size));
            const auto* pBytes = reinterpret_cast<const uint8_t*>(object.address);
            for (uint64_t i = 0; i < object.size; ++i) std::fprintf(pFile, "%02x", pBytes[i]);
            std::fputc('\n', pFile);
        }
        for (const auto& [value, address] : m_Code) std::fprintf(pFile, "code %#llx %#llx\n", static_cast<Hex>(value), static_cast<Hex>(address));
        std::fputs("end\n", pFile);
        std::fflush(pFile);
    }

private:
    struct Object {
        uint64_t address, size, depth;
        std::string path;
    };
    static constexpr size_t kObjectsMost = 1024;
    static constexpr uint64_t kBytesMost = uint64_t{8} << 20;

    static bool IsMapped(uint64_t address, uint64_t size) { return guest::GetMemory().Contains(address, size); }
    static uint64_t ReadWord(uint64_t address) {
        uint64_t word;
        std::memcpy(&word, reinterpret_cast<const void*>(address), sizeof(word));
        return word;
    }
    std::optional<uint64_t> Follow(uint64_t address, const std::vector<uint64_t>& offsets) const {
        for (const uint64_t offset : offsets) {
            if (!m_Ranges.Find(address + offset, 8) || !IsMapped(address + offset, 8)) return std::nullopt;
            address = ReadWord(address + offset);
        }
        return address;
    }
    /// As much of it as its range has, unless one of the call's starts there already
    void Add(uint64_t address, uint64_t size, uint64_t depth, std::string path) {
        const Ranges::Range* pRange = m_Ranges.Find(address, 1);
        if (!pRange) return;
        if (m_Objects.size() >= kObjectsMost || m_Bytes >= kBytesMost) host::Fatal("statecmp: a call leaves more than %zu objects or %llu bytes: follow less", kObjectsMost, static_cast<Hex>(kBytesMost));
        if (std::ranges::any_of(m_Objects, [&](const Object& object) { return object.address == address; })) return;
        size = std::min(size, pRange->size - (address - pRange->base));
        if (!pRange->IsPool() && !IsMapped(address, size)) return;
        m_Objects.push_back({address, size, depth, std::move(path)});
        m_Bytes += size;
    }
    void FollowWords(size_t index) {
        const Object object = m_Objects[index];
        for (uint64_t offset = 0; offset + 8 <= object.size; offset += 8) {
            const uint64_t word = ReadWord(object.address + offset);
            NoteCode(word);
            if (object.depth >= m_Spec.depth) continue;
            const Ranges::Range* pRange = m_Ranges.Find(word, 1);
            if (!pRange || pRange->IsImage()) continue;
            char step[32];
            std::snprintf(step, sizeof(step), "+0x%llx->", static_cast<Hex>(offset));
            Add(word, m_Spec.followedSize, object.depth + 1, object.path + step);
        }
    }
    void NoteCode(uint64_t word) {
        constexpr uint64_t kLowest = 0x10000;
        if (word < kLowest) return;
        if (const uint64_t address = a64_guest_of(word); address != word) m_Code.emplace(word, address);
    }

    const Spec& m_Spec;
    const Ranges& m_Ranges;
    std::vector<Object> m_Objects;
    uint64_t m_Bytes = 0;
    std::map<uint64_t, uint64_t> m_Code;
};

struct Compare {
    Spec spec;
    std::FILE* pFile = nullptr;
    host::Mutex mutex;   ///< a call is written whole
    Ranges ranges;
    std::atomic<uint64_t> calls{0};
};
/// Null: neither setting is given
Compare* GetCompare() {
    static Compare* const s_pCompare = []() -> Compare* {
        const host::Settings& settings = host::GetSettings();
        const char *pSpec = settings.Get(setting::DBG_STATECMP), *pPath = settings.Get(setting::DBG_STATECMP_OUT);
        if (*pSpec == 0 || *pPath == 0) return nullptr;
        auto* pCompare = new Compare;
        pCompare->spec = ReadSpec(pSpec);
        pCompare->pFile = std::fopen(pPath, "w");
        if (!pCompare->pFile) host::Fatal("statecmp: debug.statecmp_out %s cannot be written", pPath);
        host::Log("statecmp: on, the calls written to %s", pPath);
        return pCompare;
    }();
    return s_pCompare;
}

/// The thread's calls that have not returned
struct OpenCalls {
    static constexpr int kMost = 32;

    Call calls[kMost];
    int count;
};
constinit thread_local OpenCalls t_Open{};

}  // namespace

}  // namespace ounce

extern "C" {

void hos_statecmp_enter(uint64_t entry, uint64_t lr, const uint64_t* pArguments) {
    using namespace ounce;
    Compare* pCompare = GetCompare();
    if (!pCompare) return;
    const int depth = t_Open.count++;
    if (depth >= OpenCalls::kMost) host::Fatal("statecmp: more than %d calls in each other", OpenCalls::kMost);
    Call& call = t_Open.calls[depth];
    call = {.entry = entry, .number = pCompare->calls.fetch_add(1, std::memory_order_relaxed) + 1, .arguments = {}, .caller = lr};
    std::copy_n(pArguments, kArguments, call.arguments);
}

void hos_statecmp_leave(uint64_t entry, uint64_t result) {
    using namespace ounce;
    Compare* pCompare = GetCompare();
    if (!pCompare) return;
    if (t_Open.count == 0 || t_Open.calls[t_Open.count - 1].entry != entry) host::Fatal("statecmp: %#llx returns, which was not the thread's last call", static_cast<Hex>(entry));
    const Call& call = t_Open.calls[--t_Open.count];
    if (pCompare->spec.calls != 0 && call.number > pCompare->spec.calls) return;
    const host::ScopedLock lock(pCompare->mutex);
    pCompare->ranges.Take();
    Dump dump(pCompare->spec, pCompare->ranges);
    dump.Collect(call, result);
    dump.Write(pCompare->pFile, call, result);
}

}  // extern "C"
