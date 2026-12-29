// setjmp and longjmp in lifted code.
//
// The guest's own (__setjmp and longjmp in the SDK, musl's with pointer-auth hashes) run as lifted code and save and restore
// the guest's registers themselves. What lifting breaks is longjmp's last instruction, BR x30 to where the setjmp call
// returns: in lifted code that address is the middle of a function of the PC's, not an entry. And the function that called
// setjmp may have returned by then: f_81681670 is a wrapper that returns setjmp's result, which works on the console because
// its stack frame is still intact when longjmp comes back to it.
//
// So where a function calls setjmp (an owner), the lifter puts a setjmp of the PC's after the call (Op::SjSave): hos_sj_push
// names the address the call returns to, and guest_JumpSave, in the owner's own frame of the PC's, returns once, and again when
// longjmp's BR, which it lifts as hos_longjmp (horizon.toml, longjmp_names), goes to that address. The registers that the
// guest's longjmp has restored by then are the owner's own values, as its code after the call has them. The owner lets go of its
// frames as it returns (hos_sj_mark, hos_sj_release).
#include <atomic>
#include <cstdint>
#include <cstring>

#include "guest/hos_guest.h"
#include "host/host_Log.h"

namespace guest {

namespace {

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

/// A setjmp call of an owner that is running
struct JumpFrame {
    uint64_t address;   ///< that it returns to
    HostRegisters registers;
    HosCallSite site;   ///< what logs read of the thread's calls, as it was
};

/// The calling thread's, innermost last
class JumpStack {
public:
    /// The frame of the call that returns to the address, in the owner entered at `mark`: the one it has, or a new one. When 256
    /// are nested the outermost goes, the least likely to be jumped to
    JumpFrame& Push(uint64_t mark, uint64_t address) {
        for (uint64_t i = mark - m_Dropped < static_cast<uint64_t>(m_Depth) ? mark - m_Dropped : static_cast<uint64_t>(m_Depth); i < static_cast<uint64_t>(m_Depth); ++i) {
            if (m_Frames[i].address == address) return m_Frames[i];
        }
        if (m_Depth == kCapacity) {
            std::memmove(&m_Frames[0], &m_Frames[1], sizeof(JumpFrame) * (kCapacity - 1));
            --m_Depth;
            ++m_Dropped;
            if (!m_IsOverflowLogged) host::Log("setjmp: more than %d nested setjmp owners on this thread", kCapacity);
            m_IsOverflowLogged = true;
        }
        JumpFrame& frame = m_Frames[m_Depth++];
        frame.address = address;
        frame.site = hos_call_site;
        return frame;
    }
    /// How many frames there have been below the next one
    uint64_t GetMark() const { return m_Dropped + static_cast<uint64_t>(m_Depth); }
    /// The frames from the mark on, those of an owner that returns and of any above it that a longjmp has left
    void Release(uint64_t mark) {
        if (mark < GetMark()) m_Depth = mark > m_Dropped ? static_cast<int>(mark - m_Dropped) : 0;
    }
    /// The innermost frame that returns to the address, the innermost on the stack now; null: none
    JumpFrame* FindTarget(uint64_t address, int* pDropped) {
        for (int i = m_Depth - 1; address != 0 && i >= 0; --i) {
            if (m_Frames[i].address != address) continue;
            *pDropped = m_Depth - 1 - i;
            m_Depth = i + 1;
            return &m_Frames[i];
        }
        return nullptr;
    }

    uint64_t value = 0;   ///< the running longjmp's

private:
    static constexpr int kCapacity = 256;

    JumpFrame m_Frames[kCapacity];
    int m_Depth = 0;
    uint64_t m_Dropped = 0;
    bool m_IsOverflowLogged = false;
};
/// Made at a thread's first owner, and never freed (few threads have one)
constinit thread_local JumpStack* t_pStack = nullptr;

/// (the calling thread's stack looked up anew at each: a fiber may have changed threads since)
[[gnu::noinline]] JumpStack& GetStack() {
    if (!t_pStack) t_pStack = new JumpStack;
    return *t_pStack;
}

}  // namespace

}  // namespace guest

extern "C" {

using namespace guest;

/// An owner is entered, and left. (A fiber that its thread changed under between the two leaves the frames to the thread's
/// next owner that returns)
uint64_t hos_sj_mark() { return GetStack().GetMark(); }
void hos_sj_release(uint64_t mark) { GetStack().Release(mark); }
/// An owner's setjmp call that returns to `address` has: the registers that its guest_JumpSave fills
void* hos_sj_push(uint64_t mark, uint64_t address) { return &GetStack().Push(mark, address).registers; }
/// What that setjmp returns, by guest_JumpSave's result
uint64_t hos_sj_value(int jumped) { return jumped != 0 ? GetStack().value : 0; }

/// longjmp's BR, at pc, x0 `value`: with no owner on this thread that has a setjmp returning to `target`, the process ends
[[noreturn]] void hos_longjmp(uint64_t target, uint64_t pc, uint64_t value) {
    int dropped = 0;
    JumpStack& stack = GetStack();
    const JumpFrame* pFrame = stack.FindTarget(target, &dropped);
    if (!pFrame) {
        host::Fatal("longjmp at %#llx to %#llx: no call of a setjmp owner returning there is running on this thread", static_cast<Hex>(pc),
                    static_cast<Hex>(target));
    }
    stack.value = value;
    hos_call_site = pFrame->site;   // (a call of the host's that the jump leaves had its own)
    static constinit std::atomic<int> s_Logged{0};
    if (s_Logged.fetch_add(1, std::memory_order_relaxed) < 4) {
        host::Log("longjmp to %#llx (value %llu, %d slots above dropped)", static_cast<Hex>(target), static_cast<Hex>(value), dropped);
    }
    guest_JumpBack(&pFrame->registers, 1);
}

}  // extern "C"
