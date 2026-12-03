#pragma once

#include "nn/types.h"

namespace agl {
struct DrawHolder;
namespace env {
struct CubeCaptureEvent;
}
}  // namespace agl

namespace gsys {

/// A face of an environment cube is drawn and the scene may add to it
struct CubeFaceDrawEvent {
    enum Kind : u32 { Kind_Scene = 0, Kind_Second = 1 };

    agl::DrawHolder* pHolder = nullptr;
    const agl::env::CubeCaptureEvent* pCapture = nullptr;   // +0x08
    u32 kind = 0;                                           // +0x10
};
static_assert(NN_OFFSETOF(CubeFaceDrawEvent, kind) == 0x10);

}  // namespace gsys
