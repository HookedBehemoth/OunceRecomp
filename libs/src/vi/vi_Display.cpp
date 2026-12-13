#include "nn/vi/vi_Display.h"

#include "engine/engine_Deviation.h"

extern "C" int hos_vi_vrr_supported(void);   // (runtime/nn_vi.c)

namespace nn::vi {

// DEVIATION(vi-refresh-rate): the host paces the presents: success, the outputs left as they were, as the runtime
// answers the game's import (runtime/nn_answers.c)
u32 QueryDisplayCurrentRefreshRate(s32*, u8*, const Display*) {
    OUNCE_DEVIATION(vi-refresh-rate);
    return 0;
}

u32 QueryDisplayVrrSupported(u8* pSupported, const Display*) {
    *pSupported = static_cast<u8>(hos_vi_vrr_supported());
    return 0;
}

}  // namespace nn::vi
