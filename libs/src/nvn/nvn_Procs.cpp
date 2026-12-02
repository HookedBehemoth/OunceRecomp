#include "nvn/nvn_Procs.h"

namespace nvn {

namespace {
Procs s_Procs;
}  // namespace

const Procs& GetProcs() { return s_Procs; }
void SetProcs(const Procs& procs) { s_Procs = procs; }

}  // namespace nvn
