#include "guest/guest_CorePlacement.h"

namespace guest {

namespace {

constinit std::atomic<CorePlacement> s_Default{};

}  // namespace

constinit thread_local const std::atomic<CorePlacement>* t_pCorePlacement = &s_Default;

}  // namespace guest
