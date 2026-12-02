#pragma once

#include "nvn/nvn_ProcList.h"

// The NVN entry points the translated code calls: the same ones the game calls. The game's executable fills the table
// before the first translated step runs

namespace nvn {

struct Procs {
#define NVN_PROC_FIELD(result, name, parameters, ...) result(*name) parameters = nullptr;
    NVN_PROC_LIST(NVN_PROC_FIELD)
#undef NVN_PROC_FIELD
#define NVN_PROC_FIELD(name, parameters, ...) void(*name) parameters = nullptr;
    NVN_FLOAT_PROC_LIST(NVN_PROC_FIELD)
#undef NVN_PROC_FIELD
};

const Procs& GetProcs();
void SetProcs(const Procs& procs);

}  // namespace nvn
