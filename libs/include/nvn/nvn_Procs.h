#pragma once

#include "nvn/nvn_ProcList.h"

// The NVN entry points the translated code calls: the same ones the game calls, defined in games/oot/patches/frame_spine.c

extern "C" {
#define NVN_PROC_DECL(result, name, parameters, ...) result hr_nvn_##name parameters;
NVN_PROC_LIST(NVN_PROC_DECL)
#undef NVN_PROC_DECL
/// nvnBootstrapLoader: the proc of the name (frame_spine.c, the runtime's table)
uint64_t hr_nvn_BootstrapLoader(const char* pName);
}

namespace nvn {

#define NVN_PROC_CALL(result, name, parameters, ...) \
    inline result name parameters { return hr_nvn_##name(__VA_ARGS__); }
NVN_PROC_LIST(NVN_PROC_CALL)
#undef NVN_PROC_CALL
inline uint64_t BootstrapLoader(const char* pName) { return hr_nvn_BootstrapLoader(pName); }

}  // namespace nvn
