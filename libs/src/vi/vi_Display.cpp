#include "nn/vi/vi_Display.h"

#include <algorithm>
#include <atomic>
#include <iterator>

#include "engine/engine_Deviation.h"
#include "guest/guest_Memory.h"
#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "host/host_Thread.h"

extern "C" int hos_fps_max(void);   // (ounce_Presents.cpp: the frame rate cap)

namespace nn::vi {

namespace {

/// What an opaque object of the SDK's is to the game: an address
template <typename T>
T* MakeObject() {
    return reinterpret_cast<T*>(guest::GetMemory().AllocateSystem(0x100, 16));
}

constinit std::atomic<s32> s_LayerFrameRate{0};

/// Signals the display's events at the frame rate cap
class VsyncClock {
public:
    void Add(os::SystemEventType* pEvent) {
        const host::ScopedLock lock(m_Mutex);
        if (std::find(m_pEvents, m_pEvents + m_EventCount, pEvent) != m_pEvents + m_EventCount) return;
        if (m_EventCount == static_cast<int>(std::size(m_pEvents))) host::Fatal("nn::vi: more than %d vsync events", m_EventCount);
        m_pEvents[m_EventCount++] = pEvent;
        if (m_EventCount > 1) return;
        if (!host::ThreadRef::StartMethod<&VsyncClock::Run>(this, 0, "vi vsync")) host::Fatal("nn::vi: the vsync thread did not start");
    }

private:
    [[noreturn]] void Run() {
        s64 next = host::NowNs();
        for (;;) {
            const s64 period = 1000000000 / hos_fps_max();   // (it changes while the game runs)
            next = std::max(next, host::NowNs() - period) + period;   // (behind: no burst of vsyncs)
            if (const s64 wait = next - host::NowNs(); wait > 0) host::SleepNs(wait);
            const host::ScopedLock lock(m_Mutex);
            for (int i = 0; i < m_EventCount; ++i) os::SignalSystemEvent(m_pEvents[i]);
        }
    }

    host::Mutex m_Mutex;
    os::SystemEventType* m_pEvents[8]{};
    int m_EventCount = 0;
};
constinit VsyncClock s_VsyncClock;

}  // namespace

u32 OpenDefaultDisplay(Display** ppDisplay) {
    static Display* const s_pDisplay = MakeObject<Display>();
    *ppDisplay = s_pDisplay;
    return 0;
}
u32 CreateLayer(Layer** ppLayer, Display*) {
    static Layer* const s_pLayer = MakeObject<Layer>();
    *ppLayer = s_pLayer;
    return 0;
}
u32 GetNativeWindow(NativeWindowHandle* pWindow, Layer*) {
    static NativeWindowHandle const s_Window = MakeObject<void>();
    *pWindow = s_Window;
    host::Log("vi: GetNativeWindow -> %p", s_Window);
    return 0;
}
u32 GetDisplayVsyncEvent(os::SystemEventType* pEvent, Display*) {
    os::InitializeSystemEvent(pEvent, false, os::EventClearMode_AutoClear);
    s_VsyncClock.Add(pEvent);
    return 0;
}

u32 QueryDisplayHdrStatus(u8* pIsOn, u32* pFormat, u16* pMaxNits, const Display*) {
    *pIsOn = 0;
    if (pFormat) *pFormat = 0;
    if (pMaxNits) *pMaxNits = 0;
    return 0;
}
u32 QueryDisplayHdrPaperWhite(u16* pNits, const Display*) {
    *pNits = 203;
    return 0;
}

// DEVIATION(vi-refresh-rate): the host paces the presents: success, the outputs left as they were
u32 QueryDisplayCurrentRefreshRate(s32*, u8*, const Display*) {
    OUNCE_DEVIATION(vi-refresh-rate);
    return 0;
}

u32 QueryDisplayVrrSupported(u8* pSupported, const Display*) {
    *pSupported = hos_fps_max() > 60;
    return 0;
}
u32 SetLayerExtendedSwapInterval(Layer*, s32 interval, s32 framesPerSecond) {
    s_LayerFrameRate.store(interval >= 1 && framesPerSecond >= 1 ? framesPerSecond / interval : 0, std::memory_order_relaxed);
    return 0;
}
u32 ClearLayerExtendedSwapInterval(Layer*) {
    s_LayerFrameRate.store(0, std::memory_order_relaxed);
    return 0;
}
s32 GetLayerFrameRate() { return s_LayerFrameRate.load(std::memory_order_relaxed); }

}  // namespace nn::vi
