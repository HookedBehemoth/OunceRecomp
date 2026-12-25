#include "guest/guest_Trace.h"

#include "guest/guest_Thread.h"
#include "guest_Lifted.h"
#include "host/host_Log.h"

extern "C" int hos_trace;
int hos_trace;

namespace guest {

uint64_t GetCaller() {
    const Context* pContext = Thread::CurrentContext();
    return pContext ? pContext->x[30] : 0;
}

void LogCall(const char* pName, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    using Hex = unsigned long long;
    host::Log("%s(%#llx, %#llx, %#llx, %#llx) lr %#llx", pName, static_cast<Hex>(a0), static_cast<Hex>(a1), static_cast<Hex>(a2), static_cast<Hex>(a3),
              static_cast<Hex>(GetCaller()));
}

}  // namespace guest
