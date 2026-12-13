#include "agl/agl_DisplayFrame.h"

#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_TexResMgr.h"
#include "agl/agl_WindowBlit.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_GameProcs.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/mem/mem_StandardAllocator.h"
#include "nn/os/os_Event.h"
#include "nn/os/os_Thread.h"
#include "nn/os/os_Tick.h"
#include "nn/vi/vi_Display.h"
#include "nn/nv/nv_Graphics.h"
#include "sead/sead_SafeString.h"

// sead's GameFrameworkNx::initializeGraphicsSystem as the game has it (sead_framework_graphics_init)

namespace agl {

namespace {

constexpr s32 kAlignment = 8;
/// NVN's device object, the game's room for it
constexpr u64 kNvnDeviceSize = 0x3000;
/// The NVN API version the game was made for: its major exactly, its minor at least
constexpr s32 kApiMajorVersion = 0xe7;
constexpr s32 kApiMinorVersion = 0x28;
/// NVN's device flags of the debug levels 1 to 4 (another level: level 0)
constexpr nn::gfx::DeviceFlag kDebugLevelFlags[] = {
    nn::gfx::DeviceFlag::DebugEnableLevel1,
    nn::gfx::DeviceFlag::DebugEnable,
    nn::gfx::DeviceFlag::DebugDrawValidation,
    nn::gfx::DeviceFlag::DebugDrawValidationHeavy,
};
constexpr u32 kPrimaryQueueRingCount = 2;
constexpr const char* kFrameworkName = "sead::GameFrameworkOunce";
/// A frame's longest time at a present interval: the interval's 60ths of a second and a third of a millisecond
constexpr f32 kSecondsPerInterval = 1.0f / 60.0f;
constexpr f32 kFrameSlackSeconds = 1.0f / 3000.0f;
static_assert(__builtin_bit_cast(u32, kSecondsPerInterval) == 0x3c888889);
static_assert(__builtin_bit_cast(u32, kFrameSlackSeconds) == 0x39aec33e);

/// The Presentation Thread (a sead::DelegateThread: its member call at +0xd8, its cores at +0xb0, its SDK thread at
/// +0xb8)
constexpr u64 kPresentThreadSize = 0xe0;
constexpr u64 kThreadCoresOffset = 0xb0;
constexpr u64 kThreadTypeOffset = 0xb8;
constexpr u64 kThreadCallOffset = 0xd8;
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

    // NVN's device: the bootstrap's procs, the game's proc slots of no device, the device's builder and the device
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    const u64 deviceInitialize = gfx.BootstrapLoader("nvnDeviceInitialize");
    const u64 getProcAddress = gfx.BootstrapLoader("nvnDeviceGetProcAddress");
    if (nvnDebug == 1) {
        const u64 installGlobalDebugCallback = gfx.BootstrapLoader("nvnInstallGlobalDebugCallback");
        if (deviceInitialize == 0 || getProcAddress == 0) return;
        if (installGlobalDebugCallback != 0) gfx.InstallGlobalDebugCallback(CodeOf(engine::addresses.pNvnDebugCallback), 0);
    } else if (deviceInitialize == 0 || getProcAddress == 0) {
        return;
    }
    const auto getter = static_cast<engine::GuestCode>(getProcAddress);
    nn::gfx::LoadGameProcs(nullptr, getter);
    NvnDeviceBuilderObject builder;
    gfx.DeviceBuilderSetDefaults(&builder);
    nn::gfx::DeviceFlag flags = nn::gfx::DeviceFlag::None;
    if (nvnDebug == 1) {
        const u32 level = nvnDebugLevel - 1;
        flags = level < 4 ? kDebugLevelFlags[level] : nn::gfx::DeviceFlag::DebugEnableLevel0;
    }
    gfx.DeviceBuilderSetFlags(&builder, flags);
    auto* pNvnDevice = static_cast<NvnDeviceObject*>(detail::AllocHeapMemory(pHeap, kNvnDeviceSize, kAlignment));
    if (!gfx.DeviceInitialize(pNvnDevice, &builder)) return;
    nn::gfx::LoadGameProcs(pNvnDevice, getter);
    s32 apiMajor = 0;
    s32 apiMinor = 0;
    gfx.NvnDeviceGetInteger(pNvnDevice, static_cast<u32>(nn::gfx::DeviceInfo::ApiMajorVersion), &apiMajor);
    gfx.NvnDeviceGetInteger(pNvnDevice, static_cast<u32>(nn::gfx::DeviceInfo::ApiMinorVersion), &apiMinor);
    if (apiMajor != kApiMajorVersion || apiMinor < kApiMinorVersion) return;

    // the graphics device over it
    GraphicsDeviceArg deviceArg;
    if ((nvnDebug & 1) != 0 || (nvnDebugCallback & 1) != 0) {
        gfx.DeviceInstallDebugCallback(pNvnDevice, CodeOf(engine::addresses.pNvnDebugCallback), 0, true);
        deviceArg.debugCallback = nvnDebugCallback;
        deviceArg.debugEnabled = nvnDebug;
    }
    deviceArg.debugEnabled = static_cast<u8>(deviceArg.debugCallback | deviceArg.debugEnabled);
    deviceArg.textureCount = textureCount;
    deviceArg.depthMode = depthMode;
    deviceArg.pNvnDevice = pNvnDevice;
    auto* pDevice = static_cast<GraphicsDevice*>(detail::AllocHeapMemory(pHeap, sizeof(GraphicsDevice), kAlignment));
    ConstructGraphicsDevice(pDevice, deviceArg);
    hr_pGraphicsDevice = pDevice;
    SetupGraphicsDevice(pDevice, pHeap);

    // its primary queue, the window's
    PrimaryQueueArg queueArg;
    queueArg.computeMemorySize = computeMemorySize;
    queueArg.commandMemorySize = commandMemorySize;
    queueArg.controlMemorySize = controlMemorySize;
    for (u32 i = 0; i < sizeof(queueArg.reserved0c); ++i) queueArg.reserved0c[i] = queueReserved0c[i];
    queueArg.primaryCommandSize = primaryCommandSize;
    queueArg.primaryControlSize = primaryControlSize;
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
    GraphicsDevice& device = *static_cast<GraphicsDevice*>(hr_pGraphicsDevice);
    static_cast<PrimaryQueue&>(device).Create(static_cast<NvnDeviceObject*>(device.pNvnDevice),
                                              reinterpret_cast<NvnTexturePoolObject*>(device.texturePool),
                                              reinterpret_cast<NvnSamplerPoolObject*>(device.samplerPool), queueArg,
                                              pHeap);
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
    void* pThread = detail::AllocHeapMemory(pHeap, kPresentThreadSize, kAlignment);
    const sead::SafeString threadName("Presentation Thread");
    auto* pCall = static_cast<DelegateOfGame*>(detail::AllocHeapMemory(pHeap, sizeof(DelegateOfGame), kAlignment));
    pCall->pMethod = engine::addresses.pPresentThreadMethod;
    pCall->methodAdjust = 0;
    pCall->pVtable = engine::pPresentDelegateVtable;
    pCall->pObject = this;
    ConstructThread(pThread, threadName, pHeap, presentThreadPriority, kThreadBlockType, kThreadQuitMessage,
                    kThreadStackSize, kThreadQueueSize);
    auto* pBytes = static_cast<u8*>(pThread);
    *reinterpret_cast<DelegateOfGame**>(pBytes + kThreadCallOffset) = pCall;
    *reinterpret_cast<const void**>(pBytes) = s_DelegateThreadVirtuals;
    pPresentThread = static_cast<sead::Thread*>(pThread);
    const u32 cores = presentThreadCores;
    *reinterpret_cast<u32*>(pBytes + kThreadCoresOffset) = cores;
    nn::os::GetThreadAvailableCoreMask();
    nn::os::SetThreadCoreMask(*reinterpret_cast<nn::os::ThreadType**>(pBytes + kThreadTypeOffset), kIdealCoreKept,
                              cores);
    pPresentThread->Start();
}

}  // namespace agl
