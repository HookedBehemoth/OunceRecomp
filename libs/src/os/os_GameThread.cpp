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

constexpr int kNoIdealCore = -2;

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
    return CreateThread(pThread, pFunction, pArgument, pStack, stackSize, priority, kNoIdealCore);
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
ThreadType* GetCurrentThread() { return guest::Thread::Current()->GetType(); }
u64 GetThreadId(const ThreadType* pThread) { return Of(pThread).GetId(); }
int GetThreadPriority(const ThreadType* pThread) { return Of(pThread).GetPriority(); }
int ChangeThreadPriority(ThreadType* pThread, int priority) { return Of(pThread).SetPriority(priority); }
void SetThreadCoreMask(ThreadType* pThread, int idealCore, u64 affinityMask) { Of(pThread).SetPlacement(idealCore, affinityMask); }
void GetCurrentStackInfo(u64* pOutAddress, u64* pOutSize) {
    const guest::Thread& self = *guest::Thread::Current();
    if (pOutAddress) *pOutAddress = self.GetStackBase();
    if (pOutSize) *pOutSize = self.GetStackSize();
}

s32 GetCurrentCoreNumberForGame(guest::ReturnAddress caller) { return guest::Thread::AskCurrentCore(caller); }
void SleepThreadForGame(s64 ns, guest::ReturnAddress caller) { guest::SleepThread(ns, caller); }

}  // namespace nn::os
