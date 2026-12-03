#include "vfx_EngineVirtuals.h"

#include "vfx_EngineObjects.h"

namespace nn::vfx::virtuals {
namespace {

struct EventFunction {
    ModuleEvent event;
    usize index;
};

constexpr EventFunction ModuleEventFunctions[] = {
    {ModuleEvent_Init, 121},          {ModuleEvent_Start, 122},       {ModuleEvent_AttributeBind, 123},
    {ModuleEvent_Unk3, 124},          {ModuleEvent_CalcBegin, 125},   {ModuleEvent_Calc, 126},
    {ModuleEvent_PostCalc, 127},      {ModuleEvent_Unk7, 128},        {ModuleEvent_Finish, 129},
    {ModuleEvent_ParticleInit, 130},  {ModuleEvent_ParticlePreCalc, 131}, {ModuleEvent_ParticleCalc, 132},
    {ModuleEvent_ParticleKill, 133},  {ModuleEvent_GpuWrite, 134},    {ModuleEvent_Compute, 135},
    {ModuleEvent_State, 137},         {ModuleEvent_Unk16, 138},       {ModuleEvent_EmitCount, 139},
    {ModuleEvent_EmitBatch, 140},     {ModuleEvent_EmitShape, 141},   {ModuleEvent_Restart, 136},
};

constexpr EventFunction RendererEventFunctions[] = {
    {ModuleEvent_Init, 139},         {ModuleEvent_Start, 140},       {ModuleEvent_AttributeBind, 141},
    {ModuleEvent_Unk3, 142},         {ModuleEvent_CalcBegin, 143},   {ModuleEvent_Calc, 144},
    {ModuleEvent_PostCalc, 145},     {ModuleEvent_Unk7, 146},        {ModuleEvent_Finish, 147},
    {ModuleEvent_ParticleInit, 148}, {ModuleEvent_ParticleCalc, 149}, {ModuleEvent_ParticleKill, 150},
    {ModuleEvent_GpuWrite, 151},     {ModuleEvent_Compute, 152},     {ModuleEvent_Copy, 137},
    {ModuleEvent_GpuWriteSecond, 138}, {ModuleEvent_Restart, 153},
};

template <typename Object, usize Count>
u64 AskForEvents(const Object& object, const EventFunction (&functions)[Count]) {
    u64 mask = 0;
    for (const EventFunction& function : functions) {
        mask |= u64(ToBool(Call(object, function.index))) << function.event;
    }
    return mask;
}

}  // namespace

u64 CollectEvents(Module& module) {
    if (!engine::IsEngineObject(&module)) return module.CollectEvents();
    const u64 mask = AskForEvents(module, ModuleEventFunctions);
    module.SetEventMask(mask);
    return mask;
}

u64 CollectEvents(Renderer& renderer) {
    if (!engine::IsEngineObject(&renderer)) return renderer.CollectEvents();
    const u64 mask = AskForEvents(renderer, RendererEventFunctions);
    renderer.SetEventMask(mask);
    return mask;
}

AlignedSize GetGpuMemorySize(RendererModuleResource& resource) {
    if (!engine::IsEngineObject(&resource)) return resource.GetGpuMemorySize();
    // (of the engine's only the stripes have some)
    const auto& object = reinterpret_cast<const RendererResource&>(resource);
    switch (GetEngineResourceKind(object)) {
        case EngineResourceKind::StripeA: return static_cast<const StripeAResource&>(object).gpuMemorySize;
        case EngineResourceKind::StripeB:
        case EngineResourceKind::StripeC: return static_cast<const StripeBResource&>(object).gpuMemorySize;
        default: return {};
    }
}

}  // namespace nn::vfx::virtuals
