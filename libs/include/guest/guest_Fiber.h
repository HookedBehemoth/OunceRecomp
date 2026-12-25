#pragma once

#include <cstdint>

#include "guest/guest_Context.h"
#include "host/host_Fiber.h"

namespace nn::os {
struct FiberType;
}

namespace guest {

/// A fiber of the guest (nn::async's FiberTaskCoordinator, on OoT's nn.npln threads): a fiber of the PC's with a context of
/// its own. The lifted frames on its stack keep using that context wherever it runs, so a fiber may resume on another
/// thread. Switching in, it takes the running thread's identity (its TLS registers and its Thread).
class Fiber {
public:
    struct Start {
        nn::os::FiberType* pType;
        uint64_t function;   ///< a code pointer: FiberType* (*)(void* argument). It returns the fiber to switch to next
        uint64_t argument;
        uint64_t stackBase, stackSize;
    };

    /// Null: no initialized fiber
    static Fiber* Find(const nn::os::FiberType* pType);
    /// The fiber the calling thread runs; null: the thread's own context
    static Fiber* Current();

    /// A fiber of that object, or that one again from the start
    static void Initialize(const Start& start);
    /// Not the running one: that stays
    void Finalize();
    /// The calling thread runs this fiber from now on; returns when something switches back. Null: the thread's own context
    static void Switch(Fiber* pTo);

    nn::os::FiberType* GetType() const { return m_Start.pType; }

private:
    explicit Fiber(nn::os::FiberType* pType);

    static void Main(void* pFiber);

    Start m_Start{};
    Context* m_pContext;
    host::Fiber* m_pHostFiber = nullptr;
    bool m_IsStarted = false;
    bool m_IsDone = false;
    Fiber* m_pNext = nullptr;   ///< of all of them; none is ever freed
};

}  // namespace guest
