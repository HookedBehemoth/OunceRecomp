#include "nn/vfx/vfx_GameModule.h"

#include "engine/engine_Calls.h"

namespace nn::vfx {

ModulePrimitive* GameModule::FindPrimitive(RenderInfo& info) {
    return static_cast<ModulePrimitive*>(engine::GetCalls().vfx_object_find(GetCode(Function_FindPrimitive), this, &info));
}

s32 GameModule::ModifyInstanceCount(s32 count, RenderInfo& info) {
    return engine::GetCalls().vfx_renderer_count(GetCode(Function_ModifyInstanceCount), this, count, &info);
}

}  // namespace nn::vfx
