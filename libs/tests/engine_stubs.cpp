// What the program around the translated code gives it: the tests have no game, so a call of it stops them
#include <cstdio>
#include <cstdlib>

#include "engine/engine_CallList.h"
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
#include "nvn/nvn_ProcList.h"

namespace engine {

void Fatal(const char* pMessage) {
    std::fprintf(stderr, "fatal: %s\n", pMessage);
    std::abort();
}

CodeResult RunCode(const char* pName, const void*, const CodeRegisters&) {
    std::fprintf(stderr, "a call of the game's code: %s\n", pName);
    std::abort();
}

}  // namespace engine

extern "C" {

#define ENGINE_STUB(result, name, parameters, ...) \
    result hr_engine_##name parameters { std::abort(); }
ENGINE_FUNCTION_LIST(ENGINE_STUB)
ENGINE_VIRTUAL_LIST(ENGINE_STUB)
ENGINE_SYSTEM_LIST(ENGINE_STUB)
#undef ENGINE_STUB

#define NVN_STUB(result, name, parameters, ...) \
    result hr_nvn_##name parameters { return (result)0; }
NVN_PROC_LIST(NVN_STUB)
#undef NVN_STUB

#define NVN_FLOAT_STUB(name, parameters, ...) \
    void hr_nvn_##name parameters {}
NVN_FLOAT_PROC_LIST(NVN_FLOAT_STUB)
NVN_MIXED_PROC_LIST(NVN_FLOAT_STUB)
#undef NVN_FLOAT_STUB

}  // extern "C"
