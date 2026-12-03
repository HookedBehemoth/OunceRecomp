// The module's table, handed to the executable at load (hr_host.h): the executable looks nothing up by name
#include "hr_host.h"

// (the executable's functions the module calls: weak, bound to its exports when the module is opened)
#define HR_HOST_IMPORT_(ret, name, params, args) extern "C" __attribute__((weak)) ret name params;
HR_HOST_EXE_IMPORTS(HR_HOST_IMPORT_)

namespace {
#define HR_HOST_API_ENTRY_(n) hr_host_##n,
const hr_host_api k_api = {sizeof(hr_host_api), HR_HOST_API(HR_HOST_API_ENTRY_)};
#undef HR_HOST_API_ENTRY_
__attribute__((constructor)) void register_with_executable() {
    if (hr_host_register) hr_host_register(&k_api);   // (a weak import: absent when the module is opened elsewhere)
}
}  // namespace
