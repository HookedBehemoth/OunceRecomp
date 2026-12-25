#include "nn/os/os_Fiber.h"

#include "guest/guest_Fiber.h"
#include "host/host_Log.h"

namespace nn::os {

void InitializeFiber(FiberType* pFiber, FiberType* (*pFunction)(void*), void* pArgument, void* pStack, u64 stackSize, int) {
    guest::Fiber::Initialize({pFiber, reinterpret_cast<u64>(pFunction), reinterpret_cast<u64>(pArgument), reinterpret_cast<u64>(pStack), stackSize});
}
void FinalizeFiber(FiberType* pFiber) {
    if (guest::Fiber* pOurs = guest::Fiber::Find(pFiber)) pOurs->Finalize();
}
FiberType* GetCurrentFiber() {
    const guest::Fiber* pFiber = guest::Fiber::Current();
    return pFiber ? pFiber->GetType() : nullptr;
}
void SwitchToFiber(FiberType* pFiber) {
    guest::Fiber* pTo = pFiber ? guest::Fiber::Find(pFiber) : nullptr;
    if (pFiber && !pTo) host::Fatal("SwitchToFiber(%p): not an initialized fiber", static_cast<void*>(pFiber));
    guest::Fiber::Switch(pTo);
}

}  // namespace nn::os
