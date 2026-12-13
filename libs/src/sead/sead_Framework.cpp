// sead's framework: the main loop (docs/direct/frame-loop.md)
#include "sead/sead_Framework.h"

namespace sead {

void GameFramework::RunLoop() {
    for (;;) ProcFrame();
}

}  // namespace sead
