#include "guest/guest_Call.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "guest/guest_Memory.h"
#include "guest/guest_Thread.h"
#include "guest_CallStacks.h"
#include "guest_Lifted.h"
#include "host/host_Log.h"

// The registers that a patch's entry reads and writes (guest_BoundaryCode.h) and a twin run puts back
static_assert(offsetof(GuestContext, x) == HOS_CTX_X && offsetof(GuestContext, vreg) == HOS_CTX_V && sizeof(GuestContext) == HOS_CTX_SIZE);

namespace guest {

namespace {

/// The stacks of the calls. The lifted code keeps its SP as an SSA value, so a host function cannot know where the running
/// guest frames end: each call has a stack of its own, and one below it another. A call may come back on another thread (a
/// fiber's switch): its stack goes to that thread's free ones
class CallStacks {
public:
    static constexpr uint32_t kMostArguments = 0x80000;

    uint64_t Take() {
        return m_Count != 0 ? m_Tops[--m_Count] : GetMemory().AllocateRegion(kSize, 0x1000) + kSize - kRoom;
    }
    void Give(uint64_t top) {
        if (m_Count < kKept) m_Tops[m_Count++] = top;
        else GetMemory().FreeRegion(top + kRoom - kSize);
    }
    void FreeAll() {
        while (m_Count != 0) GetMemory().FreeRegion(m_Tops[--m_Count] + kRoom - kSize);
    }
    int CopyRanges(uint64_t (*pOut)[2], int capacity) const {
        const int count = m_Count < capacity ? m_Count : capacity;
        for (int i = 0; i < count; ++i) {
            pOut[i][0] = m_Tops[i] + kRoom - kSize;
            pOut[i][1] = kSize - kRoom;
        }
        return count;
    }

private:
    static constexpr uint64_t kSize = 0x100000;
    static constexpr uint64_t kRoom = 0x400;   ///< (left free above the first frame)
    static constexpr int kKept = 64;

    uint64_t m_Tops[kKept];
    int m_Count = 0;
};
constinit thread_local CallStacks t_Stacks{};
// (the thread looked up at each: a compiler that keeps its address over the call would give the stack to the wrong one)
[[gnu::noinline]] uint64_t TakeStack() { return t_Stacks.Take(); }
[[gnu::noinline]] void GiveStack(uint64_t top) { t_Stacks.Give(top); }

/// The callee-visible registers, put back as they were
class SavedRegisters {
public:
    explicit SavedRegisters(Context& context) : m_Context(context), m_Flags{context.n, context.z, context.c, context.v} {
        std::memcpy(m_X, context.x, sizeof(m_X));
        std::memcpy(m_V, context.vreg, sizeof(m_V));
    }
    ~SavedRegisters() {
        std::memcpy(m_Context.x, m_X, sizeof(m_X));
        std::memcpy(m_Context.vreg, m_V, sizeof(m_V));
        m_Context.n = m_Flags[0], m_Context.z = m_Flags[1], m_Context.c = m_Flags[2], m_Context.v = m_Flags[3];
    }
    SavedRegisters(const SavedRegisters&) = delete;
    SavedRegisters& operator=(const SavedRegisters&) = delete;

private:
    Context& m_Context;
    uint64_t m_X[32], m_V[32][2];
    uint8_t m_Flags[4];
};

/// `ownStack`: the SP the caller gives; 0: a stack of the call's own
void Run(const char* pLabel, uint64_t code, const CallArguments& arguments, uint64_t ownStack, const void* pStack, uint32_t stackSize,
         CallResults* pResults) {
    Context* pContext = Thread::CurrentContext();
    if (!pContext) host::Fatal("%s: a guest call on a host thread (it has no guest context)", pLabel);
    const SavedRegisters saved(*pContext);
    for (int i = 0; i < 9; ++i) {
        if ((arguments.xs >> i & 1) != 0) pContext->x[i] = arguments.x[i];
    }
    for (int i = 0; i < 8; ++i) {
        if ((arguments.vs >> i & 1) != 0) std::memcpy(pContext->vreg[i], arguments.v[i], sizeof(arguments.v[i]));
    }
    const uint64_t top = ownStack != 0 ? ownStack : TakeStack();
    const uint64_t sp = top - stackSize;   // (AAPCS64 counts the arguments up from the callee's SP)
    if (stackSize != 0) std::memcpy(reinterpret_cast<void*>(sp), pStack, stackSize);
    pContext->x[31] = sp;
    pContext->x[30] = 0;
    // (every code pointer is a host function's: one below 4 GB is a guest address, which the game is never given)
    if (code >> 32 == 0) host::Fatal("%s: %#llx is no host function", pLabel, static_cast<unsigned long long>(code));
    reinterpret_cast<Code>(code)(pContext);
    if (ownStack == 0) GiveStack(top);
    pResults->x0 = pContext->x[0];
    pResults->x1 = pContext->x[1];
    std::memcpy(pResults->v, pContext->vreg, sizeof(pResults->v));
}

/// debug.dlist's issuers (hos_guest.h): the patches' labels on this thread, innermost last
struct IssuerStack {
    static constexpr int kCapacity = 32;

    const char* pLabels[kCapacity];
    int depth;   ///< (may be past the capacity: those labels are not kept)
};
constinit thread_local IssuerStack t_Issuers{};

}  // namespace

void Call(const char* pLabel, uint64_t code, const CallArguments& arguments, const void* pStack, uint32_t stackSize, CallResults* pResults) {
    if ((stackSize & 15) != 0 || stackSize > CallStacks::kMostArguments) host::Fatal("%s: %u bytes of stack arguments", pLabel, stackSize);
    Run(pLabel, code, arguments, 0, pStack, stackSize, pResults);
}

void CallOnStack(const char* pLabel, uint64_t code, const CallArguments& arguments, uint64_t sp, CallResults* pResults) {
    Run(pLabel, code, arguments, sp, nullptr, 0, pResults);
}

void KeepIssuers(bool keeps) { hos_issuer_armed = keeps ? 1 : 0; }
void CopyIssuers(std::span<const char*> labels, uint64_t* pFrames, int* pFrameCount) {
    const int kept = std::min(t_Issuers.depth, IssuerStack::kCapacity);
    for (int i = 0; i < static_cast<int>(labels.size()); ++i) labels[static_cast<size_t>(i)] = i < kept ? t_Issuers.pLabels[kept - 1 - i] : nullptr;
    *pFrameCount = Thread::CopyCallFrames(pFrames, *pFrameCount);
}

void detail::FreeCallStacks() { t_Stacks.FreeAll(); }

}  // namespace guest

extern "C" {

using namespace guest;

void hos_guest_fn(const char* who, int own_sp, uint64_t sp, uint64_t fn, const HosGuestArgs* a, HosGuestRet* r) {
    Run(who, fn, *a, own_sp != 0 ? sp : 0, nullptr, 0, r);
}
void hos_guest_call(const char* who, uint64_t fn, const HosGuestArgs* a, const void* stack, uint32_t stack_size, HosGuestRet* r) {
    Call(who, fn, *a, stack, stack_size, r);
}
int hos_call_stacks(uint64_t (*out)[2], int cap) { return t_Stacks.CopyRanges(out, cap); }

volatile int32_t hos_issuer_armed;
int hos_issuer_push(const char* label) {
    if (t_Issuers.depth < IssuerStack::kCapacity) t_Issuers.pLabels[t_Issuers.depth] = label;
    return t_Issuers.depth++;
}
void hos_issuer_pop(int depth) { t_Issuers.depth = depth; }

}  // extern "C"
