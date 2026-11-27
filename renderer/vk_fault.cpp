// A lost device's evidence (vk_fault.h).
#include "vk_fault.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "vk_internal.h"

namespace hsd {

namespace {

constexpr uint32_t kRing = 1u << 18;   // (bind and unbind reports kept; the oldest overwritten)

struct Event {
    std::atomic<uint64_t> seq{0};   // (the report's number + 1; 0: never used)
    uint64_t ns = 0, present = 0, handle = 0, base = 0, size = 0;
    uint32_t object_type = 0, binding = 0, flags = 0;
};

bool on = false;
bool have_binding = false, have_fault = false;
Event* ring = nullptr;
std::atomic<uint64_t> next{0};
std::atomic<bool> written{false};
VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
PFN_vkGetDeviceFaultInfoEXT pFaultInfo = nullptr;
VkPhysicalDeviceAddressBindingReportFeaturesEXT f_binding{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ADDRESS_BINDING_REPORT_FEATURES_EXT};
VkPhysicalDeviceFaultFeaturesEXT f_fault{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT};
const auto t0 = std::chrono::steady_clock::now();

/// (fault_present_note) the presents' blits, newest last
struct Blit {
    std::atomic<uint64_t> seq{0};
    uint64_t number = 0, present = 0, image = 0, dst = 0, ns = 0;
    uint32_t w = 0, h = 0;
};
constexpr uint32_t kBlits = 32;
/// (fault_submit_note) the queue submissions, newest last
struct Submit {
    std::atomic<uint64_t> seq{0};
    const char* what = "";
    uint64_t present = 0, first = 0, last = 0, cb0 = 0, ns = 0;
    uint32_t chunks = 0, cbs = 0;
};
constexpr uint32_t kSubmits = 16;
Submit submits[kSubmits];
std::atomic<uint64_t> submit_next{0};
Blit blits[kBlits];
std::atomic<uint64_t> blit_next{0};

/// The low 48 bits: the driver's addresses are sign-extended, the kernel's are not
constexpr uint64_t va(uint64_t a) { return a & 0xffffffffffffull; }

VKAPI_ATTR VkBool32 VKAPI_CALL on_binding(VkDebugUtilsMessageSeverityFlagBitsEXT, VkDebugUtilsMessageTypeFlagsEXT types,
                                          const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
    if (!(types & VK_DEBUG_UTILS_MESSAGE_TYPE_DEVICE_ADDRESS_BINDING_BIT_EXT) || !data) return VK_FALSE;
    const VkDeviceAddressBindingCallbackDataEXT* b = nullptr;
    for (auto* p = (const VkBaseInStructure*)data->pNext; p; p = p->pNext)
        if (p->sType == VK_STRUCTURE_TYPE_DEVICE_ADDRESS_BINDING_CALLBACK_DATA_EXT) b = (const VkDeviceAddressBindingCallbackDataEXT*)p;
    if (!b) return VK_FALSE;
    const uint64_t s = next.fetch_add(1, std::memory_order_relaxed);
    Event& e = ring[s % kRing];
    e.seq.store(0, std::memory_order_relaxed);
    e.ns = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
    e.present = present_count();
    e.handle = data->objectCount ? data->pObjects[0].objectHandle : 0;
    e.object_type = data->objectCount ? (uint32_t)data->pObjects[0].objectType : 0;
    e.base = b->baseAddress, e.size = b->size, e.binding = (uint32_t)b->bindingType, e.flags = b->flags;
    e.seq.store(s + 1, std::memory_order_release);
    return VK_FALSE;
}

/// The ring, oldest first, to gpu_fault_ring.tsv (the working directory is the run folder); once
void write_ring() {
    if (!ring || written.exchange(true)) return;
    FILE* f = std::fopen("gpu_fault_ring.tsv", "w");
    if (!f) return;
    std::fprintf(f, "seq\tns\tpresent\tbinding\tobject_type\thandle\tbase\tsize\tflags\n");
    const uint64_t n = next.load(std::memory_order_acquire);
    for (uint64_t s = n > kRing ? n - kRing : 0; s < n; s++) {
        const Event& e = ring[s % kRing];
        if (e.seq.load(std::memory_order_acquire) != s + 1) continue;
        std::fprintf(f, "%llu\t%llu\t%llu\t%s\t%u\t%#llx\t%#llx\t%#llx\t%#x\n", (unsigned long long)s, (unsigned long long)e.ns,
                     (unsigned long long)e.present, e.binding == VK_DEVICE_ADDRESS_BINDING_TYPE_BIND_EXT ? "bind" : "unbind", e.object_type,
                     (unsigned long long)e.handle, (unsigned long long)va(e.base), (unsigned long long)e.size, e.flags);
    }
    std::fclose(f);
}

/// The ring's newest bind and unbind of a range that holds address a (its low 48 bits), logged
void ranges_at(uint64_t a, const char* what) {
    const uint64_t n = next.load(std::memory_order_acquire);
    int found = 0;
    for (uint64_t s = n; s-- > (n > kRing ? n - kRing : 0) && found < 6;) {
        const Event& e = ring[s % kRing];
        if (e.seq.load(std::memory_order_acquire) != s + 1) continue;
        if (va(a) < va(e.base) || va(a) >= va(e.base) + e.size) continue;
        found++;
        logf("direct: fault: %s %#llx is in %s #%llu at present %llu: object type %u handle %#llx range %#llx+%#llx flags %#x", what,
             (unsigned long long)va(a), e.binding == VK_DEVICE_ADDRESS_BINDING_TYPE_BIND_EXT ? "bind" : "unbind", (unsigned long long)s,
             (unsigned long long)e.present, e.object_type, (unsigned long long)e.handle, (unsigned long long)va(e.base),
             (unsigned long long)e.size, e.flags);
    }
    if (!found) logf("direct: fault: %s %#llx is in no range of the ring (%llu reports)", what, (unsigned long long)va(a), (unsigned long long)n);
}

/// The ring's newest bind and unbind of an object handle, logged
void handle_events(uint64_t handle, const char* what) {
    const uint64_t n = next.load(std::memory_order_acquire);
    bool b = false, u = false;
    for (uint64_t s = n; s-- > (n > kRing ? n - kRing : 0) && !(b && u);) {
        const Event& e = ring[s % kRing];
        if (e.seq.load(std::memory_order_acquire) != s + 1 || e.handle != handle) continue;
        const bool bind = e.binding == VK_DEVICE_ADDRESS_BINDING_TYPE_BIND_EXT;
        if (bind ? b : u) continue;
        (bind ? b : u) = true;
        logf("direct: fault: %s: %s #%llu at present %llu: object type %u range %#llx+%#llx", what, bind ? "bind" : "unbind",
             (unsigned long long)s, (unsigned long long)e.present, e.object_type, (unsigned long long)va(e.base), (unsigned long long)e.size);
    }
    if (!b && !u) logf("direct: fault: %s: no bind or unbind of it in the ring", what);
}

void on_abort(int sig) {
    write_ring();
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}

}  // namespace

void fault_device_extensions(const std::vector<VkExtensionProperties>& exts, std::vector<const char*>& want, void**& tail) {
    const char* e = std::getenv("HOOKSHOT_GPU_FAULT");
    if (!(on = e && *e && *e != '0')) return;
    for (const auto& x : exts) {
        if (!std::strcmp(x.extensionName, VK_EXT_DEVICE_ADDRESS_BINDING_REPORT_EXTENSION_NAME)) have_binding = true;
        if (!std::strcmp(x.extensionName, VK_EXT_DEVICE_FAULT_EXTENSION_NAME)) have_fault = true;
    }
    if (have_binding) want.push_back(VK_EXT_DEVICE_ADDRESS_BINDING_REPORT_EXTENSION_NAME), *tail = &f_binding, tail = (void**)&f_binding.pNext;
    if (have_fault) want.push_back(VK_EXT_DEVICE_FAULT_EXTENSION_NAME), *tail = &f_fault, tail = (void**)&f_fault.pNext;
    logf("direct: fault: on (HOOKSHOT_GPU_FAULT): %s %s, %s %s", VK_EXT_DEVICE_ADDRESS_BINDING_REPORT_EXTENSION_NAME, have_binding ? "present" : "MISSING",
         VK_EXT_DEVICE_FAULT_EXTENSION_NAME, have_fault ? "present" : "MISSING");
}

void fault_instance_made(VkInstance instance) {
    const char* e = std::getenv("HOOKSHOT_GPU_FAULT");
    if (!(e && *e && *e != '0')) return;
    auto make = (PFN_vkCreateDebugUtilsMessengerEXT)get_instance_proc(instance, "vkCreateDebugUtilsMessengerEXT");
    VkDebugUtilsMessengerCreateInfoEXT ci{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    ci.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT;
    ci.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_DEVICE_ADDRESS_BINDING_BIT_EXT;
    ci.pfnUserCallback = on_binding;
    ring = new Event[kRing];
    const VkResult r = make ? make(instance, &ci, nullptr, &messenger) : VK_ERROR_EXTENSION_NOT_PRESENT;
    logf("direct: fault: the binding messenger %s (VkResult %d); ring of %u reports", r == VK_SUCCESS ? "made" : "NOT made", (int)r, kRing);
}

void fault_device_made() {
    if (!on) return;
    if (have_fault && f_fault.deviceFault) pFaultInfo = (PFN_vkGetDeviceFaultInfoEXT)vkGetDeviceProcAddr(dev.device, "vkGetDeviceFaultInfoEXT");
    logf("direct: fault: binding reports %s, fault info %s", have_binding && f_binding.reportAddressBinding ? "on" : "off",
         pFaultInfo ? "on" : "off");
    struct sigaction sa{};
    sa.sa_handler = on_abort;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGABRT, &sa, nullptr);
}

void fault_report(const char* why) {
    if (!on) return;
    logf("direct: fault: the device is lost at %s (present %llu): %llu binding reports", why, (unsigned long long)present_count(),
         (unsigned long long)next.load());
    if (pFaultInfo) {
        VkDeviceFaultCountsEXT counts{VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT};
        if (pFaultInfo(dev.device, &counts, nullptr) >= 0) {
            std::vector<VkDeviceFaultAddressInfoEXT> addrs(counts.addressInfoCount);
            std::vector<VkDeviceFaultVendorInfoEXT> vendor(counts.vendorInfoCount);
            VkDeviceFaultInfoEXT info{VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT};
            info.pAddressInfos = addrs.data(), info.pVendorInfos = vendor.data();
            counts.vendorBinarySize = 0;
            const VkResult r = pFaultInfo(dev.device, &counts, &info);
            logf("direct: fault: the driver (VkResult %d): %s; %u addresses, %u vendor entries", (int)r, info.description,
                 counts.addressInfoCount, counts.vendorInfoCount);
            for (uint32_t i = 0; i < counts.addressInfoCount; i++) {
                char what[64];
                std::snprintf(what, sizeof what, "address %u (type %d, precision %#llx)", i, (int)addrs[i].addressType,
                              (unsigned long long)addrs[i].addressPrecision);
                ranges_at(addrs[i].reportedAddress, what);
            }
            for (uint32_t i = 0; i < counts.vendorInfoCount; i++)
                logf("direct: fault: vendor %u: %s code %#llx data %#llx", i, vendor[i].description, (unsigned long long)vendor[i].vendorFaultCode,
                     (unsigned long long)vendor[i].vendorFaultData);
        }
    }
    {   // (the presents' blits: what the Presentation Thread's command buffers read, oldest first)
        const uint64_t n = blit_next.load(std::memory_order_acquire);
        for (uint64_t s = n > kBlits ? n - kBlits : 0; s < n; s++) {
            const Blit& b = blits[s % kBlits];
            if (b.seq.load(std::memory_order_acquire) != s + 1) continue;
            char what[160];
            std::snprintf(what, sizeof what, "present blit %llu (game present %llu, %.3f s): source image %#llx %ux%u into %#llx",
                          (unsigned long long)b.number, (unsigned long long)b.present, (double)b.ns / 1e9, (unsigned long long)b.image, b.w,
                          b.h, (unsigned long long)b.dst);
            if (b.image) handle_events(b.image, what);
            else logf("direct: fault: %s", what);
        }
    }
    {   // (the last submissions; the first whose last value the GPU did not reach holds the faulting work)
        uint64_t done = 0;
        const VkResult r = vkGetSemaphoreCounterValue(dev.device, timeline_semaphore(), &done);
        logf("direct: fault: the timeline reached %llu (VkResult %d); the last submissions, oldest first:", (unsigned long long)done, (int)r);
        const uint64_t n = submit_next.load(std::memory_order_acquire);
        for (uint64_t s = n > kSubmits ? n - kSubmits : 0; s < n; s++) {
            const Submit& b = submits[s % kSubmits];
            if (b.seq.load(std::memory_order_acquire) != s + 1) continue;
            logf("direct: fault: submit %llu (%s, present %llu, %.3f s): values %llu..%llu, %u chunks, %u command buffers (first %#llx)%s",
                 (unsigned long long)s, b.what, (unsigned long long)b.present, (double)b.ns / 1e9, (unsigned long long)b.first,
                 (unsigned long long)b.last, b.chunks, b.cbs, (unsigned long long)b.cb0,
                 b.last && b.last > done && (b.first <= done + 1) ? ": NOT reached, the first such" : b.last > done ? ": not reached" : "");
        }
    }
    mem_fault_snapshot();
    if (const char* a = std::getenv("HOOKSHOT_GPU_FAULT_AT"))   // (an address from the kernel's log, to look up as well)
        ranges_at(std::strtoull(a, nullptr, 0), "the given address");
    write_ring();
}

void fault_note(uint32_t object_type, uint64_t handle, uint64_t base, uint64_t size, bool bind) {
    if (!on || !ring) return;
    const uint64_t s = next.fetch_add(1, std::memory_order_relaxed);
    Event& e = ring[s % kRing];
    e.seq.store(0, std::memory_order_relaxed);
    e.ns = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
    e.present = present_count();
    e.handle = handle, e.object_type = object_type, e.base = base, e.size = size;
    e.binding = bind ? VK_DEVICE_ADDRESS_BINDING_TYPE_BIND_EXT : VK_DEVICE_ADDRESS_BINDING_TYPE_UNBIND_EXT, e.flags = 0x80000000u;
    e.seq.store(s + 1, std::memory_order_release);
}

void fault_present_note(uint64_t number, uint64_t image, uint32_t w, uint32_t h, uint64_t dst) {
    if (!on) return;
    const uint64_t s = blit_next.fetch_add(1, std::memory_order_relaxed);
    Blit& b = blits[s % kBlits];
    b.seq.store(0, std::memory_order_relaxed);
    b.number = number, b.present = present_count(), b.image = image, b.dst = dst, b.w = w, b.h = h;
    b.ns = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
    b.seq.store(s + 1, std::memory_order_release);
}

bool fault_on() { return on; }

void fault_submit_note(const char* what, uint64_t first_value, uint64_t last_value, uint32_t chunks, uint32_t cbs, uint64_t cb0) {
    if (!on) return;
    const uint64_t s = submit_next.fetch_add(1, std::memory_order_relaxed);
    Submit& b = submits[s % kSubmits];
    b.seq.store(0, std::memory_order_relaxed);
    b.what = what, b.present = present_count(), b.first = first_value, b.last = last_value, b.chunks = chunks, b.cbs = cbs, b.cb0 = cb0;
    b.ns = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
    b.seq.store(s + 1, std::memory_order_release);
}

}  // namespace hsd
