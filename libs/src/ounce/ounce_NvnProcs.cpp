#include "ounce/ounce_NvnProcs.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "a64.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "vk_Device.h"

namespace ounce {

namespace {

using Hex = unsigned long long;

/// More than the names NVN has
constexpr int kMaxProcs = 0x400;
constinit host::Mutex s_Mutex;
constinit const char* s_pNames[kMaxProcs]{};   ///< by the order asked for
constinit int s_Count = 0;
constinit std::atomic<NvnProcHook> s_Hook{nullptr};

/// What a body of the game's asks the device: it reads the game's memory and the arguments alone
bool AnswerForDevice(const char* pName, guest::Context& context) {
    uint64_t* x = context.x;
    const auto is = [&](const char* pWhat) { return std::strcmp(pName, pWhat) == 0; };
    if (is("nvnDeviceGetInteger")) {
        *reinterpret_cast<int32_t*>(x[2]) = vk::GetDeviceInteger(static_cast<nn::gfx::DeviceInfo>(x[1]));
    } else if (is("nvnDeviceGetTimestampInNanoseconds")) {
        x[0] = reinterpret_cast<const vk::CounterData*>(x[1])->GetNanoseconds();
    } else if (is("nvnDeviceGetSeparateTextureHandle") || is("nvnDeviceGetTexelFetchHandle")) {
        x[0] = static_cast<uint64_t>(static_cast<int32_t>(x[1]));
    } else if (is("nvnDeviceGetSeparateSamplerHandle")) {   // (a handle: the texture's id in 20 bits, the sampler's above)
        x[0] = static_cast<uint64_t>(static_cast<int32_t>(x[1])) << 20;
    } else {
        return false;
    }
    return true;
}

void CallProc(int index, guest::Context* pContext) {
    const char* pName = s_pNames[index];
    const NvnProcHook hook = s_Hook.load(std::memory_order_acquire);
    if (hook != nullptr && hook(pName, pContext)) return;
    if (AnswerForDevice(pName, *pContext)) return;
    const uint64_t* x = pContext->x;
    host::Fatal("the game called NVN's %s, which nothing implements (x0 %#llx x1 %#llx x2 %#llx)", pName, static_cast<Hex>(x[0]),
                static_cast<Hex>(x[1]), static_cast<Hex>(x[2]));
}

/// A function of its own for each name: the game calls a proc by nothing but its pointer
template <int kIndex>
void Proc(guest::Context* pContext) {
    CallProc(kIndex, pContext);
}
template <int... kIndices>
constexpr std::array<guest::Code, sizeof...(kIndices)> MakeProcs(std::integer_sequence<int, kIndices...>) {
    return {Proc<kIndices>...};
}
constexpr auto kProcs = MakeProcs(std::make_integer_sequence<int, kMaxProcs>());

}  // namespace

guest::Code GetNvnProc(const char* pName) {
    const host::ScopedLock lock(s_Mutex);
    int index = 0;
    while (index < s_Count && std::strcmp(s_pNames[index], pName) != 0) ++index;
    if (index == s_Count) {
        if (s_Count == kMaxProcs) host::Fatal("more than %d NVN procs are asked for (%s)", kMaxProcs, pName);
        s_pNames[s_Count++] = strdup(pName);
    }
    return kProcs[index];
}

void SetNvnProcHook(NvnProcHook hook) { s_Hook.store(hook, std::memory_order_release); }

}  // namespace ounce
