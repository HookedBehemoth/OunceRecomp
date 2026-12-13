#pragma once

#include "nvn/nvn_ProcList.h"

// The NVN entry points the translated code calls: the same ones the game calls, defined in games/oot/patches/frame_spine.c

extern "C" {
#define NVN_PROC_DECL(result, name, parameters, ...) result hr_nvn_##name parameters;
NVN_PROC_LIST(NVN_PROC_DECL)
#undef NVN_PROC_DECL
#define NVN_FLOAT_DECL(name, parameters, ...) void hr_nvn_##name parameters;
NVN_FLOAT_PROC_LIST(NVN_FLOAT_DECL)
NVN_MIXED_PROC_LIST(NVN_FLOAT_DECL)
#undef NVN_FLOAT_DECL
#define NVN_FLOAT_RESULT_DECL(name, parameters, ...) float hr_nvn_##name parameters;
NVN_FLOAT_RESULT_PROC_LIST(NVN_FLOAT_RESULT_DECL)
#undef NVN_FLOAT_RESULT_DECL
/// nvnBootstrapLoader: the proc of the name (frame_spine.c, the runtime's table)
uint64_t hr_nvn_BootstrapLoader(const char* pName);
}

namespace nvn {

#define NVN_PROC_CALL(result, name, parameters, ...) \
    inline result name parameters { return hr_nvn_##name(__VA_ARGS__); }
NVN_PROC_LIST(NVN_PROC_CALL)
#undef NVN_PROC_CALL
#define NVN_FLOAT_CALL(name, parameters, cmd, ...) \
    inline void name parameters { hr_nvn_##name(cmd, __VA_ARGS__); }
NVN_FLOAT_PROC_LIST(NVN_FLOAT_CALL)
#undef NVN_FLOAT_CALL
#define NVN_FLOAT_RESULT_CALL(name, parameters, ...) \
    inline float name parameters { return hr_nvn_##name(__VA_ARGS__); }
NVN_FLOAT_RESULT_PROC_LIST(NVN_FLOAT_RESULT_CALL)
#undef NVN_FLOAT_RESULT_CALL
inline uint64_t BootstrapLoader(const char* pName) { return hr_nvn_BootstrapLoader(pName); }
inline void CommandBufferClearDepthStencil(NvnCommandBufferObject* pCmd, float depth, uint32_t depthMask, int32_t stencil, int32_t stencilMask) {
    hr_nvn_CommandBufferClearDepthStencil(pCmd, depth, depthMask, stencil, stencilMask);
}
inline void CommandBufferSetDepthBounds(NvnCommandBufferObject* pCmd, uint32_t enable, float nearValue, float farValue) {
    hr_nvn_CommandBufferSetDepthBounds(pCmd, enable, nearValue, farValue);
}

}  // namespace nvn
