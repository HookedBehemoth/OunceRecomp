#include "ounce_GuestExpression.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef __linux__
#include <sys/uio.h>
#include <unistd.h>
#endif

#include "guest/guest_Memory.h"
#include "guest/guest_Thread.h"
#include "hos.h"
#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Memory.h"
#include "host/host_Module.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce_PresentNumber.h"
#include "vk_address_map.h"

namespace ounce {

namespace {

using Hex = unsigned long long;

struct Root {
    std::array<char, 24> name;
    std::atomic<uint64_t> value;
};
constinit std::array<Root, 8> s_Roots{};

const Root* FindRoot(const char* pName, size_t length) {
    for (const Root& root : s_Roots)
        if (std::strlen(root.name.data()) == length && length != 0 && std::strncmp(root.name.data(), pName, length) == 0) return &root;
    return nullptr;
}

/// One reading of an expression, from left to right
class Reader {
public:
    explicit Reader(const char* pText) : m_pText(pText) {}

    std::optional<uint64_t> ReadAll() {
        const uint64_t value = ReadExpression();
        return m_IsGood && *m_pText == 0 ? std::optional(value) : std::nullopt;
    }

private:
    uint64_t ReadExpression() {
        uint64_t value = ReadTerm();
        while (*m_pText == '+' || *m_pText == '-') {
            const bool isLess = *m_pText++ == '-';
            const uint64_t offset = ReadNumber();
            value = isLess ? value - offset : value + offset;
        }
        return value;
    }

    uint64_t ReadTerm() {
        switch (*m_pText) {
        case '$': return ReadRoot();
        case '@': {
            ++m_pText;
            const auto address = reinterpret_cast<uint64_t>(vk::GetCpuPointer(ReadNumber()));
            m_IsGood = m_IsGood && address != 0;
            return address;
        }
        case '[': {
            ++m_pText;
            const uint64_t address = ReadExpression();
            m_IsGood = m_IsGood && *m_pText == ']';
            if (!m_IsGood) return 0;
            ++m_pText;
            std::array<uint8_t, sizeof(uint64_t)> bytes;
            m_IsGood = ReadGuestBytes(address, bytes.data(), bytes.size());
            return m_IsGood ? std::bit_cast<uint64_t>(bytes) : 0;
        }
        default: {
            const uint64_t number = ReadNumber();
            return number >= hos_image_base && number < hos_image_end ? hos_img_addr(number) : number;
        }
        }
    }

    uint64_t ReadRoot() {
        const char* const pName = ++m_pText;
        while (*m_pText == '_' || (*m_pText >= 'a' && *m_pText <= 'z') || (*m_pText >= '0' && *m_pText <= '9')) ++m_pText;
        const Root* pRoot = FindRoot(pName, static_cast<size_t>(m_pText - pName));
        const uint64_t value = pRoot ? pRoot->value.load(std::memory_order_relaxed) : 0;
        m_IsGood = m_IsGood && value != 0;
        return value;
    }

    uint64_t ReadNumber() {
        char* pEnd;
        const uint64_t number = std::strtoull(m_pText, &pEnd, 16);
        m_IsGood = m_IsGood && pEnd != m_pText;
        m_pText = pEnd;
        return number;
    }

    const char* m_pText;
    bool m_IsGood = true;
};

/// debug.memfind=<hex>[+<hex>...][@<present>]
struct Search {
    std::vector<uint64_t> values;
    int64_t present = 1200;

    static Search Parse(const char* pText) {
        Search search;
        while (*pText != 0) {
            char* pEnd;
            search.values.push_back(std::strtoull(pText, &pEnd, 16));
            if (*pEnd == '@') search.present = std::atoll(pEnd + 1);
            if (*pEnd != '+') break;
            pText = pEnd + 1;
        }
        return search;
    }
};

/// Each place in the heap's pages in memory, 8-byte aligned, that holds one of the values
void FindValues(const std::vector<uint64_t>& values) {
    constexpr size_t kPage = host::kMemoryPageSize;
    constexpr int kMaxPlaces = 64;
    const int64_t start = host::NowNs();
    const guest::MemoryRange heap = guest::GetMemory().GetHeap();
    std::vector<uint8_t> pages(heap.size / kPage);
    if (host::GetResidentPages(reinterpret_cast<const void*>(heap.base), pages.size() * kPage, pages.data()) != host::Error::None) return;
    int count = 0;
    for (size_t page = 0; page < pages.size() && count < kMaxPlaces; ++page) {
        if ((pages[page] & 1) == 0) continue;
        const auto* pWords = reinterpret_cast<const uint64_t*>(heap.base + page * kPage);
        for (size_t i = 0; i < kPage / sizeof(uint64_t); ++i)
            for (const uint64_t value : values)
                if (pWords[i] == value && count++ < kMaxPlaces)
                    host::Log("memfind: %#llx at %#llx", static_cast<Hex>(value), static_cast<Hex>(reinterpret_cast<uint64_t>(pWords + i)));
    }
    host::Log("memfind: done at present %lld (%d places, %.0f ms)", static_cast<long long>(GetPresentNumber()), count,
              static_cast<double>(host::NowNs() - start) / 1e6);
}

void LogItem(const GuestItem& item) {
    const std::optional<uint64_t> address = EvaluateGuestExpression(item.expression);
    std::array<uint8_t, GuestItem::kMaxSize> bytes;
    if (!address || !ReadGuestBytes(*address, bytes.data(), static_cast<size_t>(item.size))) {
        host::Log("guestlog: %s: not read (%s)", item.expression.c_str(), address ? "not readable" : "a bad expression or pointer");
        return;
    }
    host::Log("guestlog: %s = %#llx: %s", item.expression.c_str(), static_cast<Hex>(*address), FormatGuestBytes(bytes.data(), item.size).c_str());
}

int64_t GetLogPresent() {
    const host::Settings& settings = host::GetSettings();
    for (const auto key : {setting::DBG_DUMP, setting::DBG_BLOCKDUMP, setting::DBG_DRAWLOG})
        if (const char* pPresent = settings.Get(key); *pPresent != 0) return std::atoll(pPresent);
    return -1;
}

}  // namespace

std::vector<GuestItem> ParseGuestItems(const char* pList, int defaultSize) {
    std::vector<GuestItem> items;
    for (std::string rest = pList; !rest.empty();) {
        const size_t comma = rest.find(',');
        std::string text = rest.substr(0, comma);
        rest = comma == std::string::npos ? std::string() : rest.substr(comma + 1);
        std::erase(text, ' ');
        const size_t colon = text.find(':');
        const int size = colon == std::string::npos ? defaultSize : std::atoi(text.c_str() + colon + 1);
        items.push_back({text.substr(0, colon), std::clamp(size, 1, GuestItem::kMaxSize)});
    }
    return items;
}

std::optional<uint64_t> EvaluateGuestExpression(const std::string& expression) { return Reader(expression.c_str()).ReadAll(); }

bool ReadGuestBytes(uint64_t address, uint8_t* pOut, size_t size) {
#ifdef __linux__
    // (it fails where a read would fault)
    const iovec to{pOut, size}, from{reinterpret_cast<uint8_t*>(address), size};
    return process_vm_readv(getpid(), &to, 1, &from, 1, 0) == static_cast<ssize_t>(size);
#else
    if (!guest::GetMemory().Contains(address, size)) return false;
    std::memcpy(pOut, reinterpret_cast<const uint8_t*>(address), size);
    return true;
#endif
}

std::string FormatGuestBytes(const uint8_t* pBytes, int size) {
    std::string text;
    char part[48];
    for (int i = 0; i < size; ++i) {
        std::snprintf(part, sizeof(part), "%s%02x", i != 0 ? " " : "", pBytes[i]);
        text += part;
    }
    for (int i = 0; size % 4 == 0 && i < size; i += 4) {
        uint32_t word;
        float number;
        std::memcpy(&word, pBytes + i, sizeof(word));
        std::memcpy(&number, pBytes + i, sizeof(number));
        std::snprintf(part, sizeof(part), "%s %#x (%g)", i != 0 ? "," : " |", word, static_cast<double>(number));
        text += part;
    }
    return text;
}

GuestWriter GuestWriter::Capture(uintptr_t pc) {
    static const uintptr_t s_Base = host::GetExecutableBase();
    GuestWriter writer{pc - s_Base, {}, "?", GetPresentNumber()};
    guest::Thread::CopyCallFrames(writer.frames, static_cast<int>(std::size(writer.frames)));
    if (const guest::Thread* pSelf = guest::Thread::Current()) writer.pThread = pSelf->GetName();
    return writer;
}

std::string GuestWriter::Format() const {
    char text[256];
    std::snprintf(text, sizeof(text), "exe+%#llx (guest lr %#llx < %#llx < %#llx) on %s at present %lld", static_cast<Hex>(pc), static_cast<Hex>(frames[0]),
                  static_cast<Hex>(frames[1]), static_cast<Hex>(frames[2]), pThread, static_cast<long long>(present));
    return text;
}

void LogGuestMemory() {
    static const std::vector<GuestItem> s_Items = ParseGuestItems(host::GetSettings().Get(setting::DBG_GUESTLOG), 8);
    static const Search s_Search = Search::Parse(host::GetSettings().Get(setting::DBG_MEMFIND));
    static const int64_t s_Present = GetLogPresent();
    const int64_t present = GetPresentNumber();
    if (present == s_Present) std::ranges::for_each(s_Items, LogItem);
    if (!s_Search.values.empty() && present == s_Search.present) FindValues(s_Search.values);
}

}  // namespace ounce

void hos_guest_root_set(const char* name, uint64_t value) {
    for (ounce::Root& root : ounce::s_Roots) {
        if (root.name[0] == 0) std::snprintf(root.name.data(), root.name.size(), "%s", name);
        if (std::strcmp(root.name.data(), name) == 0) return root.value.store(value, std::memory_order_relaxed);
    }
    host::Fatal("more than %zu roots of guest expressions (%s)", ounce::s_Roots.size(), name);
}
