#include "sead/sead_Random.h"

#include "nn/os/os_Tick.h"
#include "ounce/ounce_Diagnostics.h"

namespace sead {

void Random::Init() { *this = Random(ounce::GetDebugSeed().value_or(static_cast<u32>(nn::os::GetSystemTick()))); }

}  // namespace sead
