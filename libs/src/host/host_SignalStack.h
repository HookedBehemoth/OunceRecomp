#pragma once

namespace host {

/// A stack of its own for the calling thread's signal handlers, so that a stack overflow (a guard page hit) still reaches
/// the fault handlers: what RemoveSignalStack takes, null when the thread has one already. Linux
void* InstallSignalStack();
void RemoveSignalStack(void* pStack);

}  // namespace host
