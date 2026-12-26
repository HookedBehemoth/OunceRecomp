#include "ounce_GuestExpression.h"

#include <algorithm>
#include <array>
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
#include "host/host_Log.h"
#include "host/host_Module.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce_PresentNumber.h"
#include "vk_address_map.h"

namespace ounce {

namespace {

using Hex = unsigned long long;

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

}  // namespace ounce
