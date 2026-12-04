#pragma once

// The functions of effect objects that the set-up calls. An object the engine made has the engine's table, so its
// functions are called through engine::Calls. One of libs' own (the tests') is called as usual.
#include <string_view>
#include <type_traits>

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
#include "nn/vfx/vfx_Curve.h"
#include "nn/vfx/vfx_EmitterInit.h"

namespace nn::vfx::virtuals {

/// Calls a function of the object's table: up to three arguments after the object, and the result's first word
template <typename Object, typename... Arguments>
u64 Call(const Object& object, usize index, Arguments... arguments) {
    const auto toWord = [](auto value) -> u64 {
        if constexpr (std::is_pointer_v<decltype(value)>) return reinterpret_cast<u64>(value);
        else return static_cast<u64>(value);
    };
    u64 words[3] = {};
    usize count = 0;
    ((words[count++] = toWord(arguments)), ...);
    u64 kept = 0;
    if (engine::TakeKeptAnswer(engine::GetVirtual(&object, index), &object, &kept) != 0) return kept;
    return engine::CallVirtual<u64>("vfx_object_query", index, &object, words[0], words[1], words[2]);
}

// A bool in the result's word: the bytes after it are not set
inline bool ToBool(u64 result) { return (result & 1) != 0; }

// The places in the engine's tables
constexpr usize kModule_ListEntries = 81;
constexpr usize kModule_GetPriority = 87;
constexpr usize kModule_GetResource = 88;
constexpr usize kModule_OnInit = 98;
constexpr usize kModule_OnStart = 99;
constexpr usize kModule_OnAttributeBind = 100;
constexpr usize kModule_IsEmissionReplaced = 115;
constexpr usize kModuleResource_CreateModule = 93;
constexpr usize kRenderer_ListEntries = 81;
constexpr usize kRenderer_GetPriority = 89;
constexpr usize kRenderer_GetModuleResource = 90;
constexpr usize kRenderer_OnInit = 103;
constexpr usize kRenderer_OnStart = 104;
constexpr usize kRenderer_OnAttributeBind = 105;
constexpr usize kRenderer_OnSecondStart = 154;
constexpr usize kRendererResource_CreateRenderer = 90;
constexpr usize kGpuHeap_Allocate = 2;
constexpr usize kGpuHeap_GetMemoryPool = 7;
constexpr usize kGpuHeap_GetMemoryPoolType = 11;
constexpr usize kAllocator_Allocate = 3;
constexpr usize kHeap_Free = 2;
constexpr usize kCurveFunctions_Find = 3;
constexpr usize kValues_FindFloat = 3;
constexpr usize kValues_FindFloat3 = 5;
constexpr usize kValues_FindInt = 8;
constexpr usize kValues_FindBool = 9;
constexpr usize kValues_FindParticleFloat = 17;
constexpr usize kValues_FindParticleInt = 22;
constexpr usize kValues_FindWritableFloat = 52;

// What each of a set-up's events has in gsys' callback object
enum Callback : usize {
    Callback_EmitterSetInit = 3,
    Callback_EmitterSetValuesInit = 4,
    Callback_EmitterSetEmittersInit = 5,
    Callback_EmitterSetInitEnd = 6,
    Callback_EmitterInit = 8,
    Callback_EmitterModulesInit = 9,
    Callback_EmitterStart = 10,
    Callback_EmitterAttributeBind = 11,
    Callback_ModuleCreate = 13,
    Callback_ModuleInit = 14,
    Callback_ModuleStart = 15,
    Callback_ModuleAttributeBind = 16,
    Callback_RendererCreate = 18,
    Callback_RendererInit = 19,
    Callback_RendererStart = 20,
    Callback_RendererAttributeBind = 21,
};

inline bool Init(Module& module, ModuleInitInfo& info) {
    if (!engine::IsEngineObject(&module)) return module.OnInit(info);
    return ToBool(Call(module, kModule_OnInit, &info));
}
inline bool Start(Module& module, ModuleStartInfo& info) {
    if (!engine::IsEngineObject(&module)) return module.OnStart(info);
    return ToBool(Call(module, kModule_OnStart, &info));
}
inline void BindAttributes(Module& module, AttributeBindInfo& info) {
    if (!engine::IsEngineObject(&module)) return module.OnAttributeBind(info);
    Call(module, kModule_OnAttributeBind, &info);
}
inline bool IsEmissionReplaced(const Module& module) {
    if (!engine::IsEngineObject(&module)) return module.IsEmissionReplaced();
    return ToBool(Call(module, kModule_IsEmissionReplaced));
}
inline ModuleResource* GetResource(const Module& module) {
    if (!engine::IsEngineObject(&module)) return module.GetResource();
    return reinterpret_cast<ModuleResource*>(Call(module, kModule_GetResource));
}
inline s32 GetPriority(const Module& module) {
    if (!engine::IsEngineObject(&module)) return module.GetPriority();
    return static_cast<s32>(Call(module, kModule_GetPriority));
}
inline s32 ListEntries(Module& module, EmitterListEntry* pOut) {
    if (!engine::IsEngineObject(&module)) return module.ListEntries(pOut);
    return static_cast<s32>(Call(module, kModule_ListEntries, pOut));
}
inline Module* Create(ModuleResource& resource, ModuleCreateInfo& info) {
    if (!engine::IsEngineObject(&resource)) return resource.CreateModule(info);
    return reinterpret_cast<Module*>(Call(resource, kModuleResource_CreateModule, &info));
}
u64 CollectEvents(Module& module);

inline bool Init(Renderer& renderer, RendererInitInfo& info) {
    if (!engine::IsEngineObject(&renderer)) return renderer.OnInit(info);
    return ToBool(Call(renderer, kRenderer_OnInit, &info));
}
inline bool Start(Renderer& renderer, RendererStartInfo& info) {
    if (!engine::IsEngineObject(&renderer)) return renderer.OnStart(info);
    return ToBool(Call(renderer, kRenderer_OnStart, &info));
}
inline bool StartSecond(Renderer& renderer, RendererSecondStartInfo& info) {
    if (!engine::IsEngineObject(&renderer)) return renderer.OnSecondStart(info);
    return ToBool(Call(renderer, kRenderer_OnSecondStart, &info));
}
inline void BindAttributes(Renderer& renderer, AttributeBindInfo& info) {
    if (!engine::IsEngineObject(&renderer)) return renderer.OnAttributeBind(info);
    Call(renderer, kRenderer_OnAttributeBind, &info);
}
inline RendererModuleResource* GetResource(const Renderer& renderer) {
    if (!engine::IsEngineObject(&renderer)) return renderer.GetModuleResource();
    return reinterpret_cast<RendererModuleResource*>(Call(renderer, kRenderer_GetModuleResource));
}
inline s32 GetPriority(const Renderer& renderer) {
    if (!engine::IsEngineObject(&renderer)) return renderer.GetPriority();
    return static_cast<s32>(Call(renderer, kRenderer_GetPriority));
}
inline s32 ListEntries(Renderer& renderer, EmitterListEntry* pOut) {
    if (!engine::IsEngineObject(&renderer)) return renderer.ListEntries(pOut);
    return static_cast<s32>(Call(renderer, kRenderer_ListEntries, pOut));
}
inline Renderer* Create(RendererModuleResource& resource, RendererCreateInfo& info) {
    if (!engine::IsEngineObject(&resource)) return resource.CreateRenderer(info);
    return reinterpret_cast<Renderer*>(Call(resource, kRendererResource_CreateRenderer, &info));
}
AlignedSize GetGpuMemorySize(RendererModuleResource& resource);
u64 CollectEvents(Renderer& renderer);

inline s64 Allocate(GpuHeap& heap, u64 size, u64 alignment) {
    if (!engine::IsEngineObject(&heap)) return heap.Allocate(size, alignment);
    return static_cast<s64>(Call(heap, kGpuHeap_Allocate, size, alignment));
}
inline void* Allocate(Allocator& allocator, u64 size, u64 alignment) {
    if (!engine::IsEngineObject(&allocator)) return allocator.Allocate(size, alignment);
    return reinterpret_cast<void*>(Call(allocator, kAllocator_Allocate, size, alignment));
}
inline void Free(Heap& heap, void* pMemory) { Call(static_cast<HeapBase&>(heap), kHeap_Free, pMemory); }
inline void* GetMemoryPool(GpuHeap& heap) {
    if (!engine::IsEngineObject(&heap)) return heap.GetMemoryPool();
    return reinterpret_cast<void*>(Call(heap, kGpuHeap_GetMemoryPool));
}
inline u32 GetMemoryPoolType(GpuHeap& heap) {
    if (!engine::IsEngineObject(&heap)) return heap.GetMemoryPoolType();
    return static_cast<u32>(Call(heap, kGpuHeap_GetMemoryPoolType));
}

inline AnyCurveFunction Find(CurveFunctionSource& functions, u64 id, ChannelKind kind) {
    if (!engine::IsEngineObject(&functions)) return functions.Find(id, kind);
    return reinterpret_cast<AnyCurveFunction>(Call(functions, kCurveFunctions_Find, id, static_cast<u32>(kind)));
}

#define VFX_FIND(function, type)                                                                                  \
    inline FindResult function(ValueSource& values, type* pOut, std::string_view name) {                          \
        if (!engine::IsEngineObject(&values)) return values.function(pOut, name);                                  \
        return static_cast<FindResult>(Call(values, kValues_##function, pOut, name.data(), name.size()) & 0xff);   \
    }
VFX_FIND(FindFloat, const f32*)
VFX_FIND(FindFloat3, const nn::util::Float3*)
VFX_FIND(FindInt, const s32*)
VFX_FIND(FindBool, const u8*)
VFX_FIND(FindWritableFloat, f32*)
VFX_FIND(FindParticleFloat, ParticleAttributeRef)
VFX_FIND(FindParticleInt, ParticleAttributeRef)
#undef VFX_FIND

/// Calls an event of a callback object. False: the set-up ends (an event without a result gives what is in the register).
template <typename Result, typename Object, typename Resource, typename Info>
bool CallBack(CallbackObject& callback, Callback event, Result (CallbackObject::*pFunction)(Object*, Resource, Info&),
              Object* pObject, std::type_identity_t<Resource> resource, Info& info) {
    if (engine::IsEngineObject(&callback)) {
        if constexpr (std::is_pointer_v<Resource>) return ToBool(Call(callback, event, pObject, resource, &info));
        else return ToBool(Call(callback, event, pObject, &resource, &info));
    }
    if constexpr (std::is_same_v<Result, bool>) {
        return (callback.*pFunction)(pObject, resource, info);
    } else {
        (callback.*pFunction)(pObject, resource, info);
        return true;
    }
}

}  // namespace nn::vfx::virtuals
