#pragma once

#include <cstddef>

namespace host {

/// A context switched by hand, on a stack of its own
class Fiber {
public:
    /// Returning from it ends the thread
    using Entry = void (*)(void* pArgument);

    /// The calling thread's own context, to switch back to
    static Fiber* FromThread();
    /// Null when there is no memory for its stack
    static Fiber* Create(size_t stackSize, Entry entry, void* pArgument);
    /// The running fiber: ends the thread
    static void Destroy(Fiber* pFiber);

    /// From the running fiber of the calling thread to this one
    void Switch();

private:
    struct Context;   // (the system's, host_Fiber.<system>.cpp)

    Fiber() = default;
    ~Fiber() = default;

    static void Run(Fiber* pFiber);

    Context* m_pContext = nullptr;
    Entry m_Entry = nullptr;
    void* m_pArgument = nullptr;
};

}  // namespace host
