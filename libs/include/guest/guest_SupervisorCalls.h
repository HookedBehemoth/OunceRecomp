#pragma once

#include <cstddef>
#include <cstdint>

#include "engine/engine_Boundary.h"
#include "guest/guest_Kernel.h"
#include "guest/guest_Thread.h"

/// The supervisor calls the host answers, as switchbrew's tables and Atmosphere's svc_definition_macro.hpp give them (the
/// Switch 2 SDK's numbers and ids: Eglantine's svc_types.h and svc_info.cpp). A parameter the host does not use is left out
/// where nothing after it needs its place. An svc of any other number is lifted as a stop (hos_svc_stop). The waits
/// (0x1A-0x1D, 0x34, 0x35) are guest_Kernel.h's own functions
namespace guest::svc {

using Result = KernelResult;

GUEST_SVC(0x01) Result SetHeapSize(engine::SvcOut<uint64_t>& address, uint64_t size);
GUEST_SVC(0x02) Result SetMemoryPermission();
GUEST_SVC(0x03) Result SetMemoryAttribute();

struct MemoryInfo {
    uint64_t base;
    uint64_t size;
    uint32_t state;
    uint32_t attribute;
    uint32_t permission;
    uint32_t ipcCount, deviceCount;
    uint32_t padding;
};
static_assert(sizeof(MemoryInfo) == 0x28);
GUEST_SVC(0x06) Result QueryMemory(MemoryInfo* pOut, engine::SvcOut<uint32_t>& pageInfo, uint64_t address);

GUEST_SVC(0x07) void ExitProcess();
GUEST_SVC(0x0A) void ExitThread();
GUEST_SVC(0x0B) void SleepThread(int64_t ns, engine::SvcAddress address);
GUEST_SVC(0x0C) Result GetThreadPriority(engine::SvcOut<int32_t>& priority, ThreadHandle thread);
GUEST_SVC(0x0D) Result SetThreadPriority(ThreadHandle thread, int32_t priority);
GUEST_SVC(0x0E) Result GetThreadCoreMask(engine::SvcOut<int32_t>& core, engine::SvcOut<uint64_t>& mask, ThreadHandle thread);
/// An ideal core of -1: none, -2: the process's default core and no other, -3: the one it has
GUEST_SVC(0x0F) Result SetThreadCoreMask(ThreadHandle thread, int32_t idealCore, uint64_t mask);
GUEST_SVC(0x10) uint32_t GetCurrentProcessorNumber(engine::SvcAddress address);
GUEST_SVC(0x16) Result CloseHandle();
GUEST_SVC(0x1E) uint64_t GetSystemTick();

/// SDK code that finds a service through "sm:" (nn::sm::Initialize, from nn::nsd's HIPC client in OoT) gets a session whose
/// requests SendSyncRequest answers empty, as for any service the host does not have
GUEST_SVC(0x1F) Result ConnectToNamedPort(engine::SvcOut<uint32_t>& session, const char* pName, engine::SvcAddress address);
/// The request is in the thread's message buffer; the answer is a CMIF success with zeroed outputs, as Eglantine's auto-stub
/// gives, so a lifted client sees an empty, successful reply
GUEST_SVC(0x21) Result SendSyncRequest(uint32_t session, engine::SvcAddress address);

GUEST_SVC(0x24) Result GetProcessId(engine::SvcOut<uint64_t>& id);
GUEST_SVC(0x25) Result GetThreadId(engine::SvcOut<uint64_t>& id, ThreadHandle thread);
GUEST_SVC(0x26) void Break(uint64_t reason, uint64_t info, uint64_t size, engine::SvcAddress address);
GUEST_SVC(0x27) Result OutputDebugString(const char* pText, size_t length);

enum class InfoType : uint32_t {
    CoreMask = 0,
    PriorityMask = 1,
    AliasRegionAddress = 2,
    AliasRegionSize = 3,
    HeapRegionAddress = 4,
    HeapRegionSize = 5,
    TotalMemorySize = 6,
    UsedMemorySize = 7,
    DebuggerAttached = 8,
    RandomEntropy = 11,
    AslrRegionAddress = 12,
    AslrRegionSize = 13,
    StackRegionAddress = 14,
    StackRegionSize = 15,
    SystemResourceSizeTotal = 16,
    SystemResourceSizeUsed = 17,
    ProgramId = 18,
    UserExceptionContextAddress = 20,
    TotalNonSystemMemorySize = 21,
    UsedNonSystemMemorySize = 22,
    IsApplication = 23,
    FreeThreadCount = 24,
    AliasRegionExtraSize = 28,
    VirtualHeapAddress = 29,   ///< the region nn::os::Initialize asks for, for its virtual-address memory
    VirtualHeapSize = 30,
    RemoteMemorySize = 31,   ///< (the graphics stack's)
    RemoteMemoryUsed = 32,
    VirtualHeapGranule = 33,
    TransferMemoryHint = 34,
    Unknown37 = 37,
    Unknown38 = 38,
};
GUEST_SVC(0x29) Result GetInfo(engine::SvcOut<uint64_t>& value, InfoType type, uint32_t handle, uint64_t subtype, engine::SvcAddress address);

GUEST_SVC(0x2A) void FlushEntireDataCache();
GUEST_SVC(0x2B) Result FlushDataCache();
GUEST_SVC(0x2C) Result MapPhysicalMemory(uint64_t address, uint64_t size);
/// The pages read as zero if they are mapped again
GUEST_SVC(0x2D) Result UnmapPhysicalMemory(uint64_t address, uint64_t size);

}  // namespace guest::svc
