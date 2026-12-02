#include "engine/engine_Calls.h"

namespace engine {

namespace {
Calls s_Calls;
Addresses s_Addresses;
}  // namespace

const Calls& GetCalls() { return s_Calls; }
const Addresses& GetAddresses() { return s_Addresses; }
void SetUp(const Calls& calls, const Addresses& addresses) {
    s_Calls = calls;
    s_Addresses = addresses;
}

}  // namespace engine
