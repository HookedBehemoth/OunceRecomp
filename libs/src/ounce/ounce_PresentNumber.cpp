#include "ounce_PresentNumber.h"

#include <atomic>

namespace ounce {

namespace {

constinit std::atomic<int64_t> s_Number{0};

}  // namespace

int64_t GetPresentNumber() { return s_Number.load(std::memory_order_relaxed); }
int64_t AddPresent() { return s_Number.fetch_add(1, std::memory_order_relaxed) + 1; }

}  // namespace ounce

extern "C" long long hos_vi_present_number(void) { return ounce::GetPresentNumber(); }
