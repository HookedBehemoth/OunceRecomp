#include "nn/vfx/vfx_GameModule.h"

#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"

namespace nn::vfx {

ModulePrimitive* GameModule::FindPrimitive(RenderInfo& info) {
    return static_cast<ModulePrimitive*>(engine::CallCode<void*>("vfx_object_find", GetCode(Function_FindPrimitive), this, &info));
}

s32 GameModule::ModifyInstanceCount(s32 count, RenderInfo& info) {
    return engine::CallCode<s32>("vfx_renderer_count", GetCode(Function_ModifyInstanceCount), this, count, &info);
}

}  // namespace nn::vfx
