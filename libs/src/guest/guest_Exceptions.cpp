#include "guest/guest_Exceptions.h"

#include <cstdio>

#include "guest/guest_Memory.h"
#include "host/host_Log.h"

namespace guest {

namespace {

constexpr const char* kWhy = "(unwinding through lifted code cannot work)";

/// The name at the address, which may be anything; "?" outside the guest's memory
void CopyName(const char* pName, char* pOut, size_t capacity) {
    size_t length = 0;
    while (length + 1 < capacity && GetMemory().Contains(reinterpret_cast<uint64_t>(pName + length), 1) && pName[length]) {
        pOut[length] = pName[length];
        ++length;
    }
    if (length == 0) pOut[length++] = '?';
    pOut[length] = 0;
}

}  // namespace

void StopThrow(void*, const TypeInfo* pType, void*, ReturnAddress caller) {
    char name[160];
    CopyName(GetMemory().Contains(reinterpret_cast<uint64_t>(pType), sizeof(TypeInfo)) ? pType->pName : nullptr, name, sizeof(name));
    host::Fatal("the game threw a C++ exception of type %s from %#llx %s", name, static_cast<unsigned long long>(caller), kWhy);
}
void StopRethrow(ReturnAddress caller) { host::Fatal("the game rethrew a C++ exception from %#llx %s", static_cast<unsigned long long>(caller), kWhy); }
void StopRaiseException(ReturnAddress caller) { host::Fatal("_Unwind_RaiseException from %#llx %s", static_cast<unsigned long long>(caller), kWhy); }
void StopForcedUnwind(ReturnAddress caller) { host::Fatal("_Unwind_ForcedUnwind from %#llx %s", static_cast<unsigned long long>(caller), kWhy); }

}  // namespace guest
