// The guest without a game: a small image, functions of the test's in place of lifted ones. The floating-point mode, setjmp's
// owners, calls and the registers they leave, threads, fibers, the kernel's waits, the memory's ranges and page counts.
#include <xmmintrin.h>

#include <atomic>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <vector>

#include "child_process.h"
#include "guest/guest_BoundaryCode.h"
#include "guest/guest_BoundaryCode.h"
#include "guest/guest_Call.h"
#include "guest/guest_Crash.h"
#include "guest/guest_CodePointers.h"
#include "guest/guest_CorePlacement.h"
#include "guest/guest_Fiber.h"
#include "guest/guest_FloatingPoint.h"
#include "guest/guest_Kernel.h"
#include "guest/guest_Memory.h"
#include "guest/guest_SupervisorCalls.h"
#include "guest/guest_Thread.h"
#include "guest_FixedAddresses.h"
#include "guest_Lifted.h"
#include "guest_ThreadStart.h"
#include "host/host_Clock.h"
#include "host/host_Settings.h"
#include "nn/os/os_Event.h"
#include "nn/os/os_MultiWait.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "nn/os/os_Thread.h"
#include "settings_table.h"
#include "test_harness.h"

using namespace guest;

#if defined(__GLIBC__)
// ---- the calling thread's allocations, counted ----
constinit thread_local int t_AllocationCount = 0;
extern "C" void* __libc_malloc(size_t size);
extern "C" void* malloc(size_t size) {
    ++t_AllocationCount;
    return __libc_malloc(size);
}
#endif

extern "C" {
uint64_t hos_sj_mark();
void hos_sj_release(uint64_t mark);
void* hos_sj_push(uint64_t mark, uint64_t address);
uint64_t hos_sj_value(int jumped);
__attribute__((returns_twice)) int guest_JumpSave(void* pRegisters);
[[noreturn]] void hos_longjmp(uint64_t target, uint64_t pc, uint64_t value);

// ---- the image, as the lift writes it: two functions, three words that hold addresses ----
void Echo();
void Hook();
alignas(16) uint8_t hos_image_mem[0x4000];
extern const uint64_t hos_image_base = 0x80000000, hos_image_end = 0x80004000, hos_program_id = 0x0100000000010000;
extern const uint64_t hos_thread_start_hook = 0x80000110, hos_thread_exit_hook = 0;
extern const uint32_t a64_code_fn_count = 2, a64_code_fn_addr[] = {0x80001000, 0x80001100};
extern const Code a64_code_fn_ptr[] = {Echo, Hook};
extern const uint32_t a64_code_slot_count = 2, a64_code_slot[] = {0x80000100, 0x80000110}, a64_code_slot_fn[] = {0, 1};
extern const uint32_t a64_data_slot_count = 1, a64_data_slot[] = {0x80000108};
}

namespace {

constexpr uint64_t kStackSize = 0x10000;

/// What the image's function does: x0 + x1 * 2, and that inverted in x1; what it was given of the rest
uint64_t g_EchoSp = 0, g_EchoStack = 0;
double g_EchoValue = 0;

template <typename T>
uint64_t ToWord(T* pObject) {
    return reinterpret_cast<uint64_t>(pObject);
}

}  // namespace

/// A guest function that runs kRun(x0, sp), whose result is its x0
template <auto kRun>
HOS_GUEST_CC uint64_t Guest(HOS_GUEST_PARAMS) {
    return kRun(x0, sp);
}
template <auto kRun>
Code CodeOf() {
    return reinterpret_cast<Code>(&Guest<kRun>);
}

/// (the names the image's tables have, of another type)
HOS_GUEST_CC guest::WordPair EchoCode(HOS_GUEST_PARAMS) asm("Echo");
HOS_GUEST_CC guest::WordPair EchoCode(HOS_GUEST_PARAMS) {
    g_EchoSp = sp;
    std::memcpy(&g_EchoStack, reinterpret_cast<const void*>(sp), sizeof(g_EchoStack));
    double value;
    std::memcpy(&value, &v0, sizeof(value));
    g_EchoValue = value;
    return {x0 + x1 * 2, ~(x0 + x1 * 2)};
}

/// The SDK's hook gives the thread its thread pointer
HOS_GUEST_CC void HookCode(HOS_GUEST_PARAMS) asm("Hook");
HOS_GUEST_CC void HookCode(HOS_GUEST_PARAMS) {
    const uint64_t region = Thread::CurrentContext()->tpidrro_el0;
    std::memcpy(reinterpret_cast<void*>(region + 0x1F0), &region, sizeof region);
}

namespace {

// ---- the floating-point mode ----

constexpr uint64_t kFlushToZero = 1u << 24;
constexpr uint64_t RoundingMode(uint64_t mode) { return mode << 22; }

void TestMxcsr() {
    NN_TEST_CHECK(ToMxcsr(0) == 0x1F80 && ToMxcsr(kFlushToZero) == 0x9FC0);
    NN_TEST_CHECK(ToMxcsr(RoundingMode(1)) == 0x5F80 && ToMxcsr(RoundingMode(2)) == 0x3F80);   // (up, down)
    NN_TEST_CHECK(ToMxcsr(RoundingMode(3) | kFlushToZero) == 0xFFC0);

    // MSR FPCR keeps the context's bits above 31, which are the host's, and MXCSR's sticky ones
    Context context{};
    context.fpcr = uint64_t{1} << 32;
    _mm_setcsr(0x1F80 | 0x20);
    a64_fpcr_write(&context, 0xFFFFFFFF00000000 | kFlushToZero);
    NN_TEST_CHECK(context.fpcr == (uint64_t{1} << 32 | kFlushToZero) && a64_fpcr_read(&context) == kFlushToZero && _mm_getcsr() == (0x9FC0 | 0x20));
    volatile float tiny = 1e-40f, small = 1e-30f;
    NN_TEST_CHECK(tiny * 1.0f == 0.0f && small * small == 0.0f);

    // MRS FPSR: the context's with the sticky bits, a denormal operand's under FZ alone; MSR FPSR clears them
    _mm_setcsr(_mm_getcsr() & ~kMxcsrFlags);
    volatile float one = 1, three = 3, zero = 0, result = one / three;
    result = one / zero;
    (void)result;
    context.fpsr = 1u << 27;
    NN_TEST_CHECK(a64_fpsr_read(&context) == (1u << 27 | 16 | 2));
    a64_fpsr_write(&context, 0);
    NN_TEST_CHECK((_mm_getcsr() & kMxcsrFlags) == 0 && a64_fpsr_read(&context) == 0);
    context.fpcr = 0;
    a64_fpcr_sync(&context);
    for (const auto [bit, flag] : {std::pair{1u, 1u}, {4u, 2u}, {8u, 4u}, {16u, 8u}, {32u, 16u}, {2u, 0u}}) {
        _mm_setcsr(0x1F80 | bit);
        NN_TEST_CHECK(a64_fpsr_read(&context) == flag);
    }
    context.fpcr = kFlushToZero;
    _mm_setcsr(0x1F80 | 2);
    NN_TEST_CHECK(a64_fpsr_read(&context) == 128);
    _mm_setcsr(0x1F80);
}

// ---- setjmp ----

constexpr uint64_t kOuter = 0x81000010, kInner = 0x81000020;
/// An owner: a function with a setjmp whose call returns to Target; what the setjmp returned, 0 once pRun has
template <uint64_t Target>
[[gnu::noinline]] uint64_t CallOwner(void (*pRun)()) {
    const uint64_t mark = hos_sj_mark();
    const uint64_t value = hos_sj_value(guest_JumpSave(hos_sj_push(mark, Target)));
    if (value == 0) pRun();
    hos_sj_release(mark);
    return value;
}
/// The end of the guest's longjmp
[[noreturn]] void Jump(uint64_t target, uint64_t value) { hos_longjmp(target, 0x8504ee48, value); }

void TestJumps() {
    static bool s_IsTailRun, s_IsInnerDone;
    s_IsTailRun = s_IsInnerDone = false;
    const uint64_t mark = hos_sj_mark();
    NN_TEST_CHECK(CallOwner<kOuter>([] {}) == 0 && hos_sj_mark() == mark);   // (one that returns)

    void (*const jumps)() = [] {
        Jump(kOuter, 7);
        s_IsTailRun = true;
    };
    NN_TEST_CHECK(CallOwner<kOuter>(jumps) == 7 && !s_IsTailRun && hos_sj_mark() == mark);

    // An inner owner's callee to the outer owner, past the inner call, and to the inner's own, after which the outer goes on
    const uint64_t past = CallOwner<kOuter>([] {
        CallOwner<kInner>([] { Jump(kOuter, 9); });
        s_IsTailRun = true;
    });
    NN_TEST_CHECK(past == 9 && !s_IsTailRun && hos_sj_mark() == mark);
    static uint64_t s_Inner;
    const uint64_t outer = CallOwner<kOuter>([] {
        s_Inner = CallOwner<kInner>([] { Jump(kInner, 5); });
        s_IsInnerDone = true;
    });
    NN_TEST_CHECK(outer == 0 && s_Inner == 5 && s_IsInnerDone && hos_sj_mark() == mark);

    // An owner that calls setjmp again has one frame of it
    const uint64_t again = hos_sj_mark();
    void* pFirst = hos_sj_push(again, kOuter);
    NN_TEST_CHECK(hos_sj_push(again, kOuter) == pFirst && hos_sj_push(again, kInner) != pFirst && hos_sj_mark() == again + 2);
    hos_sj_release(again);

    // Many in a row: the PC's stack does not grow
    uintptr_t first = 0, last = 0;
    for (int i = 0; i < 100000; ++i) {
        char here;
        CallOwner<kOuter>(jumps);
        last = reinterpret_cast<uintptr_t>(&here);
        if (i == 0) first = last;
    }
    NN_TEST_CHECK(first == last && !s_IsTailRun);

    // 300 nested: the 256 innermost can be jumped to
    static int s_Depth, s_Landed;
    s_Depth = s_Landed = 0;
    static void (*const s_Nest)() = [] {
        if (++s_Depth < 300) s_Landed += CallOwner<kOuter>(s_Nest) != 0;
        else Jump(kOuter, 1);
    };
    s_Landed += CallOwner<kOuter>(s_Nest) != 0;
    NN_TEST_CHECK(s_Landed == 1);
}

// ---- memory ----

void TestImage() {
    const uint64_t words[] = {0x80001000, 0x80000200, 0x80001100};
    std::memcpy(hos_image_mem + 0x100, words, sizeof(words));
    RelocateImage();
    uint64_t relocated[3];
    std::memcpy(relocated, hos_image_mem + 0x100, sizeof(relocated));
    NN_TEST_CHECK(relocated[0] == reinterpret_cast<uint64_t>(&Echo) && relocated[1] == ToWord(hos_image_mem) + 0x200);
    NN_TEST_CHECK(a64_guest_of(relocated[0]) == 0x80001000 && a64_guest_of(relocated[2]) == 0x80001100);
}

void TestMemory() {
    Memory& memory = GetMemory();
    NN_TEST_CHECK(memory.GetProgramSize() == 0x4000 && memory.GetTotalSize() == uint64_t{9809} << 20 && memory.GetHeapCapacity() == uint64_t{16} << 30);
    NN_TEST_CHECK(memory.Contains(ToWord(hos_image_mem), 0x4000) && !memory.Contains(ToWord(hos_image_mem), 0x4001) && !memory.Contains(0, 1));

    // The heap: its blocks, and what a smaller one loses
    const uint64_t megabyte = 1 << 20, heap = memory.GetHeap().base;
    NN_TEST_CHECK(memory.AllocateHeapBlock(1) == 0 && !memory.Find(heap) && memory.ResizeHeap(16 * megabyte) && !memory.ResizeHeap(uint64_t{17} << 30));
    NN_TEST_CHECK(memory.AllocateHeapBlock(10 * megabyte) == heap && memory.AllocateHeapBlock(7 * megabyte) == 0);
    NN_TEST_CHECK(memory.AllocateHeapBlock(6 * megabyte) == heap + 10 * megabyte && memory.GetHeapUsed() == 16 * megabyte);
    std::memset(reinterpret_cast<void*>(heap), 1, 16 * megabyte);
    NN_TEST_CHECK(memory.ResizeHeap(megabyte) && memory.ResizeHeap(16 * megabyte));
    NN_TEST_CHECK(*reinterpret_cast<uint8_t*>(heap + megabyte - 1) == 1 && *reinterpret_cast<uint8_t*>(heap + megabyte) == 0);

    // The regions, and the pages the game maps in them: each once, unmapped when whole
    const uint64_t used = memory.GetUsedSize(), region = memory.AllocateRegion(0x12345, 0x200000), other = memory.AllocateRegion(0x1000, 1);
    NN_TEST_CHECK(region % 0x200000 == 0 && memory.Contains(region, 0x13000) && !memory.Contains(region, 0x13001));
    const std::optional<MemoryRange> found = memory.Find(region + 0x5000);
    NN_TEST_CHECK(found && found->base == region && found->size == 0x13000 && found->kind == MemoryKind::Region);
    memory.NotePages(region + 0x800, 0x1000, true);
    memory.NotePages(region + 0x1000, 0x1000, true);
    NN_TEST_CHECK(memory.GetUsedSize() == used + 0x2000);
    memory.NotePages(region + 0x800, 0x1000, false);
    NN_TEST_CHECK(memory.GetUsedSize() == used + 0x2000);
    memory.NotePages(region, 0x1000, false);
    memory.NotePages(memory.GetVirtualHeap().base, 0x3000, true);
    memory.NotePages(heap, 0x3000, true);   // (the heap counts whole)
    NN_TEST_CHECK(memory.GetUsedSize() == used + 0x4000);
    MemoryRange ranges[8];
    NN_TEST_CHECK(memory.CopyRanges(ranges, 8) == 6 && ranges[0].kind == MemoryKind::Image && ranges[1].size == 16 * megabyte && ranges[4].base == region);
    memory.FreeRegion(region);
    NN_TEST_CHECK(memory.GetUsedSize() == used + 0x3000 && !memory.Contains(region, 1) && memory.Contains(other, 0x1000));
    memory.FreeRegion(other);
    memory.NotePages(memory.GetVirtualHeap().base, 0x3000, false);
    NN_TEST_CHECK(memory.GetUsedSize() == used && memory.CopyRanges(ranges, 1) == 4);

    const uint64_t a = memory.AllocateSystem(10, 0x100), b = memory.AllocateSystem(10, 0x100);
    NN_TEST_CHECK(a % 0x100 == 0 && b == a + 0x100 && memory.GetSystem().Contains(b));
}

void TestFixedAddresses() {
    static FixedAddresses s_Addresses;
    const auto take = [](uint64_t owner, const char* pName, uint64_t size, uint64_t alignment) {
        return s_Addresses.Take(owner, pName, size, alignment);
    };
    // (the addresses of the runs so far, which the saved states of a run under mem.fixed hold)
    NN_TEST_CHECK(take(1, "MainThread", 0x10000, 0x10000) == 0x335700000000 && take(1, "MainThread", 0x10000, 0x10000) == 0x335700010000);
    NN_TEST_CHECK(take(3, "Resource Memory", 0x100000, 0x1000) == 0x3dda20000000);
    NN_TEST_CHECK(take(1, "MainThread", uint64_t{3} << 29, 0x200000) == 0x157500000000);   // (larger than a window)
    NN_TEST_CHECK(take(2, "Resource Memory", 300 << 20, 0x10000) == 0x1b9820000000 && take(2, "Resource Memory", 300 << 20, 0x10000) == 0x1b9840000000);
}

/// Threads of one name that end give their rows back, and no window: each thread's addresses are what they are when none ends
void TestFixedAddressesOfManyThreads() {
    static FixedAddresses s_Ending, s_Staying;
    constexpr uint64_t kThreads = 3000;
    bool isSame = true;
    for (uint64_t owner = 1; owner <= kThreads; ++owner) {
        const uint64_t address = s_Ending.Take(owner, "Remade", 0x10000, 0x10000);
        s_Ending.Forget(owner);
        isSame = isSame && address != 0 && address == s_Staying.Take(owner, "Remade", 0x10000, 0x10000);
    }
    NN_TEST_CHECK(isSame && s_Ending.GetKeyCount() == 0 && s_Staying.GetKeyCount() == static_cast<int>(kThreads));
    bool isFixed = true;   // (more threads than there are rows)
    for (uint64_t owner = kThreads + 1; owner <= 5 * kThreads; ++owner) {
        isFixed = isFixed && s_Ending.Take(owner, "Remade", 0x10000, 0x10000) >= FixedAddresses::kRegions;
        s_Ending.Forget(owner);
    }
    NN_TEST_CHECK(isFixed && s_Ending.GetKeyCount() == 0);
}

void TestFixedAddressesFull() {
    static FixedAddresses s_Rows, s_Windows;
    uint64_t rows = 0;
    while (rows < 10000 && s_Rows.Take(rows + 1, "Many", 0x10000, 0x10000) != 0) ++rows;
    NN_TEST_CHECK(rows == 4096 && s_Rows.Take(1, "Many", 0x20000, 0x10000) == 0);
    NN_TEST_CHECK(s_Rows.Take(1, "Many", 0x10000, 0x10000) != 0);   // (the threads that have their rows go on)
    s_Rows.Forget(7);
    NN_TEST_CHECK(s_Rows.GetKeyCount() == 4095 && s_Rows.Take(20000, "Many", 0x10000, 0x10000) != 0);

    constexpr uint64_t kWindowSize = uint64_t{1} << 29, kAll = uint64_t{1} << 17;
    NN_TEST_CHECK(s_Windows.Take(1, "Large", kAll * kWindowSize, 0x10000) == 0);   // (more than there is beside its first window)
    uint64_t windows = 0;
    while (windows <= kAll && s_Windows.Take(2, "Large", kWindowSize - 0x10000, 0x10000) != 0) ++windows;
    NN_TEST_CHECK(windows == kAll - 1 && s_Windows.Take(3, "Large", 0x10000, 0x10000) == 0);
    NN_TEST_CHECK(s_Windows.Take(4, "Large", 2 * kWindowSize, 0x10000) == 0);
}

// ---- threads, calls, fibers ----

void TestPlacement() {
    using enum KernelResult;
    constexpr struct {
        int made, idealCore;
        uint64_t mask;
        KernelResult result;
        int expectedIdeal;
        uint64_t expectedMask;
        int core;
    } kRows[] = {{-2, -1, 0x2, Success, -1, 0x2, 1},
                 {-2, 1, 0x6, Success, 1, 0x6, 1},
                 {-2, -1, 0x3f, Success, -1, 0x3f, 0},
                 {-2, -1, 0x38, Success, -1, 0x38, 3},
                 {2, -1, 0x3f, Success, -1, 0x3f, 2},
                 {2, -3, 0x6, Success, 2, 0x6, 2},
                 // (the default core: the mask is not looked at)
                 {4, -2, 0x30, Success, 0, 0x1, 0},
                 {4, -2, 0, Success, 0, 0x1, 0},
                 {4, -2, 0x80, Success, 0, 0x1, 0},
                 // (refused: what it was made with)
                 {2, -1, 0, InvalidCombination, 2, 0x4, 2},
                 {2, -9, 0, InvalidCombination, 2, 0x4, 2},
                 {2, 3, 0x2, InvalidCombination, 2, 0x4, 2},
                 {2, -3, 0x2, InvalidCombination, 2, 0x4, 2},
                 {2, 9, 0x2, InvalidCombination, 2, 0x4, 2},
                 {2, 1, 0x80, InvalidCoreId, 2, 0x4, 2},
                 {2, -4, 0x1, InvalidCoreId, 2, 0x4, 2},
                 {2, 64, 0x1, InvalidCoreId, 2, 0x4, 2}};
    for (const auto& row : kRows) {
        CorePlacement placement(row.made);
        NN_TEST_CHECK(placement.GetMask() == uint64_t{1} << placement.GetIdealCore() && placement.GetIdealCore() == (row.made < 0 ? 0 : row.made));
        NN_TEST_CHECK(placement.Set(row.idealCore, row.mask) == row.result);
        NN_TEST_CHECK(placement.GetIdealCore() == row.expectedIdeal && placement.GetMask() == row.expectedMask && placement.GetCore() == row.core);
    }
    CorePlacement none(2);   // (no ideal core to keep)
    NN_TEST_CHECK(none.Set(-1, 0x3f) == Success && none.Set(-3, 0x6) == InvalidCombination && none.GetIdealCore() == -1 && none.GetMask() == 0x3f);
}

/// A thread of the guest that runs a function of the test's
class GuestThread {
public:
    template <typename F>
    explicit GuestThread(F* pRun, int priority = 44, const char* pName = nullptr) {
        Memory& memory = GetMemory();
        m_pType = reinterpret_cast<nn::os::ThreadType*>(memory.AllocateSystem(0x400, 0x10));
        const Code entry = CodeOf<[](uint64_t x0, uint64_t sp) -> uint64_t {
            hos_call_site.sp = sp;
            (*reinterpret_cast<F*>(x0))();
            return 0;
        }>();
        m_pThread = Thread::Create({m_pType, reinterpret_cast<uint64_t>(entry), ToWord(pRun), memory.AllocateSystem(kStackSize, 0x1000), kStackSize, priority, 1});
        if (pName) m_pThread->SetName(pName);
        m_pThread->Run();
    }
    ~GuestThread() {
        m_pThread->Join();
        Thread::Destroy(m_pThread);
    }
    Thread* operator->() const { return m_pThread; }
    nn::os::ThreadType* GetType() const { return m_pType; }

private:
    nn::os::ThreadType* m_pType;
    Thread* m_pThread;
};

void TestThreads() {
    Thread* pMain = Thread::Current();
    NN_TEST_CHECK(std::strcmp(pMain->GetName(), "MainThread") == 0 && hos_call_site.top == pMain->GetStackBase() + pMain->GetStackSize());
    NN_TEST_CHECK(Thread::Find(pMain->GetHandle()) == pMain && Thread::Find(ThreadHandle::Current) == pMain && Thread::Find(pMain->GetType()) == pMain);
    uint32_t handles[2];   // (where SDK 22 and SDK 21 look)
    std::memcpy(&handles[0], pMain->GetLocalRegion() + 0x110, 4);
    std::memcpy(&handles[1], reinterpret_cast<uint8_t*>(pMain->GetType()) + 0x1B0, 4);
    NN_TEST_CHECK(handles[0] == static_cast<uint32_t>(pMain->GetHandle()) && handles[1] == handles[0]);

    struct {
        Thread* pSelf;
        uint64_t sp, threadPointer;
        uint32_t mxcsr;
        int core, placedCore;
    } seen{};
    auto run = [&seen] {
        const Context& own = *Thread::CurrentContext();
        seen = {Thread::Current(), hos_call_site.sp, own.tpidr_el0, _mm_getcsr(), GetCurrentCore(), 0};
        Thread::Current()->SetPlacement(-1, 0x20);
        seen.placedCore = GetCurrentCore();
    };
    _mm_setcsr(ToMxcsr(kFlushToZero));   // (which a new thread of the PC's takes over: the guest's starts with FPCR 0)
    {
        GuestThread thread(&run, 30);
        thread->Join();
        NN_TEST_CHECK(seen.pSelf == &*thread.operator->() && seen.sp == thread->GetStackBase() + kStackSize && thread->GetPriority() == 30);
        NN_TEST_CHECK(seen.threadPointer == ToWord(thread->GetLocalRegion()) && seen.mxcsr == 0x1F80 && seen.core == 1 && seen.placedCore == 5);
        NN_TEST_CHECK(Thread::Find(thread.GetType()) == seen.pSelf && thread->GetId() != pMain->GetId() && thread->GetHandle() != pMain->GetHandle());
        NN_TEST_CHECK(thread->SetPriority(10) == 30);
    }
    _mm_setcsr(0x1F80);
    NN_TEST_CHECK(Thread::Current() == pMain);
}

void TestCalls() {
    const HosCallSite before = hos_call_site;
    // (a call as the boundary's generated code makes one)
    const auto echo = [](uint64_t stacked) {
        const double value = 1.5;
        hos_v v{};
        std::memcpy(&v, &value, sizeof(value));
        const CallScope call("echo", reinterpret_cast<uint64_t>(&Echo), 16);
        std::memcpy(reinterpret_cast<void*>(call.GetSp()), &stacked, sizeof(stacked));
        return Entry<WordPair>(reinterpret_cast<uint64_t>(&Echo))(0, 5, 0, 0, 0, 0, 0, 0, 0, call.GetSp(), 0, v, {}, {}, {}, {}, {}, {}, {});
    };
    const WordPair results = echo(0x55);
    NN_TEST_CHECK(results.x0 == 10 && results.x1 == ~uint64_t{10} && g_EchoValue == 1.5 && g_EchoStack == 0x55 && g_EchoSp % 16 == 0);
    NN_TEST_CHECK(std::memcmp(&before, &hos_call_site, sizeof(before)) == 0);

    // A call runs on the thread's own stack: from its top before the guest's code has called the host, then below the SP that
    // it called at, and one from inside a call below that one's; what the guest has there stays
    const uint64_t top = before.top;
    NN_TEST_CHECK(before.sp == 0 && top == Thread::Current()->GetStackTop() && g_EchoSp == top - 16);
    alignas(16) uint64_t frame[2] = {0x1111, 0x2222};
    const uint64_t sp = top - 0x400;
    std::memcpy(reinterpret_cast<void*>(sp), frame, sizeof frame);
    hos_call_note(sp, 0x80000010);
    static uint64_t s_InnerSp, s_InnerTop;
    static const HosCallSite* s_pOuter;
    Run("outer", reinterpret_cast<uint64_t>(CodeOf<[](uint64_t, uint64_t innerSp) -> uint64_t {
        s_InnerTop = innerSp;
        hos_call_note(innerSp - 0x100, 0x80000020);
        Run("inner", reinterpret_cast<uint64_t>(CodeOf<[](uint64_t, uint64_t s) -> uint64_t {
            s_InnerSp = s;
            s_pOuter = hos_call_site.outer;
            NN_TEST_CHECK(s_pOuter->lr == 0x80000020 && s_pOuter->outer->lr == 0x80000010);
            return 0;
        }>()), 0);
        NN_TEST_CHECK(hos_call_site.sp == innerSp - 0x100 && hos_call_site.lr == 0x80000020);
        return 0;
    }>()), 0);
    NN_TEST_CHECK(s_InnerTop == sp && s_InnerSp == sp - 0x100 && hos_call_site.sp == sp && hos_call_site.lr == 0x80000010);
    echo(0x66);
    NN_TEST_CHECK(g_EchoSp == sp - 16 && g_EchoStack == 0x66 && std::memcmp(reinterpret_cast<void*>(sp), frame, sizeof frame) == 0);
    hos_call_site = before;

    // A jump past a call of the guest's: what logs read of the thread is the owner's again
    const HosCallSite site = hos_call_site;
    CallOwner<kOuter>([] {
        Run("jump", reinterpret_cast<uint64_t>(CodeOf<[](uint64_t, uint64_t) -> uint64_t { Jump(kOuter, 3); }>()), 0);
    });
    NN_TEST_CHECK(std::memcmp(&site, &hos_call_site, sizeof site) == 0);

    // The guest's calls a thread is in: x30 at its last call of the host, then the return addresses in the frames above SP
    // (x30 beside x29, 16 bytes aligned, after a BL or a BLR of the image's), and those below the host's call that this one
    // is in
    const uint32_t code[] = {0x94000010, 0xD503201F, 0xD63F0100, 0xD503201F};   // (bl; nop; blr x8; nop)
    std::memcpy(hos_image_mem + 0x2000, code, sizeof code);
    alignas(16) const uint64_t outerStack[] = {0, 0x80002004};
    const uint64_t frames = GetMemory().AllocateSystem(0x100, 0x10), outer = GetMemory().AllocateSystem(0x100, 0x10);
    const uint64_t records[] = {0, 0x80002004, 0x8000200C, 0x80002008, 0, 0x80002010, 0, 0x8000200C};
    std::memcpy(reinterpret_cast<void*>(frames), records, sizeof(records));
    std::memcpy(reinterpret_cast<void*>(outer), outerStack, sizeof(outerStack));
    const HosCallSite below{outer, 0x80000777, outer + 0x10, nullptr};
    hos_call_site = {frames, 0x80000999, frames + sizeof(records), &below};
    uint64_t chain[8];
    const int count = Thread::CopyCallFrames(chain, 8), two = Thread::CopyCallFrames(chain + 6, 2);
    hos_call_site = before;
    NN_TEST_CHECK(count == 5 && chain[0] == 0x80000999 && chain[1] == 0x80002004 && chain[2] == 0x8000200C && chain[3] == 0x80000777 && chain[4] == 0x80002004);
    NN_TEST_CHECK(two == 2 && chain[7] == 0x80002004);
}

nn::os::FiberType* g_pFibers[2];
std::vector<int> g_Steps;
uint32_t g_FiberMxcsr[2];

void TestFibers() {
    Memory& memory = GetMemory();
    for (auto& pFiber : g_pFibers) pFiber = reinterpret_cast<nn::os::FiberType*>(memory.AllocateSystem(0x100, 0x10));
    const auto start = [&](int i, Code code) {
        Fiber::Initialize({g_pFibers[i], reinterpret_cast<uint64_t>(code), static_cast<uint64_t>(i), memory.AllocateSystem(kStackSize, 0x1000), kStackSize});
    };
    // The thread flushes to zero; the first fiber takes that over, rounds toward zero from then on, goes back to the thread, and
    // once resumed returns the second, which returns to the thread
    start(0, CodeOf<[](uint64_t x0, uint64_t) -> uint64_t {
        Context* pContext = Thread::CurrentContext();
        g_Steps.push_back(static_cast<int>(x0) + 1);
        g_FiberMxcsr[0] = _mm_getcsr() & ~kMxcsrFlags;
        a64_fpcr_write(pContext, RoundingMode(3));
        NN_TEST_CHECK(Fiber::Current() == Fiber::Find(g_pFibers[0]) && pContext->thread == Thread::Current());
        Fiber::Switch(nullptr);
        g_FiberMxcsr[1] = _mm_getcsr() & ~kMxcsrFlags;
        g_Steps.push_back(3);
        return ToWord(g_pFibers[1]);
    }>());
    start(1, CodeOf<[](uint64_t, uint64_t) -> uint64_t {
        g_Steps.push_back(4);
        return 0;
    }>());
    Context& context = *Thread::CurrentContext();
    a64_fpcr_write(&context, kFlushToZero);
    Fiber* pFirst = Fiber::Find(g_pFibers[0]);
    Fiber::Switch(pFirst);
    NN_TEST_CHECK(g_Steps == std::vector{1} && g_FiberMxcsr[0] == 0x9FC0 && (_mm_getcsr() & ~kMxcsrFlags) == 0x9FC0 && !Fiber::Current());
    a64_fpcr_write(&context, RoundingMode(1));
    // (resumed on another thread: the identity is that one's, and the thread's own goes on there)
    auto run = [pFirst] { Fiber::Switch(pFirst); };
    { GuestThread thread(&run); }
    NN_TEST_CHECK((g_Steps == std::vector{1, 3, 4}) && g_FiberMxcsr[1] == 0x7F80 && (_mm_getcsr() & ~kMxcsrFlags) == 0x5F80);
    pFirst->Finalize();
    a64_fpcr_write(&context, 0);
}

/// A thread that names itself at once, while its starter has not got the PC's thread yet: it is named too
void TestThreadsThatNameThemselves() {
    int named = 0;
    auto run = [&named] {
        Thread::Current()->SetName("Renamed");
        char name[16];
        host::Thread::Current().CopyName(name, sizeof(name));
        named += std::strcmp(name, "Renamed") == 0;
    };
    detail::g_pOnHostThreadMade = [] { host::SleepNs(20000000); };
    for (int i = 0; i < 3; ++i) {
        GuestThread thread(&run, 30);
        thread->Join();
    }
    detail::g_pOnHostThreadMade = nullptr;
    NN_TEST_CHECK(named == 3);
}

/// More at once than the host can list end the program, with a report
void TestTooManyThreads() {
    const ChildEnd end = RunInChild([] {
        Memory& memory = GetMemory();
        const Code entry = CodeOf<[](uint64_t, uint64_t) -> uint64_t { return 0; }>();
        const uint64_t stack = memory.AllocateSystem(kStackSize, 0x1000);
        for (int i = 0; i < 1100; ++i) {
            Thread::Create({reinterpret_cast<nn::os::ThreadType*>(memory.AllocateSystem(0x400, 0x10)), reinterpret_cast<uint64_t>(entry), 0, stack, kStackSize, 44, 1});
        }
    });
    NN_TEST_CHECK(!end.HasExited(0) && end.HasSaid("more than 1024 at once") && !(WIFSIGNALED(end.status) && WTERMSIG(end.status) == SIGALRM));
}

/// A thread's end is told on the thread, after its function
void TestThreadEnd() {
    static std::atomic<int> s_Step;
    s_Step = 0;
    Memory& memory = GetMemory();
    auto* pType = reinterpret_cast<nn::os::ThreadType*>(memory.AllocateSystem(0x400, 0x10));
    const Code entry = CodeOf<[](uint64_t, uint64_t) -> uint64_t {
        NN_TEST_CHECK(s_Step == 0 && !Thread::Current()->HasEnded() && (s_Step = 1) == 1);
        return 0;
    }>();
    const auto onEnd = [](Thread& thread) {
        NN_TEST_CHECK(s_Step == 1 && &thread == Thread::Current());
        thread.SetEnded();
        s_Step = 2;
    };
    Thread* pThread = Thread::Create({pType, reinterpret_cast<uint64_t>(entry), 0, memory.AllocateSystem(kStackSize, 0x1000), kStackSize, 44, 1, onEnd});
    pThread->Run();
    pThread->Join();
    NN_TEST_CHECK(s_Step == 2 && pThread->HasEnded());
    Thread::Destroy(pThread);
}

/// A thread of the game's through nn::os: at its end its TLS destructors run on it, then a WaitAny on it comes back
void TestGameThreadEnd() {
    using namespace nn::os;
    static TlsSlot s_Slot;
    static Thread* s_pDestroyedOn;
    static uint64_t s_Destroyed;
    static std::atomic<bool> s_MayEnd;
    s_MayEnd = false;
    const Code destructor = CodeOf<[](uint64_t x0, uint64_t) -> uint64_t {
        s_Destroyed = x0, s_pDestroyedOn = Thread::Current();
        return 0;
    }>();
    NN_TEST_CHECK(AllocateTlsSlot(&s_Slot, reinterpret_cast<void (*)(u64)>(reinterpret_cast<uint64_t>(destructor))) == 0);
    Memory& memory = GetMemory();
    auto* pType = reinterpret_cast<ThreadType*>(memory.AllocateSystem(0x400, 0x10));
    const Code entry = CodeOf<[](uint64_t x0, uint64_t) -> uint64_t {
        SetTlsValue(s_Slot, x0);
        while (!s_MayEnd) host::Yield();
        return 0;
    }>();
    NN_TEST_CHECK(CreateThread(pType, reinterpret_cast<void (*)(void*)>(reinterpret_cast<uint64_t>(entry)), reinterpret_cast<void*>(0x77),
                               reinterpret_cast<void*>(memory.AllocateSystem(kStackSize, 0x1000)), kStackSize, 44) == 0);
    MultiWaitType multiWait;
    MultiWaitHolderType holder;
    InitializeMultiWait(&multiWait);
    InitializeMultiWaitHolder(&holder, pType);
    LinkMultiWaitHolder(&multiWait, &holder);
    StartThread(pType);
    NN_TEST_CHECK(TryWaitAny(&multiWait) == nullptr);
    s_MayEnd = true;
    NN_TEST_CHECK(WaitAny(&multiWait) == &holder && s_Destroyed == 0x77 && s_pDestroyedOn == Thread::Find(pType));
    NN_TEST_CHECK(TryWaitAny(&multiWait) == &holder);   // (from then on)
    UnlinkMultiWaitHolder(&holder);
    FinalizeMultiWait(&multiWait);
    DestroyThread(pType);
    FreeTlsSlot(s_Slot);
}

/// What the SDK tells of a thread, and of the thread that holds a lock
void TestThreadQueries() {
    using namespace nn::os;
    static MutexType s_Mutex;
    static ReaderWriterLockType s_Lock;
    static EventType s_IsHeld, s_IsAsked;
    static int s_CoreSeen;
    InitializeMutex(&s_Mutex, false, 0);
    InitializeReaderWriterLock(&s_Lock);
    InitializeEvent(&s_IsHeld, false, EventClearMode_ManualClear);
    InitializeEvent(&s_IsAsked, false, EventClearMode_ManualClear);
    const Code entry = CodeOf<[](uint64_t, uint64_t) -> uint64_t {
        LockMutex(&s_Mutex), AcquireWriteLock(&s_Lock);
        SignalEvent(&s_IsHeld), WaitEvent(&s_IsAsked);
        s_CoreSeen = GetCurrentCoreNumber();
        ReleaseWriteLock(&s_Lock), UnlockMutex(&s_Mutex);
        return 0;
    }>();
    auto* pType = reinterpret_cast<ThreadType*>(GetMemory().AllocateSystem(0x400, 0x10));
    void* pStack = reinterpret_cast<void*>(GetMemory().AllocateSystem(kStackSize, 0x1000));
    CreateThread(pType, reinterpret_cast<void (*)(void*)>(reinterpret_cast<uint64_t>(entry)), nullptr, pStack, kStackSize, 30, 2);
    char firstName[64];
    std::snprintf(firstName, sizeof(firstName), "%s", GetThreadNamePointer(pType));
    SetThreadNamePointer(pType, "holder");
    NN_TEST_CHECK(std::strcmp(GetThreadNamePointer(pType), "holder") == 0 && GetThreadCurrentPriority(pType) == 30);
    SetThreadNamePointer(pType, nullptr);
    NN_TEST_CHECK(std::strcmp(GetThreadNamePointer(pType), firstName) == 0);
    u64 address = 0, size = 0, mask = 0;
    int core = -1;
    GetThreadStackInfo(&address, &size, pType);
    GetThreadCoreMask(&core, &mask, pType);   // (made with core 2)
    NN_TEST_CHECK(core == 2 && mask == 0x4);
    engine::SvcOut<int32_t> kernelCore;
    engine::SvcOut<uint64_t> kernelMask;
    NN_TEST_CHECK(svc::GetThreadCoreMask(kernelCore, kernelMask, Thread::Find(pType)->GetHandle()) == svc::Result::Success && kernelCore.value == 2 &&
                  kernelMask.value == 0x4);
    SetThreadCoreMask(pType, 3, 0xC);
    GetThreadCoreMask(&core, &mask, pType);
    GetThreadCoreMask(nullptr, nullptr, pType);
    NN_TEST_CHECK(address == reinterpret_cast<u64>(pStack) && size == kStackSize && core == 3 && mask == 0xC);

    StartThread(pType);
    WaitEvent(&s_IsHeld);
    ThreadType *pMutexOwner = nullptr, *pLockOwner = nullptr;
    NN_TEST_CHECK(!TryWaitThread(pType) && GetMutexOwnerThread(&pMutexOwner, &s_Mutex) == 0 && GetReaderWriterLockOwnerThread(&pLockOwner, &s_Lock) == 0);
    NN_TEST_CHECK(pMutexOwner == pType && pLockOwner == pType);
    // (the running thread sees where another one places it)
    SetThreadCoreMask(pType, -1, 0x20);
    SignalEvent(&s_IsAsked);
    WaitThread(pType);
    NN_TEST_CHECK(s_CoreSeen == 5);
    NN_TEST_CHECK(TryWaitThread(pType) && GetMutexOwnerThread(&pMutexOwner, &s_Mutex) != 0);
    DestroyThread(pType);
}

#if defined(__GLIBC__)
/// The guest's part of a crash report: the crashed thread may hold the allocator's lock
void TestCrashReportAllocatesNothing() {
    using namespace nn::os;
    static int s_Count;
    s_Count = -1;
    const Code entry = CodeOf<[](uint64_t, uint64_t sp) -> uint64_t {
        hos_call_site.sp = sp - 0x400, hos_call_site.lr = 0x80002004;   // (a stack to look through)
        const int before = t_AllocationCount;
        ExplainCrashAddress(0x81000000);
        LogCrashedThread();
        s_Count = t_AllocationCount - before;
        return 0;
    }>();
    auto* pType = reinterpret_cast<ThreadType*>(GetMemory().AllocateSystem(0x400, 0x10));
    void* pStack = reinterpret_cast<void*>(GetMemory().AllocateSystem(kStackSize, 0x1000));
    CreateThread(pType, reinterpret_cast<void (*)(void*)>(reinterpret_cast<uint64_t>(entry)), nullptr, pStack, kStackSize, 44);
    StartThread(pType);
    DestroyThread(pType);
    NN_TEST_CHECK(s_Count == 0);
}
#endif

/// A thousand threads that call the guest and have a TLS destructor, one after another: none leaves memory behind
void TestThreadsLeaveNothing() {
    using namespace nn::os;
    static TlsSlot s_Slot;
    static int s_Destroyed;
    static bool s_IsOnStack;
    s_Destroyed = 0, s_IsOnStack = true;
    const Code destructor = CodeOf<[](uint64_t, uint64_t sp) -> uint64_t {
        const Thread& self = *Thread::Current();
        s_IsOnStack &= sp == self.GetStackBase() + self.GetStackSize();
        ++s_Destroyed;
        return 0;
    }>();
    NN_TEST_CHECK(AllocateTlsSlot(&s_Slot, reinterpret_cast<void (*)(u64)>(reinterpret_cast<uint64_t>(destructor))) == 0);
    const Code entry = CodeOf<[](uint64_t, uint64_t) -> uint64_t {
        Run("echo", reinterpret_cast<uint64_t>(&Echo), 0);
        SetTlsValue(s_Slot, 1);
        return 0;
    }>();
    Memory& memory = GetMemory();
    auto* pType = reinterpret_cast<ThreadType*>(memory.AllocateSystem(0x400, 0x10));
    void* pStack = reinterpret_cast<void*>(memory.AllocateSystem(kStackSize, 0x1000));
    const uint64_t before = memory.GetFigures().handedOut;
    for (int i = 0; i < 1000; ++i) {
        CreateThread(pType, reinterpret_cast<void (*)(void*)>(reinterpret_cast<uint64_t>(entry)), nullptr, pStack, kStackSize, 44);
        StartThread(pType);
        DestroyThread(pType);
    }
    NN_TEST_CHECK(s_Destroyed == 1000 && s_IsOnStack && memory.GetFigures().handedOut == before);
    FreeTlsSlot(s_Slot);
}

/// Two threads of one name, the second made when the first is gone and its memory free again: each has windows of its own
void TestRegionsOfRemadeThreads() {
    static uint64_t s_Regions[2][2];
    static int s_Run = 0;
    auto run = [] {
        for (uint64_t& region : s_Regions[s_Run]) region = GetMemory().AllocateRegion(0x10000, 0x10000);
    };
    for (s_Run = 0; s_Run < 2; ++s_Run) GuestThread(&run, 44, "Remade");
    constexpr uint64_t kWindowSize = uint64_t{1} << 29;
    NN_TEST_CHECK(s_Regions[0][1] == s_Regions[0][0] + 0x10000 && s_Regions[1][1] == s_Regions[1][0] + 0x10000);
    NN_TEST_CHECK(s_Regions[0][0] / kWindowSize != s_Regions[1][0] / kWindowSize);
    for (const auto& regions : s_Regions) {
        for (const uint64_t region : regions) GetMemory().FreeRegion(region);
    }
}

/// A thread that asks for more sizes than there are rows gets memory all the same, and its end gives the rows back
void TestRegionsPastTheRows() {
    static bool s_IsWritable, s_IsLastFixed, s_IsFirstFixed;
    const auto isFixed = [](uint64_t region) { return region >= FixedAddresses::kRegions && region < FixedAddresses::kRegions + (uint64_t{1} << 46); };
    auto many = [isFixed] {
        s_IsWritable = true;
        for (uint64_t i = 1; i <= 4200; ++i) {
            const uint64_t region = GetMemory().AllocateRegion(i * 0x1000, 0x10000);
            uint8_t& last = *reinterpret_cast<uint8_t*>(region + i * 0x1000 - 1);
            s_IsWritable = s_IsWritable && region % 0x10000 == 0 && last == 0 && (last = 1) == 1;
            s_IsLastFixed = isFixed(region);
            GetMemory().FreeRegion(region);
        }
    };
    auto one = [isFixed] {
        const uint64_t region = GetMemory().AllocateRegion(0x1000, 0x10000);
        s_IsFirstFixed = isFixed(region);
        GetMemory().FreeRegion(region);
    };
    { GuestThread(&many, 44, "ManySizes"); }
    const ThreadCounts before = Thread::GetCounts();
    const uint64_t systemUsed = GetMemory().GetFigures().usedSystem;
    {
        GuestThread thread(&one, 44, "AfterIt");
        const ThreadCounts counts = Thread::GetCounts();
        NN_TEST_CHECK(counts.made == before.made + 1 && counts.alive == before.alive + 1);
    }
    NN_TEST_CHECK(Thread::GetCounts().made == before.made + 1 && Thread::GetCounts().alive == before.alive);
    NN_TEST_CHECK(GetMemory().GetFigures().usedSystem >= systemUsed + kStackSize);
    NN_TEST_CHECK(s_IsWritable && !s_IsLastFixed && s_IsFirstFixed);
}

// ---- the kernel's waits ----

/// The SDK's lock in user mode, over the kernel's two calls
struct UserMutex {
    alignas(4) uint32_t word = 0;

    void Lock() {
        const uint32_t self = static_cast<uint32_t>(Thread::Current()->GetHandle());
        std::atomic_ref<uint32_t> atomic(word);
        for (;;) {
            uint32_t seen = 0;
            if (atomic.compare_exchange_strong(seen, self)) return;
            if ((seen & 0x40000000) == 0 && !atomic.compare_exchange_strong(seen, seen | 0x40000000)) continue;
            NN_TEST_CHECK(ArbitrateLock(static_cast<ThreadHandle>(seen & ~0x40000000u), &word, Thread::Current()->GetHandle()) == KernelResult::Success);
            if ((atomic.load() & ~0x40000000u) == self) return;
        }
    }
    void Unlock() {
        uint32_t self = static_cast<uint32_t>(Thread::Current()->GetHandle());
        if (!std::atomic_ref<uint32_t>(word).compare_exchange_strong(self, 0)) ArbitrateUnlock(&word);
    }
};
struct UserCondition {
    alignas(4) uint32_t key = 0;

    KernelResult Wait(UserMutex& mutex, int64_t timeoutNs) {
        const KernelResult result = WaitProcessWideKey(&mutex.word, &key, Thread::Current()->GetHandle(), timeoutNs);
        if (result == KernelResult::TimedOut) mutex.Lock();
        return result;
    }
    void Signal(int32_t count) {
        if (std::atomic_ref<uint32_t>(key).load() != 0) SignalProcessWideKey(&key, count);
    }
};
template <typename F>
void WaitUntil(F&& isTrue) {
    for (int i = 0; !isTrue() && i < 5000; ++i) host::SleepNs(1000000);
    NN_TEST_CHECK(isTrue());
}

void TestArbitration() {
    static UserMutex s_Mutex;
    static UserCondition s_Condition;
    static int s_Count, s_Turns, s_Woken;
    // Four threads at a plain counter
    auto count = [] {
        for (int i = 0; i < 20000; ++i) {
            s_Mutex.Lock();
            ++s_Count;
            s_Mutex.Unlock();
        }
    };
    {
        GuestThread a(&count), b(&count), c(&count), d(&count);
    }
    NN_TEST_CHECK(s_Count == 80000 && s_Mutex.word == 0);

    // Two that hand a turn back and forth
    auto even = [] {
        s_Mutex.Lock();
        for (int i = 0; i < 2000; ++i) {
            while (s_Turns % 2 != 0) s_Condition.Wait(s_Mutex, host::kForever);
            ++s_Turns;
            s_Condition.Signal(1);
        }
        s_Mutex.Unlock();
    };
    auto odd = [] {
        s_Mutex.Lock();
        for (int i = 0; i < 2000; ++i) {
            while (s_Turns % 2 == 0) s_Condition.Wait(s_Mutex, host::kForever);
            ++s_Turns;
            s_Condition.Signal(-1);
        }
        s_Mutex.Unlock();
    };
    {
        GuestThread a(&even), b(&odd);
    }
    NN_TEST_CHECK(s_Turns == 4000 && s_Mutex.word == 0 && s_Condition.key == 0);

    // A wait whose time is up has the mutex again; the best priority is woken first
    s_Mutex.Lock();
    NN_TEST_CHECK(s_Condition.Wait(s_Mutex, 1000000) == KernelResult::TimedOut);
    NN_TEST_CHECK((s_Mutex.word & ~0x40000000u) == static_cast<uint32_t>(Thread::Current()->GetHandle()));
    s_Mutex.Unlock();
    static std::vector<int> s_Order;
    static std::atomic<int> s_Waiting;
    auto wait = [] {
        s_Mutex.Lock();
        ++s_Waiting;
        s_Condition.Wait(s_Mutex, host::kForever);
        s_Order.push_back(Thread::Current()->GetPriority());
        ++s_Woken;
        s_Mutex.Unlock();
    };
    {
        GuestThread low(&wait, 50), high(&wait, 20), middle(&wait, 30);
        WaitUntil([] { return s_Waiting == 3; });
        for (int i = 1; i <= 3; ++i) {
            s_Mutex.Lock();
            s_Condition.Signal(1);
            s_Mutex.Unlock();
            WaitUntil([i] {
                s_Mutex.Lock();
                const bool isWoken = s_Woken == i;
                s_Mutex.Unlock();
                return isWoken;
            });
        }
    }
    NN_TEST_CHECK((s_Order == std::vector{20, 30, 50}));
}

void TestAddressArbiter() {
    using enum KernelResult;
    alignas(8) static uint64_t s_Value = 5;
    uint32_t* pWord = reinterpret_cast<uint32_t*>(&s_Value);
    NN_TEST_CHECK(WaitForAddress(pWord, ArbitrationType::WaitIfLessThan, 5, 0) == InvalidState && WaitForAddress(pWord, ArbitrationType::WaitIfLessThan, 6, 0) == TimedOut);
    NN_TEST_CHECK(WaitForAddress(pWord, ArbitrationType::DecrementAndWaitIfLessThan, 6, 0) == TimedOut && *pWord == 4);
    NN_TEST_CHECK(WaitForAddress(pWord, ArbitrationType::WaitIfEqual, 4, 1000000) == TimedOut && WaitForAddress(pWord, ArbitrationType::WaitIfEqual, 5, -1) == InvalidState);
    NN_TEST_CHECK(WaitForAddress(&s_Value, ArbitrationType::WaitIfEqual64, 4, 0) == TimedOut && WaitForAddress(pWord, ArbitrationType{4}, 4, 0) == InvalidEnum);
    NN_TEST_CHECK(SignalToAddress(pWord, SignalType::SignalAndIncrementIfEqual, 5, 1) == InvalidState && SignalToAddress(pWord, SignalType{3}, 5, 1) == InvalidEnum);
    NN_TEST_CHECK(SignalToAddress(pWord, SignalType::SignalAndIncrementIfEqual, 4, 1) == Success && *pWord == 5);
    // (without a waiter one more)
    NN_TEST_CHECK(SignalToAddress(pWord, SignalType::SignalAndModifyByWaitingCountIfEqual, 5, 1) == Success && *pWord == 6);
    static std::atomic<int> s_Woken, s_Started;
    auto wait = [pWord] {
        ++s_Started;
        NN_TEST_CHECK(WaitForAddress(pWord, ArbitrationType::WaitIfEqual, 6, host::kForever) == Success);
        ++s_Woken;
    };
    {
        GuestThread a(&wait), b(&wait), c(&wait);
        WaitUntil([] { return s_Started == 3; });
        host::SleepNs(20000000);
        NN_TEST_CHECK(SignalToAddress(pWord, SignalType::Signal, 0, 1) == Success);
        WaitUntil([] { return s_Woken == 1; });
        NN_TEST_CHECK(SignalToAddress(pWord, SignalType::SignalAndModifyByWaitingCountIfEqual, 6, 0) == Success && *pWord == 4);
    }
    NN_TEST_CHECK(s_Woken == 3);
}

void TestSupervisorCalls() {
    engine::SvcOut<uint64_t> value;
    NN_TEST_CHECK(svc::GetInfo(value, svc::InfoType::CoreMask, 0, 0, {}) == KernelResult::Success && value.value == 0x3f);
    NN_TEST_CHECK(svc::GetInfo(value, svc::InfoType{99}, 0, 0, {}) == KernelResult::InvalidEnum);
    svc::MemoryInfo info;
    engine::SvcOut<uint32_t> pageInfo;
    svc::QueryMemory(&info, pageInfo, Thread::Current()->GetStackBase() + 5);
    NN_TEST_CHECK(info.base == Thread::Current()->GetStackBase() && info.state == 0xB && info.permission == 3);
    svc::QueryMemory(&info, pageInfo, 0x12345);
    NN_TEST_CHECK(info.base == 0x12000 && info.size == 0x1000 && info.state == 0);
    svc::QueryMemory(&info, pageInfo, ToWord(hos_image_mem));
    NN_TEST_CHECK(info.size == 0x4000 && info.state == 3 && info.permission == 5);
    engine::SvcOut<int32_t> priority;
    NN_TEST_CHECK(svc::GetThreadPriority(priority, ThreadHandle::Current) == KernelResult::Success && priority.value == 44);
    NN_TEST_CHECK(svc::GetThreadPriority(priority, ThreadHandle{1}) == KernelResult::InvalidHandle);
    engine::SvcOut<uint32_t> session;
    svc::ConnectToNamedPort(session, "sm:", {});
    std::memset(Thread::Current()->GetLocalRegion(), 0xff, 0x100);
    NN_TEST_CHECK(svc::SendSyncRequest(session.value, {}) == KernelResult::Success);
    uint32_t words[5];
    std::memcpy(words, Thread::Current()->GetLocalRegion(), sizeof(words));
    NN_TEST_CHECK(words[0] == 0 && words[1] == 16 && words[4] == 0x4F434653);
}

/// More threads one after another than the system region has blocks for: the addresses are fresh ones while there are any,
/// then those of ended threads, which are clean
void TestMoreThreadsThanTheRegionHolds() {
    Memory& memory = GetMemory();
    auto* pType = reinterpret_cast<nn::os::ThreadType*>(memory.AllocateSystem(0x400, 0x10));
    const uint64_t stack = memory.AllocateSystem(kStackSize, 0x1000);
    constexpr uint64_t kFresh = 100, kThreads = 1000, kBlocks = 0x2000, kKept = 1 << 20;
    memory.AllocateSystem((memory.GetSystemLeft() & ~uint64_t{0xfff}) - kKept - kFresh * kBlocks, 0x1000);
    static int s_Clean, s_Ran;
    const Code entry = CodeOf<[](uint64_t, uint64_t) -> uint64_t {
        ++s_Ran;
        uint8_t* pRegion = Thread::Current()->GetLocalRegion();
        uint8_t* pTls = pRegion - 0x1000;   // (allocated just before it)
        s_Clean += pRegion[0] == 0 && pRegion[0x100] == 0 && pTls[0] == 0 && pTls[0xfff] == 0;
        pRegion[0] = pRegion[0x100] = pTls[0] = pTls[0xfff] = 1;
        return 0;
    }>();
    uint64_t last = 0, fresh = 0;
    for (uint64_t i = 0; i < kThreads; ++i) {
        Thread* pThread = Thread::Create({pType, reinterpret_cast<uint64_t>(entry), 0, stack, kStackSize, 44, 1});
        const uint64_t region = ToWord(pThread->GetLocalRegion());
        fresh += region > last;
        last = std::max(last, region);
        pThread->Run();
        pThread->Join();
        Thread::Destroy(pThread);
    }
    NN_TEST_CHECK(s_Ran == kThreads && s_Clean == kThreads && fresh >= kFresh && fresh <= kFresh + 2 && memory.GetSystemLeft() >= kKept - kBlocks);
}

}  // namespace

int main() {
    ounce_test::RegisterSettings();
    TestMxcsr();
    TestJumps();
    TestPlacement();
    TestFixedAddresses();
    TestFixedAddressesOfManyThreads();
    TestFixedAddressesFull();
    GetMemory().Initialize(hos_image_end);
    TestImage();
    TestMemory();
    Thread::BecomeMain(kStackSize);
    TestThreads();
    TestThreadsThatNameThemselves();
    TestTooManyThreads();
    TestThreadEnd();
    TestGameThreadEnd();
    TestThreadsLeaveNothing();
    TestThreadQueries();
#if defined(__GLIBC__)
    TestCrashReportAllocatesNothing();
#endif
    TestRegionsOfRemadeThreads();
    TestRegionsPastTheRows();
    TestCalls();
    TestFibers();
    TestArbitration();
    TestAddressArbiter();
    TestSupervisorCalls();
    TestMoreThreadsThanTheRegionHolds();   // (last: the region is used up)
    return nn::test::g_Failures != 0;
}
