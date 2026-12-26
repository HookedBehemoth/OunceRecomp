#pragma once

#include "agl/agl_DrawHolder.h"

namespace gsys {
struct PassKeyRecord;
}  // namespace gsys

namespace agl {

struct DepthBufferDraw;

/// The waits, barriers and dispatches a render job asks for: a list called inside of a render pass cannot hold them, so
/// the list that calls the job has them before the call. (All functions may be called by several threads at once)
namespace JobWork {

/// This thread records a job of the owner until the scope's end.
class Scope {
public:
    Scope(const gsys::PassKeyRecord* pOwner, const NvnCommandBufferObject* pCommands);
    ~Scope();
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};

/// While it lives, what this thread's jobs ask for is dropped (they are only compared)
class DropScope {
public:
    DropScope();
    ~DropScope();
    DropScope(const DropScope&) = delete;
    DropScope& operator=(const DropScope&) = delete;
};

/// Each true when the commands are those of this thread's job: kept, the caller does nothing more
bool KeepWait(const NvnCommandBufferObject* pCommands, nn::gfx::Event& event, u32 value);
bool KeepBarrier(const NvnCommandBufferObject* pCommands, u32 bits);
bool KeepGridDispatch(const NvnCommandBufferObject* pCommands, DepthBufferDraw& depth, bool isZPrePass, bool readsTable);

/// What the owner's jobs asked for, on the list that is about to call them
void Place(const gsys::PassKeyRecord* pOwner, DrawHolder& holder);
/// The owner's jobs are not called: the list draws what they drew, and asks for the work itself
void Drop(const gsys::PassKeyRecord* pOwner);

}  // namespace JobWork

}  // namespace agl
