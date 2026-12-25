// The threads the game makes and names through the SDK, over the guest's own (guest_Thread.h)
#include "guest/guest_Call.h"
#include "guest/guest_Clock.h"
#include "guest/guest_Thread.h"
#include "guest/guest_Trace.h"
#include "host/host_Log.h"
#include "nn/os/os_Thread.h"
#include "os_ObjectState.h"

namespace nn::os {

namespace {

guest::Thread& Of(const ThreadType* pType) {
    guest::Thread* pThread = guest::Thread::Find(pType);
    if (!pThread) host::Fatal("unknown nn::os::ThreadType %p", static_cast<const void*>(pType));
    return *pThread;
}

/// As the SDK's CleanupThread
void EndThread(guest::Thread& thread) {
    detail::InvokeTlsDestructors([](void (*pDestructor)(u64), u64 value) {
        guest::CallArguments arguments{};
        arguments.x[0] = value, arguments.xs = 1;
        guest::CallResults results;
        const guest::Thread& self = *guest::Thread::Current();
        const u64 stackTop = (self.GetStackBase() + self.GetStackSize()) & ~u64{15};
        guest::CallOnStack("a TLS slot's destructor", reinterpret_cast<u64>(pDestructor), arguments, stackTop, &results);
    });
    thread.SetEnded();
    detail::NotifyHolders(reinterpret_cast<u64>(thread.GetType()), MultiWaitHolderType::Kind::Thread);
}

}  // namespace

u32 CreateThread(ThreadType* pThread, void (*pFunction)(void*), void* pArgument, void* pStack, u64 stackSize, int priority) {
    return CreateThread(pThread, pFunction, pArgument, pStack, stackSize, priority, guest::kDefaultIdealCore);
}
u32 CreateThread(ThreadType* pThread, void (*pFunction)(void*), void* pArgument, void* pStack, u64 stackSize, int priority, int idealCore) {
    guest::TraceCall("CreateThread", pThread, pFunction, pArgument, pStack);
    guest::Thread::Create({pThread, reinterpret_cast<u64>(pFunction), reinterpret_cast<u64>(pArgument), reinterpret_cast<u64>(pStack), stackSize, priority,
                           idealCore, EndThread});
    return 0;
}
void StartThread(ThreadType* pThread) {
    guest::TraceCall("StartThread", pThread);
    Of(pThread).Run();
}
void WaitThread(ThreadType* pThread) {
    guest::TraceCall("WaitThread", pThread);
    Of(pThread).Join();
}
bool TryWaitThread(ThreadType* pThread) { return Of(pThread).TryJoin(); }
void DestroyThread(ThreadType* pThread) {
    guest::TraceCall("DestroyThread", pThread);
    guest::Thread& thread = Of(pThread);
    thread.Join();
    guest::Thread::Destroy(&thread);
}
void SetThreadName(ThreadType* pThread, const char* pName) {
    Of(pThread).SetName(pName ? pName : "");
    if (guest::IsTracing()) host::Log("SetThreadName %s", pName ? pName : "");
}
void SetThreadNamePointer(ThreadType* pThread, const char* pName) {
    if (pName) SetThreadName(pThread, pName);
    else Of(pThread).ResetName();
}
const char* GetThreadNamePointer(const ThreadType* pThread) { return Of(pThread).GetName(); }
ThreadType* GetCurrentThread() { return guest::Thread::Current()->GetType(); }
u64 GetThreadId(const ThreadType* pThread) { return Of(pThread).GetId(); }
int GetThreadPriority(const ThreadType* pThread) { return Of(pThread).GetPriority(); }
int GetThreadCurrentPriority(const ThreadType* pThread) { return GetThreadPriority(pThread); }
int ChangeThreadPriority(ThreadType* pThread, int priority) { return Of(pThread).SetPriority(priority); }
void SetThreadCoreMask(ThreadType* pThread, int idealCore, u64 affinityMask) {
    if (Of(pThread).SetPlacement(idealCore, affinityMask) == guest::KernelResult::Success) return;
    host::Fatal("nn::os::SetThreadCoreMask(%s): ideal core %d with mask %#llx", Of(pThread).GetName(), idealCore, static_cast<unsigned long long>(affinityMask));
}
void GetThreadCoreMask(int* pOutIdealCore, u64* pOutAffinityMask, const ThreadType* pThread) {
    const guest::CorePlacement& placement = Of(pThread).GetPlacement();
    if (pOutIdealCore) *pOutIdealCore = placement.GetIdealCore();
    if (pOutAffinityMask) *pOutAffinityMask = placement.GetMask();
}
void GetThreadStackInfo(u64* pOutAddress, u64* pOutSize, const ThreadType* pThread) {
    const guest::Thread& thread = Of(pThread);
    if (pOutAddress) *pOutAddress = thread.GetStackBase();
    if (pOutSize) *pOutSize = thread.GetStackSize();
}
s32 SuspendThread(ThreadType* pThread) { host::Fatal("nn::os::SuspendThread(%s): a thread cannot be held", Of(pThread).GetName()); }
s32 ResumeThread(ThreadType* pThread) { host::Fatal("nn::os::ResumeThread(%s): a thread cannot be held", Of(pThread).GetName()); }
bool GetThreadContext(ThreadContextInfoAarch64*, const ThreadType* pThread) {
    host::Fatal("nn::os::GetThreadContext(%s): a thread cannot be held", Of(pThread).GetName());
}
u32 detail::FindOwner(ThreadType** ppOutThread, u32 owner) {
    if (owner == 0) return kResultNotOwned;
    const guest::Thread* pThread = guest::Thread::FindHostThread(owner);
    if (!pThread) return kResultThreadNotFound;
    *ppOutThread = pThread->GetType();
    return 0;
}

void GetCurrentStackInfo(u64* pOutAddress, u64* pOutSize) {
    const guest::Thread& self = *guest::Thread::Current();
    if (pOutAddress) *pOutAddress = self.GetStackBase();
    if (pOutSize) *pOutSize = self.GetStackSize();
}

s32 GetCurrentCoreNumberForGame(guest::ReturnAddress caller) { return guest::Thread::AskCurrentCore(caller); }
void SleepThreadForGame(s64 ns, guest::ReturnAddress caller) { guest::SleepThread(ns, caller); }

}  // namespace nn::os
