// A texture's pages are read-only while it lives. The first write to a page faults: it is noted by texture and writer, and the page
// is writable again; every 2 s all are closed again, so later writers are seen too. A thread logs what is new
#include "ounce/ounce_TextureWatch.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

#include "guest/guest_Memory.h"
#include "host/host_Clock.h"
#include "host/host_Fault.h"
#include "host/host_Log.h"
#include "host/host_Memory.h"
#include "host/host_Mutex.h"
#include "host/host_Thread.h"
#include "nn/util/util_BitUtil.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce_GuestExpression.h"
#include "ounce_PresentNumber.h"
#include "vk_Texture.h"
#include "vk_address_map.h"

namespace ounce {

namespace {

using Hex = unsigned long long;

constexpr uint64_t kPage = host::kMemoryPageSize;

class TextureWatch {
public:
    TextureWatch();
    void Add(const vk::Texture& texture, const char* pMaker);
    void Remove(const vk::Texture& texture);
    void Open(uint64_t address, uint64_t size, const char* pPath);
    void LogSummary() const;

private:
    struct Entry {
        std::atomic<uint64_t> begin{0};   ///< the storage; 0: never used
        std::atomic<uint64_t> end{0};
        std::atomic<bool> isAlive{false};
        uint64_t serial;
        vk::TextureShape shape;
        const char* pMaker;
        int64_t present;

        /// The pages of the storage meet [low, high)
        bool Meets(uint64_t low, uint64_t high) const {
            return isAlive.load(std::memory_order_acquire) && low < nn::util::AlignUp(end.load(), kPage) && high > nn::util::AlignDown(begin.load(), kPage);
        }
        bool Holds(uint64_t low, uint64_t high) const { return low < end && high > begin; }
        void Protect(host::Protection protection) const { host::ProtectMemory(reinterpret_cast<uint8_t*>(begin.load()), end - begin, protection); }
    };
    /// A texture and one of its writers
    struct Finding {
        std::atomic<uint64_t> key{0};   ///< the entry and the writer's place
        std::atomic<bool> isWritten{false};
        bool isLogged = false;
        uint64_t address;
        GuestWriter writer;
    };
    static constexpr int kPlaceBits = 40;   ///< of a finding's key

    host::FaultAnswer OnFault(const host::Fault& fault);
    void Note(size_t entry, uint64_t address, const GuestWriter& writer);
    void Run();
    void LogFindings();

    std::array<Entry, 65536> m_Entries{};
    std::atomic<size_t> m_Count{0};    ///< used from the first on
    host::ReaderWriterLock m_Lock;     ///< the entries; the fault's handler does not take it
    std::array<Finding, 4096> m_Findings{};
    std::atomic<int64_t> m_Faults{0}, m_Outside{0}, m_NotKept{0}, m_FileReads{0};
};

TextureWatch* GetWatch() {
    static const bool s_IsOn = host::GetSettings().Get(setting::DBG_TEXWATCH);
    if (!s_IsOn) return nullptr;
    static TextureWatch s_Watch;
    return &s_Watch;
}

TextureWatch::TextureWatch() {
    host::AddFaultHandler([](const host::Fault& fault, uintptr_t data) { return reinterpret_cast<TextureWatch*>(data)->OnFault(fault); },
                          reinterpret_cast<uintptr_t>(this), host::FaultOrder::First);
    host::ThreadRef::StartMethod<&TextureWatch::Run>(this, 0, "texwatch");
    host::Log("texwatch: CPU writes into texture storage are watched (debug.texwatch; writers named as exe+offset: tools/re/samap.py)");
}

void TextureWatch::Add(const vk::Texture& texture, const char* pMaker) {
    if (texture.GetTarget() == nvn::TextureTarget::TargetBuffer || texture.GetStorageSize() == 0) return;
    const auto begin = reinterpret_cast<uint64_t>(vk::GetCpuPointer(texture.GetGpuAddress()));
    if (begin == 0) return;   // (in a virtual pool, or in none)
    const host::ScopedWriteLock lock(m_Lock);
    const size_t count = m_Count;
    const auto place = std::find_if(m_Entries.begin(), m_Entries.begin() + count, [](const Entry& entry) { return !entry.isAlive; });
    if (place == m_Entries.end()) host::Fatal("texwatch: more than %zu textures", m_Entries.size());
    Entry& entry = *place;
    entry.begin = begin;
    entry.end = begin + texture.GetStorageSize();
    entry.serial = texture.GetSerial();
    entry.shape = texture.GetShape();
    entry.pMaker = pMaker;
    entry.present = GetPresentNumber();
    entry.isAlive.store(true, std::memory_order_release);
    if (place == m_Entries.begin() + count) m_Count.store(count + 1, std::memory_order_release);
    entry.Protect(host::Protection::Read);
}

/// (the entry is used again by a later texture: a finding is logged within half a second, normally before that)
void TextureWatch::Remove(const vk::Texture& texture) {
    const host::ScopedWriteLock lock(m_Lock);
    for (size_t i = 0; i < m_Count; ++i) {
        Entry& entry = m_Entries[i];
        if (!entry.isAlive || entry.serial != texture.GetSerial()) continue;
        entry.isAlive = false;
        entry.Protect(host::Protection::ReadWrite);
        return;
    }
}

void TextureWatch::Open(uint64_t address, uint64_t size, const char* pPath) {
    const host::ScopedReadLock lock(m_Lock);
    for (size_t i = 0; i < m_Count; ++i) {
        const Entry& entry = m_Entries[i];
        if (!entry.Meets(address, address + size)) continue;
        if (entry.Holds(address, address + size) && ++m_FileReads <= 40) {
            host::Log("texwatch: a file read into texture %#llx %ux%ux%u NVN format %#x: %s, %llu bytes to %#llx", static_cast<Hex>(entry.begin), entry.shape.width,
                      entry.shape.height, entry.shape.depth, static_cast<uint32_t>(entry.shape.format), pPath, static_cast<Hex>(size), static_cast<Hex>(address));
        }
    }
    host::ProtectMemory(reinterpret_cast<uint8_t*>(address), size, host::Protection::ReadWrite);
}

host::FaultAnswer TextureWatch::OnFault(const host::Fault& fault) {
    if (fault.kind != host::FaultKind::Access || !fault.isWrite) return host::FaultAnswer::Pass;
    const uint64_t page = nn::util::AlignDown<uint64_t>(fault.address, kPage);
    const GuestWriter writer = GuestWriter::Capture(fault.pc);
    bool isWatched = false, isInside = false;
    for (size_t i = 0; i < m_Count.load(std::memory_order_acquire); ++i) {
        if (!m_Entries[i].Meets(page, page + kPage)) continue;
        isWatched = true;
        if (!m_Entries[i].Holds(fault.address, fault.address + 1)) continue;
        isInside = true;
        Note(i, fault.address, writer);
    }
    if (!isWatched) return host::FaultAnswer::Pass;
    ++m_Faults;
    if (!isInside) ++m_Outside;
    host::ProtectMemory(reinterpret_cast<uint8_t*>(page), kPage, host::Protection::ReadWrite);
    return host::FaultAnswer::Resume;
}

void TextureWatch::Note(size_t entry, uint64_t address, const GuestWriter& writer) {
    const uint64_t key = (static_cast<uint64_t>(entry) + 1) << kPlaceBits | (writer.pc & ((1ull << kPlaceBits) - 1));
    const size_t start = static_cast<size_t>((key ^ key >> 23) * 2654435761u) % m_Findings.size();
    for (size_t i = 0; i < m_Findings.size(); ++i) {
        Finding& finding = m_Findings[(start + i) % m_Findings.size()];
        uint64_t held = 0;
        if (finding.key.compare_exchange_strong(held, key, std::memory_order_acq_rel)) {
            finding.address = address;
            finding.writer = writer;
            finding.isWritten.store(true, std::memory_order_release);
            return;
        }
        if (held == key) return;
    }
    ++m_NotKept;
}

void TextureWatch::LogFindings() {
    for (Finding& finding : m_Findings) {
        if (finding.isLogged || !finding.isWritten.load(std::memory_order_acquire)) continue;
        finding.isLogged = true;
        const Entry& entry = m_Entries[(finding.key >> kPlaceBits) - 1];
        const vk::TextureShape& shape = entry.shape;
        const uint64_t begin = entry.begin;
        host::Log("texwatch: texture %#llx (+%#llx) %ux%ux%u, %u levels, NVN format %#x, target %u, flags %#x, stride %u, %llu bytes (serial %llu, made by %s at "
                  "present %lld) written by %s",
                  static_cast<Hex>(begin), static_cast<Hex>(finding.address - begin), shape.width, shape.height, shape.depth, shape.levels,
                  static_cast<uint32_t>(shape.format), static_cast<uint32_t>(shape.target), static_cast<uint32_t>(shape.flags),
                  vk::IsLinear(shape) ? vk::GetLinearStride(shape) : 0u, static_cast<Hex>(entry.end - begin), static_cast<Hex>(entry.serial), entry.pMaker,
                  static_cast<long long>(entry.present), finding.writer.Format().c_str());
    }
}

void TextureWatch::Run() {
    for (int i = 0;; ++i) {
        host::SleepNs(500000000);
        LogFindings();
        if (i % 4 != 0) continue;
        const host::ScopedReadLock lock(m_Lock);
        for (size_t k = 0; k < m_Count; ++k)
            if (m_Entries[k].isAlive) m_Entries[k].Protect(host::Protection::Read);
    }
}

void TextureWatch::LogSummary() const {
    const auto findings = std::ranges::count_if(m_Findings, [](const Finding& finding) { return finding.key != 0; });
    host::Log("texwatch: %zu textures' places, %lld faults (%lld outside a texture), %lld textures and writers (%lld not kept), %lld file reads into one", m_Count.load(),
              static_cast<long long>(m_Faults), static_cast<long long>(m_Outside), static_cast<long long>(findings), static_cast<long long>(m_NotKept),
              static_cast<long long>(m_FileReads));
}

}  // namespace

void WatchTexture(const vk::Texture& texture, const char* pMaker) {
    if (TextureWatch* pWatch = GetWatch()) pWatch->Add(texture, pMaker);
}
void UnwatchTexture(const vk::Texture& texture) {
    if (TextureWatch* pWatch = GetWatch()) pWatch->Remove(texture);
}
void OpenTexturesForRead(uint64_t address, uint64_t size, const char* pPath) {
    if (TextureWatch* pWatch = GetWatch()) pWatch->Open(address, size, pPath);
}
void ReportTextureWatch() {
    if (GetPresentNumber() % 600 != 0) return;
    if (const TextureWatch* pWatch = GetWatch()) pWatch->LogSummary();
}

}  // namespace ounce
