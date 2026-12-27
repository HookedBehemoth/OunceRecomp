#include "vk_passcount.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "host/host_Log.h"
#include "vk_check.h"
#include "vk_device.h"
#include "vk_internal.h"

namespace vk {

namespace {

constexpr uint32_t kQueries = 1u << 14;   // (of a set)
constexpr uint64_t kPresents = 6;         // (that a set is measured over)

struct Counter {
    VkPerformanceCounterKHR info{VK_STRUCTURE_TYPE_PERFORMANCE_COUNTER_KHR};
    VkPerformanceCounterDescriptionKHR text{VK_STRUCTURE_TYPE_PERFORMANCE_COUNTER_DESCRIPTION_KHR};
};
struct Set {
    std::vector<uint32_t> counters;   // (the first counts the GPU's cycles)
    VkQueryPool pool = VK_NULL_HANDLE;
    std::vector<PassLabel> labels;
    std::vector<uint8_t> isUnit;
    std::atomic<uint32_t> next{0};
};
struct Query {
    Set* set;
    uint32_t index;
};

std::vector<Counter> s_Counters;
std::vector<std::unique_ptr<Set>> s_Sets;
std::atomic<uint32_t> s_Current{0};
std::mutex s_Mutex;
std::unordered_map<VkCommandBuffer, Query> s_Open;   // (under s_Mutex)

PFN_vkCmdBeginQuery s_pBegin = nullptr;
PFN_vkCmdEndQuery s_pEnd = nullptr;

template <typename T>
T Load(const char* name) {
    const T f = reinterpret_cast<T>(vkGetDeviceProcAddr(dev.device, name));
    if (!f) host::Fatal("debug.pass_counters: the driver has no %s", name);
    return f;
}

template <typename T>
T LoadOfInstance(const char* name) {
    const T f = reinterpret_cast<T>(get_instance_proc(dev.instance, name));
    if (!f) host::Fatal("debug.pass_counters: the driver has no %s", name);
    return f;
}

VkQueryPoolPerformanceCreateInfoKHR InfoOf(const std::vector<uint32_t>& counters) {
    VkQueryPoolPerformanceCreateInfoKHR info{VK_STRUCTURE_TYPE_QUERY_POOL_PERFORMANCE_CREATE_INFO_KHR};
    info.queueFamilyIndex = dev.queue_family;
    info.counterIndexCount = static_cast<uint32_t>(counters.size());
    info.pCounterIndices = counters.data();
    return info;
}

/// The counters in as few sets as can be counted in one pass each
void MakeSets() {
    const auto pPasses = LoadOfInstance<PFN_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR>("vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR");
    std::vector<uint32_t> left;
    for (uint32_t i = 1; i < s_Counters.size(); ++i) left.push_back(i);
    while (!left.empty()) {
        auto set = std::make_unique<Set>();
        set->counters = {0};
        std::vector<uint32_t> later;
        for (const uint32_t counter : left) {
            set->counters.push_back(counter);
            const VkQueryPoolPerformanceCreateInfoKHR info = InfoOf(set->counters);
            uint32_t passes = 0;
            pPasses(dev.physical, &info, &passes);
            if (passes > 1) set->counters.pop_back(), later.push_back(counter);
        }
        if (later.size() == left.size()) host::Fatal("debug.pass_counters: '%s' takes more than one pass", s_Counters[left[0]].text.name);
        left = std::move(later);
        s_Sets.push_back(std::move(set));
    }
}

void Begin(VkCommandBuffer cb) {   // (s_Mutex held)
    Set& set = *s_Sets[s_Current.load(std::memory_order_relaxed)];
    const uint32_t index = set.next.fetch_add(1, std::memory_order_relaxed);
    if (index >= kQueries) return;
    s_pBegin(cb, set.pool, index, 0);
    s_Open[cb] = {&set, index};
}

/// The open query of the command buffer ended; null: it has none
Set* End(VkCommandBuffer cb, uint32_t& index) {   // (s_Mutex held)
    const auto it = s_Open.find(cb);
    if (it == s_Open.end()) return nullptr;
    const Query query = it->second;
    s_Open.erase(it);
    s_pEnd(cb, query.set->pool, query.index);
    index = query.index;
    return query.set;
}

double ValueOf(const VkPerformanceCounterResultKHR& r, VkPerformanceCounterStorageKHR storage) {
    switch (storage) {
    case VK_PERFORMANCE_COUNTER_STORAGE_INT32_KHR: return r.int32;
    case VK_PERFORMANCE_COUNTER_STORAGE_INT64_KHR: return static_cast<double>(r.int64);
    case VK_PERFORMANCE_COUNTER_STORAGE_UINT32_KHR: return r.uint32;
    case VK_PERFORMANCE_COUNTER_STORAGE_UINT64_KHR: return static_cast<double>(r.uint64);
    case VK_PERFORMANCE_COUNTER_STORAGE_FLOAT32_KHR: return r.float32;
    case VK_PERFORMANCE_COUNTER_STORAGE_FLOAT64_KHR: return r.float64;
    default: return 0;
    }
}

/// The counter of the name; the driver's own order is not relied on
uint32_t Find(const char* name) {
    for (uint32_t i = 0; i < s_Counters.size(); ++i)
        if (!std::strcmp(s_Counters[i].text.name, name)) return i;
    host::Fatal("debug.pass_counters: the driver has no counter '%s'", name);
}

bool IsRatio(uint32_t counter) { return s_Counters[counter].info.unit == VK_PERFORMANCE_COUNTER_UNIT_PERCENTAGE_KHR; }

}  // namespace

bool passcount_asked() {
    static const bool asked = dbg(SET_DBG_PASS_COUNTERS);
    return asked;
}

void passcount_device_extensions(const std::vector<VkExtensionProperties>& have, std::vector<const char*>& want, void**& tail) {
    if (!passcount_asked()) return;
    const auto isIt = [](const VkExtensionProperties& e) { return !std::strcmp(e.extensionName, VK_KHR_PERFORMANCE_QUERY_EXTENSION_NAME); };
    if (std::none_of(have.begin(), have.end(), isIt)) host::Fatal("debug.pass_counters: the driver has no %s", VK_KHR_PERFORMANCE_QUERY_EXTENSION_NAME);
    want.push_back(VK_KHR_PERFORMANCE_QUERY_EXTENSION_NAME);
    static VkPhysicalDevicePerformanceQueryFeaturesKHR features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PERFORMANCE_QUERY_FEATURES_KHR};
    features.performanceCounterQueryPools = VK_TRUE;
    *tail = &features;
    tail = &features.pNext;
}

void passcount_init() {
    if (!passcount_asked()) return;
    s_pBegin = Load<PFN_vkCmdBeginQuery>("vkCmdBeginQuery");
    s_pEnd = Load<PFN_vkCmdEndQuery>("vkCmdEndQuery");
    const auto pCounters = LoadOfInstance<PFN_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR>("vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR");
    uint32_t n = 0;
    pCounters(dev.physical, dev.queue_family, &n, nullptr, nullptr);
    std::vector<VkPerformanceCounterKHR> infos(n, {VK_STRUCTURE_TYPE_PERFORMANCE_COUNTER_KHR});
    std::vector<VkPerformanceCounterDescriptionKHR> texts(n, {VK_STRUCTURE_TYPE_PERFORMANCE_COUNTER_DESCRIPTION_KHR});
    pCounters(dev.physical, dev.queue_family, &n, infos.data(), texts.data());
    for (uint32_t i = 0; i < n; ++i) s_Counters.push_back({infos[i], texts[i]});
    if (n < 2 || infos[0].unit != VK_PERFORMANCE_COUNTER_UNIT_CYCLES_KHR) host::Fatal("debug.pass_counters: the first of the driver's %u counters counts no cycles", n);
    // (for the process: a command buffer with such a query is recorded and run only while it is held)
    VkAcquireProfilingLockInfoKHR lock{VK_STRUCTURE_TYPE_ACQUIRE_PROFILING_LOCK_INFO_KHR};
    lock.timeout = UINT64_MAX;
    if (Load<PFN_vkAcquireProfilingLockKHR>("vkAcquireProfilingLockKHR")(dev.device, &lock) != VK_SUCCESS) host::Fatal("debug.pass_counters: the profiling lock was not given");
    MakeSets();
    for (const auto& set : s_Sets) {
        const VkQueryPoolPerformanceCreateInfoKHR info = InfoOf(set->counters);
        VkQueryPoolCreateInfo ci{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, &info};
        ci.queryType = VK_QUERY_TYPE_PERFORMANCE_QUERY_KHR;
        ci.queryCount = kQueries;
        if (Load<PFN_vkCreateQueryPool>("vkCreateQueryPool")(dev.device, &ci, nullptr, &set->pool) != VK_SUCCESS) host::Fatal("debug.pass_counters: a query pool was not made");
        Load<PFN_vkResetQueryPool>("vkResetQueryPool")(dev.device, set->pool, 0, kQueries);
        set->labels.resize(kQueries), set->isUnit.resize(kQueries);
    }
}

uint64_t passcount_presents() { return kPresents * s_Sets.size(); }

void passcount_top(VkCommandBuffer cb) {
    const std::lock_guard lock(s_Mutex);
    Begin(cb);
}

void passcount_end(VkCommandBuffer cb, const PassLabel& l) {
    const std::lock_guard lock(s_Mutex);
    uint32_t index = 0;
    Set* const set = End(cb, index);
    if (!set) return;   // (a task step's own command buffer: its caller's query has it)
    set->labels[index] = l, set->isUnit[index] = 1;
    Begin(cb);
}

void passcount_bottom(VkCommandBuffer cb) {
    const std::lock_guard lock(s_Mutex);
    uint32_t index = 0;
    End(cb, index);
}

void passcount_present(uint64_t n) {
    s_Current.store(static_cast<uint32_t>(std::min<uint64_t>(n / kPresents, s_Sets.size() - 1)), std::memory_order_relaxed);
}

void passcount_write() {
    struct Sum {
        PassLabel label;
        uint64_t units = 0;            // (of the first set)
        std::vector<double> values;    // (by counter; a ratio's times its unit's cycles)
    };
    std::map<uint64_t, Sum> sums;
    std::map<uint64_t, std::vector<double>> cyclesOf;
    const auto pResults = Load<PFN_vkGetQueryPoolResults>("vkGetQueryPoolResults");
    const uint32_t all = Find("Instructions"), vector = Find("VALU Instructions");
    uint32_t lost = 0, missing = 0, disturbed = 0;   // (disturbed: a part above its whole; seen now and then over a whole run)
    for (size_t s = 0; s < s_Sets.size(); ++s) {
        const Set& set = *s_Sets[s];
        const uint32_t n = std::min(set.next.load(), kQueries);
        lost += set.next.load() - n;
        std::vector<VkPerformanceCounterResultKHR> r(set.counters.size());
        for (uint32_t i = 0; i < n; ++i) {
            if (!set.isUnit[i]) continue;
            if (pResults(dev.device, set.pool, i, 1, r.size() * sizeof r[0], r.data(), r.size() * sizeof r[0], 0) != VK_SUCCESS) {
                ++missing;
                continue;
            }
            const uint64_t key = passtime_key(set.labels[i]);
            Sum& sum = sums[key];
            if (sum.values.empty()) sum.label = set.labels[i], sum.values.resize(s_Counters.size()), cyclesOf[key].resize(s_Sets.size());
            sum.units += s == 0;
            std::vector<double> values(s_Counters.size());
            for (size_t c = 0; c < r.size(); ++c) values[set.counters[c]] = ValueOf(r[c], s_Counters[set.counters[c]].info.storage);
            disturbed += values[vector] > values[all] && std::ranges::count(set.counters, all) && std::ranges::count(set.counters, vector);
            const double unitCycles = values[0];
            cyclesOf[key][s] += unitCycles;
            for (size_t c = 0; c < r.size(); ++c) {
                const uint32_t counter = set.counters[c];
                if (counter == 0 && s != 0) continue;
                sum.values[counter] += values[counter] * (IsRatio(counter) ? unitCycles : 1.0);
            }
        }
    }
    FILE* f = std::fopen("passcounters.csv", "w");
    if (!f) host::Fatal("debug.pass_counters: passcounters.csv cannot be written");
    std::fprintf(f, "# a present; ratios over a pass's cycles. presents a set=%llu lost=%u missing=%u disturbed=%u; sets:", (unsigned long long)kPresents, lost, missing, disturbed);
    for (const auto& set : s_Sets) {
        for (const uint32_t c : set->counters) std::fprintf(f, " %u", c);
        std::fprintf(f, ";");
    }
    std::fprintf(f, "\nwhat,kind,rt,w,h,targets,format,depth,pass_key,prog,units");
    for (const Counter& c : s_Counters) std::fprintf(f, ",%s", c.text.name);
    std::fprintf(f, "\n");
    std::vector<size_t> setOf(s_Counters.size());
    for (size_t s = s_Sets.size(); s-- > 0;)
        for (const uint32_t c : s_Sets[s]->counters) setOf[c] = s;
    for (const auto& [key, sum] : sums) {
        const PassLabel& l = sum.label;
        std::fprintf(f, "%s,%u,%u,%u,%u,%u,%d,%d,%#llx,%016llx,%.2f", passtime_name(l.what), l.kind, l.rt, l.w, l.h, l.targets, l.format, l.depth,
                     (unsigned long long)l.pass_key, (unsigned long long)l.prog, (double)sum.units / kPresents);
        for (uint32_t c = 0; c < s_Counters.size(); ++c) {
            const double by = IsRatio(c) ? std::max(cyclesOf[key][setOf[c]], 1.0) : (double)kPresents;
            std::fprintf(f, ",%.6g", sum.values[c] / by);
        }
        std::fprintf(f, "\n");
    }
    std::fclose(f);
    logf("direct: pass counters: %zu passes, %zu sets of %zu counters, %u queries lost, %u without a result, %u disturbed%s; passcounters.csv written",
         sums.size(), s_Sets.size(), s_Counters.size(), lost, missing, disturbed, disturbed ? ": MEASURE AGAIN" : "");
}

}  // namespace vk
