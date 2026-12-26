#include "agl/agl_DisplayFrame.h"

#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_TexResMgr.h"
#include "agl/agl_WindowBlit.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Deviation.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/mem/mem_StandardAllocator.h"
#include "nn/os/os_Event.h"
#include "nn/os/os_Thread.h"
#include "nn/os/os_Tick.h"
#include "nn/vi/vi_Display.h"
#include "nn/nv/nv_Graphics.h"
#include "ounce/ounce_Picture.h"
#include "sead/sead_SafeString.h"
#include "vk/vk_Device.h"

// sead's GameFrameworkNx::initializeGraphicsSystem as the game has it (agl::DisplayFrame::InitializeGraphicsSystem)

namespace agl {

namespace {

constexpr s32 kAlignment = 8;
/// NVN's device object, the game's room for it
constexpr u64 kNvnDeviceSize = 0x3000;
/// The NVN API version the game was made for: its major exactly, its minor at least
constexpr s32 kApiMajorVersion = 0xe7;
constexpr s32 kApiMinorVersion = 0x28;
constexpr u32 kPrimaryQueueRingCount = 2;
constexpr const char* kFrameworkName = "sead::GameFrameworkOunce";
/// A frame's longest time at a present interval: the interval's 60ths of a second and a third of a millisecond
constexpr f32 kSecondsPerInterval = 1.0f / 60.0f;
constexpr f32 kFrameSlackSeconds = 1.0f / 3000.0f;
static_assert(__builtin_bit_cast(u32, kSecondsPerInterval) == 0x3c888889);
static_assert(__builtin_bit_cast(u32, kFrameSlackSeconds) == 0x39aec33e);

/// The Presentation Thread (a sead::DelegateThread)
constexpr s32 kThreadBlockType = 0;
constexpr s64 kThreadQuitMessage = 0x7fffffff;
constexpr s32 kThreadStackSize = 0x10000;
constexpr s32 kThreadQueueSize = 0x20;
constexpr s32 kIdealCoreKept = -1;

/// A function of the game's as its code calls it (engine::addresses': the lifted function, not the image's bytes)
template <typename T>
engine::GuestCode CodeOf(T* pCode) {
    return static_cast<engine::GuestCode>(reinterpret_cast<uintptr_t>(pCode));
}

}  // namespace

void DisplayFrame::InitializeGraphicsSystem(sead::Heap* pHeap, sead::Heap* pDevtoolsHeap, sead::Heap* pAllocatorHeap,
                                            const f32* pVirtualSize) {
    if (const ounce::PixelSize picture = ounce::GetBootPictureSize(); picture.width != 0) {   // DEVIATION(docked-picture-size)
        OUNCE_DEVIATION(docked-picture-size);
        width = picture.width;
        height = picture.height;
    }
    nv::SetGraphicsAllocator(CodeOf(engine::addresses.pGraphicsAllocate), CodeOf(engine::addresses.pGraphicsFree),
                             CodeOf(engine::addresses.pGraphicsReallocate), pAllocatorHeap);
    nv::InitializeGraphics(nullptr, 0);
    if (devtoolsMemorySize != 0) {
        auto* pMemory = static_cast<u8*>(pDevtoolsHeap->TryAlloc(devtoolsMemorySize, kAlignment));
        auto* pAllocator = static_cast<nn::mem::SdkStandardAllocator*>(
            detail::AllocHeapMemory(pDevtoolsHeap, sizeof(nn::mem::SdkStandardAllocator), kAlignment));
        nn::mem::ConstructSdkStandardAllocator(pAllocator, pMemory, devtoolsMemorySize);
        pDevtoolsAllocator = pAllocator;
        nv::SetGraphicsDevtoolsAllocator(CodeOf(engine::addresses.pDevtoolsAllocate), CodeOf(engine::addresses.pDevtoolsFree),
                                         CodeOf(engine::addresses.pDevtoolsReallocate), pAllocator);
    }

    nn::vi::Initialize();
    nn::vi::OpenDefaultDisplay(&pDisplay);
    nn::vi::CreateLayer(&pLayer, pDisplay);
    nn::vi::GetDisplayVsyncEvent(reinterpret_cast<nn::os::SystemEventType*>(vsyncEvent), pDisplay);
    nn::vi::SetDisplay120HzRefreshRateCapability(pDisplay, allows120Hz != 0);
    virtualSize[0] = pVirtualSize[0];
    virtualSize[1] = pVirtualSize[1];
    virtualOrigin[0] = 0.0f;
    virtualOrigin[1] = 0.0f;
    displaySize[0] = static_cast<f32>(width);
    displaySize[1] = static_cast<f32>(height);

    // NVN's device, the game's room for it: the renderer keeps nothing there, and has no debug layer whose flags the
    // builder would take. (The game also leaves when nvnDeviceInitialize fails: the renderer makes its own device before the
    // game runs, and ends the run without one)
    // (Here the game fills its slots of NVN's procs: ounce_NvnProcs.h)
    if (nn::gfx::g_pBeforeDevice != nullptr) nn::gfx::g_pBeforeDevice();
    auto* pNvnDevice = static_cast<NvnDeviceObject*>(detail::AllocHeapMemory(pHeap, kNvnDeviceSize, kAlignment));
    if (vk::GetDeviceInteger(nn::gfx::DeviceInfo::ApiMajorVersion) != kApiMajorVersion ||
        vk::GetDeviceInteger(nn::gfx::DeviceInfo::ApiMinorVersion) < kApiMinorVersion) {
        return;
    }

    // the graphics device over it
    GraphicsDeviceArg deviceArg;
    if ((nvnDebug & 1) != 0 || (nvnDebugCallback & 1) != 0) {
        deviceArg.debugCallback = nvnDebugCallback;
        deviceArg.debugEnabled = nvnDebug;
    }
    deviceArg.debugEnabled = static_cast<u8>(deviceArg.debugCallback | deviceArg.debugEnabled);
    deviceArg.textureCount = textureCount;
    deviceArg.depthMode = depthMode;
    deviceArg.pNvnDevice = pNvnDevice;
    auto* pDevice = static_cast<GraphicsDevice*>(detail::AllocHeapMemory(pHeap, sizeof(GraphicsDevice), kAlignment));
    ConstructGraphicsDevice(pDevice, deviceArg);
    s_pGraphicsDevice = pDevice;
    SetupGraphicsDevice(pDevice, pHeap);

    // its primary queue, the window's
    // (the game's constructor left its delegate's vtable pointer here, so a byte that is not 0: cleared before any submit)
    hasDriverQueues = false;
    PrimaryQueueArg queueArg;
    queueArg.scratchMemoryScale = scratchMemoryScale;
    queueArg.ringCount = kPrimaryQueueRingCount;
    queueArg.windowWidth = static_cast<f32>(width);
    queueArg.windowHeight = static_cast<f32>(height);
    for (u32 i = 0; i < sizeof(queueArg.reserved28); ++i) queueArg.reserved28[i] = queueReserved28[i];
    queueArg.tripleBuffer = lateFlag;
    queueArg.presentInterval = vsyncWaitEnabled;
    queueArg.reserved34 = queueFlag34;
    queueArg.prefersRgba16f = prefersRgba16f;
    queueArg.reserved36[0] = hdrRequested;
    nn::vi::NativeWindowHandle nativeWindow = nullptr;
    nn::vi::GetNativeWindow(&nativeWindow, pLayer);
    queueArg.pNativeWindow = nativeWindow;
    queueArg.pDisplay = pDisplay;
    queueArg.pLayer = pLayer;
    queueArg.pName = kFrameworkName;
    GraphicsDevice& device = *agl::s_pGraphicsDevice;
    static_cast<PrimaryQueue&>(device).Create(device.pNvnDevice, nullptr, nullptr, queueArg, pHeap);
    hdrMaxNitsLimit = hdrMaxNitsDefault;
    hdrEnabled = hdrRequested;
    hdrScrgb = prefersRgba16f;
    pWindow = device.pWindow;
    if (vsyncWaitEnabled != 0) {
        static const s64 s_TickFrequency = nn::os::GetSystemTickFrequency();
        const f32 seconds = __builtin_fmaf(static_cast<f32>(vsyncWaitEnabled), kSecondsPerInterval, kFrameSlackSeconds);
        frameTicksLimit = static_cast<s64>(seconds * static_cast<f32>(s_TickFrequency));
    }
    if (hasWindowFrameBuffer == 1) {
        pFrameBuffer = reinterpret_cast<RenderBuffer*>(CreateWindowFrameBuffer(pHeap, pVirtualSize, width, height));
    }

    // the Presentation Thread: its member call this frame's present function
    void* pThreadMemory = detail::AllocHeapMemory(pHeap, sizeof(sead::Thread), kAlignment);
    const sead::SafeString threadName("Presentation Thread");
    auto* pCall = static_cast<sead::ThreadCall*>(detail::AllocHeapMemory(pHeap, sizeof(sead::ThreadCall), kAlignment));
    pCall->method.function = reinterpret_cast<uintptr_t>(engine::addresses.pPresentThreadMethod);
    pCall->method.adjustment = 0;
    pCall->pVtable = engine::pPresentDelegateVtable;
    pCall->pObject = this;
    ConstructThread(pThreadMemory, threadName, pHeap, presentThreadPriority, kThreadBlockType, kThreadQuitMessage,
                    kThreadStackSize, kThreadQueueSize);
    auto* pThread = static_cast<sead::Thread*>(pThreadMemory);
    pThread->pCall = pCall;
    pThread->pVtable = s_DelegateThreadVirtuals;
    pPresentThread = pThread;
    const u32 cores = presentThreadCores;
    pThread->coreMask = cores;
    nn::os::GetThreadAvailableCoreMask();
    nn::os::SetThreadCoreMask(pThread->pThreadType, kIdealCoreKept, cores);
    pPresentThread->Start();
}

}  // namespace agl
