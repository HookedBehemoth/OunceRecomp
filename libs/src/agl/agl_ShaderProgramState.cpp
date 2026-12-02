// A program's locations, resolved when they are out of date.
#include "agl/agl_DirtyWord.h"
#include "agl/agl_Draw.h"

namespace agl {

void ShaderProgramState::Update(const ShaderProgram& program) {
    UpdateDirty(lock, [&](u32) { program.ResolveLocations(); });
}

}  // namespace agl
