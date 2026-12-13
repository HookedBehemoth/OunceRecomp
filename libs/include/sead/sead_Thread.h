#pragma once

#include "engine/engine_Boundary.h"
#include "nn/os/os_MessageQueue.h"
#include "nn/os/os_Thread.h"
#include "nn/types.h"

namespace sead {

class Thread;

/// sead's message queue: an SDK light message queue of messages that are whole numbers
struct MessageQueue {
    enum class BlockType : s32 {
        Block = 0,     // the receive waits for a message
        NoBlock = 1,   // none waiting: 0
    };

    /// A message taken (sead::MessageQueue::pop; the engine's worker threads wait here for work, and each blocking
    GUEST_REPLACE(sead_message_queue_receive) /// receive is counted for the benchmarks' scene: ounce::CountSceneMessage)
    s64 Pop(BlockType blockType);

    nn::os::LightMessageQueueType queue;   // +0x00
};
static_assert(sizeof(MessageQueue) == 0x28);

/// A delegate thread's call (sead::IDelegate2<Thread*, s64>), run with the thread and each message. Its classes are
/// the game's; the Presentation Thread's (vt_present_thread_call) calls a member function of the frame's
struct GUEST_CLASS(vt_present_thread_call) ThreadCall {
    /// The call (+0x0)
    GUEST_VIRTUAL(0x0) void Invoke(Thread* pThread, s64 message);
    /// A member call's (sead::Delegate2's invoke, the Presentation Thread's class's): the object's member function,
    /// none without an object or a function; a virtual one (the adjustment's bit 0) read from the object's table at
    GUEST_REPLACE(frame_present_call_invoke) /// the function's offset
    void InvokeMember(Thread* pThread, s64 message);
    /// A member function of the game's object
    GUEST_CODE(frame_present_thread_proc) static void CallMember(engine::GuestCode code, u8* pObject, Thread* pThread,
                                                                 s64 message);

    const void* pVtable = nullptr;   // +0x00
    void* pObject = nullptr;         // +0x08
    u64 function = 0;                // +0x10: its code, or for a virtual function its offset in the object's table
    s64 adjustment = 0;              // +0x18: bit 0: the function is virtual; above: the bytes added to the object
};
static_assert(sizeof(ThreadCall) == 0x20);

/// sead's thread as the game made it: a message queue, a thread of the SDK's that takes its messages, and for a
/// sead::DelegateThread its call, run on each message. Its object is made by thread_sead_construct, its table set
/// after.
class GUEST_CLASS(vt_sead_delegate_thread) Thread {
public:
    enum class State : s32 {
        Initialized = 0,
        Running = 1,
        Terminated = 3,
    };

    /// Its deleting destructor (after QuitAndWait)
    GUEST_VIRTUAL(0x8) void Delete();
    /// The message put on its queue, without waiting for room when blockType is nonzero (sead_thread_send_message);
    /// whether it was sent
    GUEST_VIRTUAL(0x10) bool SendMessage(s64 message, s32 blockType);
    /// Its thread started
    GUEST_VIRTUAL(0x28) void Start();
    /// Its quit message sent, and its end waited for
    GUEST_VIRTUAL(0x40) void QuitAndWait();
    /// Its work (run_, +0x68): sead::Thread's takes its messages
    GUEST_VIRTUAL_DEFAULT(0x68, thread_sead_loop_b, RunMessages) void Run();
    /// A message's work (calc_, +0x70): sead::DelegateThread's runs its call
    GUEST_VIRTUAL_DEFAULT(0x70, thread_delegate_calc, CalcCall) void Calc(s64 message);

    /// Its SDK thread's function (sead's ThreadFunc): the thread in the thread manager's TLS slot; on one core (or
    /// none), that core's number + 1 in the core index's slot; its id; running, its work, then terminated
    GUEST_REPLACE(thread_sead_entry) static void Entry(Thread* pThread);
    /// sead::Thread::run_: each message taken (as its block type says) until the quit message, its work run on it
    GUEST_REPLACE(thread_sead_loop_b) void RunMessages();
    /// sead::DelegateThread::calc_: its call run with the thread and the message
    GUEST_REPLACE(thread_delegate_calc) void CalcCall(s64 message);

    const void* pVtable = nullptr;                 // +0x00
    u8 reserved08[0x28 - 0x08] = {};
    MessageQueue messageQueue;                     // +0x28
    u8 reserved50[0x98 - 0x50] = {};
    MessageQueue::BlockType blockType = MessageQueue::BlockType::Block;   // +0x98: of its receives
    u8 reserved9c[4] = {};
    s64 quitMessage = 0;                           // +0xa0
    u32 id = 0;                                    // +0xa8: its SDK thread's id
    State state = State::Initialized;              // +0xac
    u32 coreMask = 0;                              // +0xb0: the cores it may run on
    u8 reservedb4[4] = {};
    nn::os::ThreadType* pThreadType = nullptr;     // +0xb8: its SDK thread
    u8 reservedc0[0xd8 - 0xc0] = {};
    ThreadCall* pCall = nullptr;                   // +0xd8: a sead::DelegateThread's
};
static_assert(NN_OFFSETOF(Thread, messageQueue) == 0x28);
static_assert(NN_OFFSETOF(Thread, blockType) == 0x98);
static_assert(NN_OFFSETOF(Thread, quitMessage) == 0xa0);
static_assert(NN_OFFSETOF(Thread, id) == 0xa8);
static_assert(NN_OFFSETOF(Thread, coreMask) == 0xb0);
static_assert(NN_OFFSETOF(Thread, pThreadType) == 0xb8);
static_assert(NN_OFFSETOF(Thread, pCall) == 0xd8);
static_assert(sizeof(Thread) == 0xe0);

}  // namespace sead
