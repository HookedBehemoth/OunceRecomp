#include "ounce/ounce_Picture.h"

#include <cstdint>

// runtime/hos_main.c: 0 with the Output resolution's own size (runtime/nn_applet.c)
extern volatile uint64_t hos_wide_out;
extern "C" uint32_t hos_output_size(int height);

namespace ounce {

u64 BootPictureSize() {
    const u64 chosen = hos_wide_out;
    return chosen != 0 ? chosen : static_cast<u64>(hos_output_size(1)) << 32 | hos_output_size(0);
}

}  // namespace ounce
