#pragma once

#include "engine/engine_Resource.h"
#include "nn/types.h"

namespace gsys {

/// A load of the resource manager (engine::res::ResourceUnit: +0x30 what was made of the file)
using ResourceLoad = engine::res::ResourceUnit;
/// A resource handle (engine::res::Handle: Unload is f_801b4090, Finalize texres_handle_release)
using ResourceLoadHandle = engine::res::Handle;

// The engine's (not ported)
bool IsResourceLoadDone(const ResourceLoadHandle& handle);     // f_836d7aa0
bool FinishResourceLoad(ResourceLoadHandle& handle);           // f_80383bc0 (no heap): makes the object of a done load
bool HasResourceLoadFailed(const ResourceLoadHandle& handle);  // f_80717dd0
bool IsResourceReady(const ResourceLoadHandle& handle);        // f_801b13c0

}  // namespace gsys
