#pragma once

#include <cstdint>

#include "guest/guest_Context.h"

/// What the lift writes into the build (gen/hos_image.ll, a64_table.ll, a64_code_slots.ll, a64_data_slots.ll)
extern "C" {
extern uint8_t hos_image_mem[];                        // the program, relocated here at boot
extern const uint64_t hos_image_base, hos_image_end;   // where it lies on the console
extern const uint64_t hos_program_id;                  // main.npdm's
extern const uint64_t hos_thread_start_hook, hos_thread_exit_hook;   // the SDK's thread hooks' pointers (0: none)

// The functions a code pointer can name, by their console address, and the relocated words that hold a pointer
extern const uint32_t a64_code_fn_count, a64_code_fn_addr[];
extern const guest::Code a64_code_fn_ptr[];
extern const uint32_t a64_code_slot_count, a64_code_slot[], a64_code_slot_fn[];
extern const uint32_t a64_data_slot_count, a64_data_slot[];
}

namespace guest {

/// The value at an address of the guest's memory
template <typename T>
T& At(uint64_t address) {
    return *reinterpret_cast<T*>(address);
}
/// The word of the image at a console address
inline uint64_t& ImageWord(uint64_t consoleAddress) {
    return *reinterpret_cast<uint64_t*>(hos_image_mem + (consoleAddress - hos_image_base));
}

}  // namespace guest
