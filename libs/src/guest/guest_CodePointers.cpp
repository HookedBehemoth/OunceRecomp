#include "guest/guest_CodePointers.h"

#include "guest_Image.h"
#include "guest_Lifted.h"
#include "host/host_Log.h"

namespace guest {

namespace {

using Hex = unsigned long long;

void RelocateCodePointers() {
    for (uint32_t i = 0; i < a64_code_slot_count; ++i) {
        uint64_t& word = ImageWord(a64_code_slot[i]);
        const uint32_t function = a64_code_slot_fn[i];
        if (function >= a64_code_fn_count || word != a64_code_fn_addr[function]) {
            host::Fatal("code pointers: the slot at %#x holds %#llx, the lift's relocation %#x: image and lift differ", a64_code_slot[i],
                        static_cast<Hex>(word), function < a64_code_fn_count ? a64_code_fn_addr[function] : 0);
        }
        word = reinterpret_cast<uint64_t>(a64_code_fn_ptr[function]);
    }
    host::Log("boot: code pointers: %u relocated slots hold host function pointers", a64_code_slot_count);
    (void)a64_guest_of(uint64_t{1} << 40);   // (its table made now, not in a crash report)
}

void RelocateDataPointers() {
    const uint64_t shift = reinterpret_cast<uint64_t>(hos_image_mem) - hos_image_base;
    for (uint32_t i = 0; i < a64_data_slot_count; ++i) {
        uint64_t& word = ImageWord(a64_data_slot[i]);
        if (word < hos_image_base || word > hos_image_end) {
            host::Fatal("data pointers: slot at %#x holds %#llx, outside image [%#llx, %#llx]", a64_data_slot[i], static_cast<Hex>(word),
                        static_cast<Hex>(hos_image_base), static_cast<Hex>(hos_image_end));
        }
        word += shift;
    }
    host::Log("boot: data pointers: %u relocated slots shifted into hos_image_mem (%p)", a64_data_slot_count, static_cast<void*>(hos_image_mem));
}

}  // namespace

void RelocateImage() {
    RelocateCodePointers();
    RelocateDataPointers();
}

}  // namespace guest
