// setjmp and longjmp in lifted code.
//
// The guest's own (__setjmp and longjmp in the SDK, musl's with pointer-auth hashes) run as lifted code and save and restore
// the guest's registers themselves. What lifting breaks is longjmp's last instruction, BR x30 to where the setjmp call
// returns: in lifted code that address is the middle of a function of the PC's, not an entry. And the function that called
// setjmp may have returned by then: f_81681670 is a wrapper that returns setjmp's result, which works on the console because
// its stack frame is still intact when longjmp comes back to it.
//
// So the lifter makes each address a setjmp returns to an entry (ounce/lift, find_setjmp_owners), and calls every function
// that calls setjmp (an owner) through hos_sj_call, whose frame of the PC's is alive while the owner runs and after it has
// returned. longjmp's BR, which it lifts as hos_longjmp (horizon.toml, longjmp_names), goes back into that frame, which runs
// the owner's code from the address: what the owner would have done, ending in its own return to the caller.
#include <atomic>
#include <cstring>

#include "guest/guest_Context.h"
#include "guest_Lifted.h"
#include "host/host_Log.h"
#include "ounce/ounce_SettingKeys.h"

namespace guest {

namespace {

/// The addresses the setjmp calls of an owner return to, and the lifted code from each (a null one: no more)
struct JumpTargets {
    static constexpr int kCount = 4;

    uint64_t addresses[kCount];
    Code codes[kCount];
};

/// What guest_JumpSave keeps of the PC's registers: those a call leaves as they were, its stack pointer and its return
/// address (guest_Jump.<system>.S, which knows the places)
struct alignas(16) HostRegisters {
    uint8_t bytes[256];
};

}  // namespace

}  // namespace guest

extern "C" {
/// guest_Jump.<system>.S: 0; and again `value`, once guest_JumpBack goes back into the frame that called it, which must still run
__attribute__((returns_twice)) int guest_JumpSave(void* pRegisters);
[[noreturn]] void guest_JumpBack(const void* pRegisters, int value);
}

namespace guest {

namespace {

using Hex = unsigned long long;

/// A running call of a setjmp owner
struct JumpFrame {
    JumpTargets targets;
    HostRegisters registers;
    int target;   ///< the one a longjmp came to
};

/// The calling thread's, innermost last
class JumpStack {
public:
    /// When 256 are nested the outermost goes, the least likely to be jumped to
    JumpFrame& Push(const JumpTargets& targets) {
        if (m_Depth == kCapacity) {
            std::memmove(&m_Frames[0], &m_Frames[1], sizeof(JumpFrame) * (kCapacity - 1));
            --m_Depth;
            if (!m_IsOverflowLogged) host::Log("setjmp: more than %d nested setjmp owners on this thread", kCapacity);
            m_IsOverflowLogged = true;
        }
        JumpFrame& frame = m_Frames[m_Depth++];
        frame.targets = targets;
        return frame;
    }
    /// The frame and those above it, which a longjmp past them has left
    void Pop(const JumpFrame& frame) {
        const int i = static_cast<int>(&frame - m_Frames);
        if (i >= 0 && i < m_Depth) m_Depth = i;   // (not when a fiber has brought it to another thread)
    }
    /// The innermost frame an owner's setjmp in which returns to the address, the innermost on the stack now; null: none
    JumpFrame* FindTarget(uint64_t address, int* pDropped) {
        for (int i = m_Depth - 1; address != 0 && i >= 0; --i) {
            JumpFrame& frame = m_Frames[i];
            for (int k = 0; k < JumpTargets::kCount; ++k) {
                if (frame.targets.addresses[k] != address || !frame.targets.codes[k]) continue;
                frame.target = k;
                *pDropped = m_Depth - 1 - i;
                m_Depth = i + 1;
                return &frame;
            }
        }
        return nullptr;
    }

private:
    static constexpr int kCapacity = 256;

    JumpFrame m_Frames[kCapacity];
    int m_Depth = 0;
    bool m_IsOverflowLogged = false;
};
/// Made at a thread's first owner, and never freed (few threads have one)
constinit thread_local JumpStack* t_pStack = nullptr;

/// (the calling thread's stack looked up anew: a fiber may have changed threads in the call)
[[gnu::noinline]] void Pop(const JumpFrame& frame) {
    if (t_pStack) t_pStack->Pop(frame);
}

void LogOwner(uint64_t address) {
    static constinit std::atomic<int> s_Logged{0};
    if (s_Logged.fetch_add(1, std::memory_order_relaxed) < 8) host::Log("sj: call of a setjmp owner (setjmp returns to %#llx)", static_cast<Hex>(address));
}

}  // namespace

}  // namespace guest

extern "C" {

using namespace guest;

/// The lifted code's call of a setjmp owner (ounce/lift, sjcall_<owner>)
void hos_sj_call(GuestContext* A64_NOESC pContext, Code owner, uint64_t address0, uint64_t address1, uint64_t address2, uint64_t address3,
                 A64Fn code0, A64Fn code1, A64Fn code2, A64Fn code3) {
    static const bool s_IsLogged = host::GetSettings().Get(ounce::setting::DBG_SJ);
    if (s_IsLogged) LogOwner(address0);
    if (!t_pStack) t_pStack = new JumpStack;
    JumpFrame& frame = t_pStack->Push({{address0, address1, address2, address3}, {code0, code1, code2, code3}});
    if (guest_JumpSave(&frame.registers) == 0) {
        owner(pContext);
    } else {
        frame.targets.codes[frame.target](pContext);
    }
    Pop(frame);
}

/// longjmp's BR, at pc: with no owner's call on this thread that has a setjmp returning to `target`, the process ends
[[noreturn]] void hos_longjmp(GuestContext* pContext, uint64_t target, uint64_t pc) {
    int dropped = 0;
    const JumpFrame* pFrame = t_pStack ? t_pStack->FindTarget(target, &dropped) : nullptr;
    if (!pFrame) {
        host::Fatal("longjmp at %#llx to %#llx: no call of a setjmp owner returning there is running on this thread", static_cast<Hex>(pc),
                    static_cast<Hex>(target));
    }
    static constinit std::atomic<int> s_Logged{0};
    if (s_Logged.fetch_add(1, std::memory_order_relaxed) < 4) {
        host::Log("longjmp to %#llx (value %llu, %d slots above dropped)", static_cast<Hex>(target), static_cast<Hex>(pContext->x[0]), dropped);
    }
    guest_JumpBack(&pFrame->registers, 1);
}

}  // extern "C"
