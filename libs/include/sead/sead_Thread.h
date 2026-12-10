#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace sead {

/// sead's thread as the game made it (sead::DelegateThread: a member call run on each message; not ported). Its object
/// is made by thread_sead_construct, its table set after.
class GUEST_CLASS(vt_sead_delegate_thread) Thread {
public:
    /// Its deleting destructor (after QuitAndWait)
    GUEST_VIRTUAL(0x8) void Delete();
    /// The message put on its queue, without waiting for room when blockType is nonzero (sead_thread_send_message);
    /// whether it was sent
    GUEST_VIRTUAL(0x10) bool SendMessage(s64 message, s32 blockType);
    /// Its thread started
    GUEST_VIRTUAL(0x28) void Start();
    /// Its quit message sent, and its end waited for
    GUEST_VIRTUAL(0x40) void QuitAndWait();
};

}  // namespace sead
