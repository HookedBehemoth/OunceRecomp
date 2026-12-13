// sead's thread: its SDK thread's function, its message loop and a delegate thread's call (the Presentation Thread
// runs nothing else of the game's but SDK calls)
#include "sead/sead_Thread.h"

#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_RenderPipeline.h"
#include "ounce/ounce_Diagnostics.h"

namespace sead {

s64 MessageQueue::Pop(BlockType blockType) {
    u64 message = 0;
    if (blockType == BlockType::Block) {
        ounce::CountSceneMessage();
        nn::os::ReceiveLightMessageQueue(&message, &queue);
        return static_cast<s64>(message);
    }
    return nn::os::TryReceiveLightMessageQueue(&message, &queue) ? static_cast<s64>(message) : 0;
}

void ThreadCall::InvokeMember(Thread* pThread, s64 message) {
    const bool isVirtual = (adjustment & 1) != 0;
    if (pObject == nullptr || (function == 0 && !isVirtual)) return;
    u8* pTarget = static_cast<u8*>(pObject) + (adjustment >> 1);
    u64 code = function;
    if (isVirtual) code = *reinterpret_cast<const u64*>(*reinterpret_cast<u8* const*>(pTarget) + function);
    CallMember(static_cast<engine::GuestCode>(code), pTarget, pThread, message);
}

void Thread::Entry(Thread* pThread) {
    nn::os::SetTlsValue(gsys::s_pThreadRegistry->threadSlot, reinterpret_cast<u64>(pThread));
    const u32 cores = pThread->coreMask;
    if ((cores & (cores - 1)) == 0) {
        const s64 coreIndex = nn::os::GetCurrentCoreNumber() + 1;
        nn::os::SetTlsValue(gsys::s_CoreIndexSlot, static_cast<u64>(coreIndex));
    }
    pThread->id = static_cast<u32>(nn::os::GetThreadIdOfGame(pThread->pThreadType));
    pThread->state = State::Running;
    pThread->Run();
    pThread->state = State::Terminated;
}

void Thread::RunMessages() {
    for (s64 message = messageQueue.Pop(blockType); message != quitMessage; message = messageQueue.Pop(blockType)) {
        Calc(message);
    }
}

void Thread::CalcCall(s64 message) { pCall->Invoke(this, message); }

}  // namespace sead
