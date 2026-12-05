#include "os_Futex.h"

#include <atomic>
#include <cstdint>

extern "C" {

struct os_once {
    volatile uint32_t state;
};
static_assert(sizeof(std::atomic<u32>) == sizeof(uint32_t) && alignof(std::atomic<u32>) == alignof(uint32_t));

void os_once_run(struct os_once* o, void (*fn)(void* arg), void* arg) {
    auto* st = reinterpret_cast<std::atomic<u32>*>(const_cast<uint32_t*>(&o->state));
    u32 s = st->load(std::memory_order_seq_cst);
    if (s == 3u) return;
    u32 expected = 0u;
    if (s == 0u && st->compare_exchange_strong(expected, 1u, std::memory_order_seq_cst)) {
        fn(arg);
        if (st->exchange(3u, std::memory_order_seq_cst) == 2u) {
            nn::os::detail::FutexWakeAll(st);
        }
        return;
    }
    while ((s = st->load(std::memory_order_seq_cst)) != 3u) {
        if (s == 1u) {
            expected = 1u;
            if (!st->compare_exchange_strong(expected, 2u, std::memory_order_seq_cst)) continue;
        }
        nn::os::detail::FutexWait(st, 2u);
    }
}

}  // extern "C"
